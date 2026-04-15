#define _GNU_SOURCE

#include "ota_manager.h"
#include "config_manager.h"
#include "logger.h"

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <fcntl.h>
#include <sys/stat.h>

/* 默认配置路径 */
#define DEFAULT_FIRMWARE_PATH   "/usr/local/bin/edge-gateway"
#define DEFAULT_BACKUP_PATH     "/usr/local/bin/edge-gateway.bak"
#define DEFAULT_DOWNLOAD_PATH   "/tmp/edge-gateway.new"

/* HTTP 缓冲区大小 */
#define HTTP_BUF_SIZE           4096

/* 升级线程参数 */
typedef struct {
    char url[512];
    char md5[64];
} ota_upgrade_args_t;

/* OTA 上下文 */
typedef struct {
    pthread_t thread;
    pthread_mutex_t lock;
    volatile int upgrading;  /* 防止并发升级 */
    int initialized;         /* 初始化标志 */
    ota_status_t status;
    /* 配置 */
    bool enable;
    char firmware_path[256];   /* 当前固件路径 */
    char backup_path[256];     /* 备份固件路径 */
    char download_path[256];   /* 下载临时文件路径 */
} ota_ctx_t;

static ota_ctx_t g_ota;

/* 内部函数声明 */
static int http_download_file(const char *url, const char *save_path);
static int calculate_md5(const char *filepath, char *md5_out, size_t md5_out_size);
static void *ota_upgrade_thread(void *arg);

/* 解析 URL，提取 host, port, path
 * 格式: http://host:port/path 或 http://host/path
 * 返回 0 成功，-1 失败
 */
static int parse_url(const char *url, char *host, size_t host_size,
                     int *port, char *path, size_t path_size)
{
    const char *p = url;
    
    /* 跳过 http:// */
    if (strncmp(p, "http://", 7) == 0) {
        p += 7;
    }
    
    /* 提取 host */
    const char *host_start = p;
    const char *host_end = strchr(p, ':');
    const char *path_start = strchr(p, '/');
    
    if (host_end && (!path_start || host_end < path_start)) {
        /* host:port 格式 */
        size_t host_len = host_end - host_start;
        if (host_len >= host_size) {
            return -1;
        }
        strncpy(host, host_start, host_len);
        host[host_len] = '\0';
        
        /* 提取 port */
        *port = atoi(host_end + 1);
        if (*port <= 0 || *port > 65535) {
            *port = 80;
        }
        
        /* 提取 path */
        if (path_start) {
            strncpy(path, path_start, path_size - 1);
            path[path_size - 1] = '\0';
        } else {
            path[0] = '/';
            path[1] = '\0';
        }
    } else if (path_start) {
        /* host/path 格式 */
        size_t host_len = path_start - host_start;
        if (host_len >= host_size) {
            return -1;
        }
        strncpy(host, host_start, host_len);
        host[host_len] = '\0';
        
        *port = 80;
        strncpy(path, path_start, path_size - 1);
        path[path_size - 1] = '\0';
    } else {
        /* 只有 host */
        strncpy(host, host_start, host_size - 1);
        host[host_size - 1] = '\0';
        *port = 80;
        path[0] = '/';
        path[1] = '\0';
    }
    
    return 0;
}

/* 使用 socket 下载文件 */
static int http_download_file(const char *url, const char *save_path)
{
    char host[256];
    char path[512];
    int port;
    int sock = -1;
    FILE *fp = NULL;
    int ret = -1;
    long content_length = -1;
    long received = 0;
    
    /* 解析 URL */
    if (parse_url(url, host, sizeof(host), &port, path, sizeof(path)) != 0) {
        LOG_E("Failed to parse URL: %s", url);
        return -1;
    }
    
    /* 创建 socket */
    sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        LOG_E("Failed to create socket: %s", strerror(errno));
        return -1;
    }
    
    /* 设置接收超时 */
    struct timeval tv;
    tv.tv_sec = 30;
    tv.tv_usec = 0;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    
    /* 解析域名 */
    struct addrinfo hints, *res;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);
    
    int err = getaddrinfo(host, port_str, &hints, &res);
    if (err != 0) {
        LOG_E("Failed to resolve host %s: %s", host, gai_strerror(err));
        close(sock);
        return -1;
    }
    
    /* 连接服务器 */
    if (connect(sock, res->ai_addr, res->ai_addrlen) < 0) {
        LOG_E("Failed to connect to %s:%d: %s", host, port, strerror(errno));
        freeaddrinfo(res);
        close(sock);
        return -1;
    }
    freeaddrinfo(res);
    
    /* 发送 HTTP GET 请求 */
    char request[1024];
    snprintf(request, sizeof(request),
             "GET %s HTTP/1.1\r\n"
             "Host: %s\r\n"
             "Connection: close\r\n"
             "\r\n",
             path, host);
    
    if (send(sock, request, strlen(request), 0) < 0) {
        LOG_E("Failed to send HTTP request: %s", strerror(errno));
        close(sock);
        return -1;
    }
    
    /* 打开文件 */
    fp = fopen(save_path, "wb");
    if (!fp) {
        LOG_E("Failed to open file %s: %s", save_path, strerror(errno));
        close(sock);
        return -1;
    }
    
    /* 接收 HTTP 响应 */
    char buf[HTTP_BUF_SIZE];
    int header_parsed = 0;
    int n;
    
    while ((n = recv(sock, buf, sizeof(buf), 0)) > 0) {
        char *data = buf;
        int data_len = n;
        
        /* 解析 HTTP 头 */
        if (!header_parsed) {
            /* 查找 HTTP 头结束位置 */
            char *header_end = strstr(buf, "\r\n\r\n");
            if (header_end) {
                header_end += 4;  /* 跳过 \r\n\r\n */
                int header_len = header_end - buf;
                
                /* 解析 Content-Length */
                char *cl = strcasestr(buf, "Content-Length:");
                if (cl) {
                    content_length = atol(cl + 15);
                }
                
                /* 检查 HTTP 状态码 */
                int status_code = 0;
                sscanf(buf, "HTTP/%*s %d", &status_code);
                if (status_code != 200) {
                    LOG_E("HTTP error: %d", status_code);
                    goto cleanup;
                }
                
                data = header_end;
                data_len = n - header_len;
                header_parsed = 1;
            } else {
                /* 头还没接收完，继续接收 */
                continue;
            }
        }
        
        /* 写入文件 */
        if (data_len > 0) {
            if (fwrite(data, 1, data_len, fp) != (size_t)data_len) {
                LOG_E("Failed to write file: %s", strerror(errno));
                goto cleanup;
            }
            received += data_len;
            
            /* 更新进度 */
            if (content_length > 0) {
                int progress = (int)((received * 100) / content_length);
                if (progress > 100) progress = 100;
                pthread_mutex_lock(&g_ota.lock);
                g_ota.status.progress_percent = progress;
                pthread_mutex_unlock(&g_ota.lock);
            } else {
                /* 未知大小，按接收字节数估算进度（最大 99%） */
                int progress = (int)(received / 10240);  /* 每 10KB 增加 1% */
                if (progress > 99) progress = 99;
                pthread_mutex_lock(&g_ota.lock);
                g_ota.status.progress_percent = progress;
                pthread_mutex_unlock(&g_ota.lock);
            }
        }
    }
    
    if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
        LOG_E("Failed to receive data: %s", strerror(errno));
        goto cleanup;
    }
    
    /* 下载完成 */
    pthread_mutex_lock(&g_ota.lock);
    g_ota.status.progress_percent = 100;
    pthread_mutex_unlock(&g_ota.lock);
    
    ret = 0;
    
cleanup:
    if (fp) fclose(fp);
    close(sock);
    return ret;
}

/* MD5 算法常量定义 */
#define MD5_BLOCK_SIZE 64
#define MD5_DIGEST_SIZE 16

typedef struct {
    uint32_t state[4];
    uint32_t count[2];
    uint8_t buffer[MD5_BLOCK_SIZE];
} md5_ctx_t;

/* MD5 辅助函数 */
#define F(x, y, z) (((x) & (y)) | ((~x) & (z)))
#define G(x, y, z) (((x) & (z)) | ((y) & (~z)))
#define H(x, y, z) ((x) ^ (y) ^ (z))
#define I(x, y, z) ((y) ^ ((x) | (~z)))
#define ROTATE_LEFT(x, n) (((x) << (n)) | ((x) >> (32 - (n))))

#define FF(a, b, c, d, x, s, ac) { \
    (a) += F((b), (c), (d)) + (x) + (uint32_t)(ac); \
    (a) = ROTATE_LEFT((a), (s)); \
    (a) += (b); }
#define GG(a, b, c, d, x, s, ac) { \
    (a) += G((b), (c), (d)) + (x) + (uint32_t)(ac); \
    (a) = ROTATE_LEFT((a), (s)); \
    (a) += (b); }
#define HH(a, b, c, d, x, s, ac) { \
    (a) += H((b), (c), (d)) + (x) + (uint32_t)(ac); \
    (a) = ROTATE_LEFT((a), (s)); \
    (a) += (b); }
#define II(a, b, c, d, x, s, ac) { \
    (a) += I((b), (c), (d)) + (x) + (uint32_t)(ac); \
    (a) = ROTATE_LEFT((a), (s)); \
    (a) += (b); }

/* 初始化 MD5 上下文 */
static void md5_init(md5_ctx_t *ctx)
{
    ctx->count[0] = ctx->count[1] = 0;
    ctx->state[0] = 0x67452301;
    ctx->state[1] = 0xefcdab89;
    ctx->state[2] = 0x98badcfe;
    ctx->state[3] = 0x10325476;
}

/* 将输入数据编码为 uint32_t 数组（小端序） */
static void md5_encode(uint8_t *output, const uint32_t *input, size_t len)
{
    for (size_t i = 0, j = 0; j < len; i++, j += 4) {
        output[j] = (uint8_t)(input[i] & 0xff);
        output[j + 1] = (uint8_t)((input[i] >> 8) & 0xff);
        output[j + 2] = (uint8_t)((input[i] >> 16) & 0xff);
        output[j + 3] = (uint8_t)((input[i] >> 24) & 0xff);
    }
}

/* 将输入数据解码为 uint32_t 数组（小端序） */
static void md5_decode(uint32_t *output, const uint8_t *input, size_t len)
{
    for (size_t i = 0, j = 0; j < len; i++, j += 4) {
        output[i] = ((uint32_t)input[j]) |
                    (((uint32_t)input[j + 1]) << 8) |
                    (((uint32_t)input[j + 2]) << 16) |
                    (((uint32_t)input[j + 3]) << 24);
    }
}

/* MD5 变换函数 */
static void md5_transform(uint32_t state[4], const uint8_t block[MD5_BLOCK_SIZE])
{
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint32_t x[16];

    md5_decode(x, block, MD5_BLOCK_SIZE);

    /* Round 1 */
    FF(a, b, c, d, x[0], 7, 0xd76aa478);
    FF(d, a, b, c, x[1], 12, 0xe8c7b756);
    FF(c, d, a, b, x[2], 17, 0x242070db);
    FF(b, c, d, a, x[3], 22, 0xc1bdceee);
    FF(a, b, c, d, x[4], 7, 0xf57c0faf);
    FF(d, a, b, c, x[5], 12, 0x4787c62a);
    FF(c, d, a, b, x[6], 17, 0xa8304613);
    FF(b, c, d, a, x[7], 22, 0xfd469501);
    FF(a, b, c, d, x[8], 7, 0x698098d8);
    FF(d, a, b, c, x[9], 12, 0x8b44f7af);
    FF(c, d, a, b, x[10], 17, 0xffff5bb1);
    FF(b, c, d, a, x[11], 22, 0x895cd7be);
    FF(a, b, c, d, x[12], 7, 0x6b901122);
    FF(d, a, b, c, x[13], 12, 0xfd987193);
    FF(c, d, a, b, x[14], 17, 0xa679438e);
    FF(b, c, d, a, x[15], 22, 0x49b40821);

    /* Round 2 */
    GG(a, b, c, d, x[1], 5, 0xf61e2562);
    GG(d, a, b, c, x[6], 9, 0xc040b340);
    GG(c, d, a, b, x[11], 14, 0x265e5a51);
    GG(b, c, d, a, x[0], 20, 0xe9b6c7aa);
    GG(a, b, c, d, x[5], 5, 0xd62f105d);
    GG(d, a, b, c, x[10], 9, 0x02441453);
    GG(c, d, a, b, x[15], 14, 0xd8a1e681);
    GG(b, c, d, a, x[4], 20, 0xe7d3fbc8);
    GG(a, b, c, d, x[9], 5, 0x21e1cde6);
    GG(d, a, b, c, x[14], 9, 0xc33707d6);
    GG(c, d, a, b, x[3], 14, 0xf4d50d87);
    GG(b, c, d, a, x[8], 20, 0x455a14ed);
    GG(a, b, c, d, x[13], 5, 0xa9e3e905);
    GG(d, a, b, c, x[2], 9, 0xfcefa3f8);
    GG(c, d, a, b, x[7], 14, 0x676f02d9);
    GG(b, c, d, a, x[12], 20, 0x8d2a4c8a);

    /* Round 3 */
    HH(a, b, c, d, x[5], 4, 0xfffa3942);
    HH(d, a, b, c, x[8], 11, 0x8771f681);
    HH(c, d, a, b, x[11], 16, 0x6d9d6122);
    HH(b, c, d, a, x[14], 23, 0xfde5380c);
    HH(a, b, c, d, x[1], 4, 0xa4beea44);
    HH(d, a, b, c, x[4], 11, 0x4bdecfa9);
    HH(c, d, a, b, x[7], 16, 0xf6bb4b60);
    HH(b, c, d, a, x[10], 23, 0xbebfbc70);
    HH(a, b, c, d, x[13], 4, 0x289b7ec6);
    HH(d, a, b, c, x[0], 11, 0xeaa127fa);
    HH(c, d, a, b, x[3], 16, 0xd4ef3085);
    HH(b, c, d, a, x[6], 23, 0x04881d05);
    HH(a, b, c, d, x[9], 4, 0xd9d4d039);
    HH(d, a, b, c, x[12], 11, 0xe6db99e5);
    HH(c, d, a, b, x[15], 16, 0x1fa27cf8);
    HH(b, c, d, a, x[2], 23, 0xc4ac5665);

    /* Round 4 */
    II(a, b, c, d, x[0], 6, 0xf4292244);
    II(d, a, b, c, x[7], 10, 0x432aff97);
    II(c, d, a, b, x[14], 15, 0xab9423a7);
    II(b, c, d, a, x[5], 21, 0xfc93a039);
    II(a, b, c, d, x[12], 6, 0x655b59c3);
    II(d, a, b, c, x[3], 10, 0x8f0ccc92);
    II(c, d, a, b, x[10], 15, 0xffeff47d);
    II(b, c, d, a, x[1], 21, 0x85845dd1);
    II(a, b, c, d, x[8], 6, 0x6fa87e4f);
    II(d, a, b, c, x[15], 10, 0xfe2ce6e0);
    II(c, d, a, b, x[6], 15, 0xa3014314);
    II(b, c, d, a, x[13], 21, 0x4e0811a1);
    II(a, b, c, d, x[4], 6, 0xf7537e82);
    II(d, a, b, c, x[11], 10, 0xbd3af235);
    II(c, d, a, b, x[2], 15, 0x2ad7d2bb);
    II(b, c, d, a, x[9], 21, 0xeb86d391);

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
}

/* 更新 MD5 上下文 */
static void md5_update(md5_ctx_t *ctx, const uint8_t *input, size_t input_len)
{
    size_t i, index, part_len;

    index = (size_t)((ctx->count[0] >> 3) & 0x3f);
    ctx->count[0] += (uint32_t)(input_len << 3);
    if (ctx->count[0] < (uint32_t)(input_len << 3))
        ctx->count[1]++;
    ctx->count[1] += (uint32_t)(input_len >> 29);

    part_len = MD5_BLOCK_SIZE - index;

    if (input_len >= part_len) {
        memcpy(&ctx->buffer[index], input, part_len);
        md5_transform(ctx->state, ctx->buffer);

        for (i = part_len; i + MD5_BLOCK_SIZE <= input_len; i += MD5_BLOCK_SIZE)
            md5_transform(ctx->state, &input[i]);

        index = 0;
    } else {
        i = 0;
    }

    memcpy(&ctx->buffer[index], &input[i], input_len - i);
}

/* 结束 MD5 计算 */
static void md5_final(uint8_t digest[MD5_DIGEST_SIZE], md5_ctx_t *ctx)
{
    uint8_t bits[8];
    size_t index, pad_len;
    static const uint8_t padding[MD5_BLOCK_SIZE] = {
        0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };

    md5_encode(bits, ctx->count, 8);

    index = (size_t)((ctx->count[0] >> 3) & 0x3f);
    pad_len = (index < 56) ? (56 - index) : (120 - index);
    md5_update(ctx, padding, pad_len);
    md5_update(ctx, bits, 8);

    md5_encode(digest, ctx->state, MD5_DIGEST_SIZE);

    memset(ctx, 0, sizeof(*ctx));
}

/* 将二进制 digest 转换为十六进制字符串 */
static void md5_digest_to_hex(const uint8_t digest[MD5_DIGEST_SIZE], char *hex_out)
{
    static const char hex_chars[] = "0123456789abcdef";
    for (int i = 0; i < MD5_DIGEST_SIZE; i++) {
        hex_out[i * 2] = hex_chars[(digest[i] >> 4) & 0x0f];
        hex_out[i * 2 + 1] = hex_chars[digest[i] & 0x0f];
    }
    hex_out[MD5_DIGEST_SIZE * 2] = '\0';
}

/* 计算文件 MD5（进程内实现，无 popen） */
static int calculate_md5(const char *filepath, char *md5_out, size_t md5_out_size)
{
    FILE *fp;
    md5_ctx_t ctx;
    uint8_t buffer[4096];
    size_t n;
    uint8_t digest[MD5_DIGEST_SIZE];

    if (md5_out_size < 33) {
        return -1;
    }

    fp = fopen(filepath, "rb");
    if (!fp) {
        LOG_E("OTA: cannot open file for MD5: %s", filepath);
        return -1;
    }

    md5_init(&ctx);

    while ((n = fread(buffer, 1, sizeof(buffer), fp)) > 0) {
        md5_update(&ctx, buffer, n);
    }

    if (ferror(fp)) {
        LOG_E("OTA: error reading file for MD5: %s", filepath);
        fclose(fp);
        return -1;
    }

    fclose(fp);

    md5_final(digest, &ctx);
    md5_digest_to_hex(digest, md5_out);

    return 0;
}

/* 升级线程 */
static void *ota_upgrade_thread(void *arg)
{
    ota_upgrade_args_t *args = (ota_upgrade_args_t *)arg;
    char actual_md5[64];
    int ret;
    
    LOG_I("OTA upgrade thread started, URL: %s", args->url);
    
    /* 1. 下载阶段 */
    pthread_mutex_lock(&g_ota.lock);
    g_ota.status.state = OTA_STATE_DOWNLOADING;
    g_ota.status.progress_percent = 0;
    snprintf(g_ota.status.message, sizeof(g_ota.status.message), "Downloading firmware...");
    pthread_mutex_unlock(&g_ota.lock);
    
    ret = http_download_file(args->url, g_ota.download_path);
    if (ret != 0) {
        pthread_mutex_lock(&g_ota.lock);
        g_ota.status.state = OTA_STATE_FAILED;
        g_ota.status.progress_percent = 0;
        snprintf(g_ota.status.message, sizeof(g_ota.status.message), 
                 "Download failed");
        pthread_mutex_unlock(&g_ota.lock);
        LOG_E("OTA download failed");
        goto thread_exit;
    }
    
    LOG_I("Firmware downloaded to %s", g_ota.download_path);
    
    /* 2. 校验阶段 */
    pthread_mutex_lock(&g_ota.lock);
    g_ota.status.state = OTA_STATE_VERIFYING;
    g_ota.status.progress_percent = 100;
    snprintf(g_ota.status.message, sizeof(g_ota.status.message), "Verifying firmware...");
    pthread_mutex_unlock(&g_ota.lock);
    
    /* 计算下载文件的 MD5 */
    if (calculate_md5(g_ota.download_path, actual_md5, sizeof(actual_md5)) != 0) {
        pthread_mutex_lock(&g_ota.lock);
        g_ota.status.state = OTA_STATE_FAILED;
        snprintf(g_ota.status.message, sizeof(g_ota.status.message), 
                 "Failed to calculate MD5");
        pthread_mutex_unlock(&g_ota.lock);
        LOG_E("Failed to calculate MD5");
        goto thread_exit;
    }
    
    LOG_I("Downloaded firmware MD5: %s", actual_md5);
    
    /* 验证 MD5 */
    if (strlen(args->md5) > 0) {
        if (strcasecmp(actual_md5, args->md5) != 0) {
            pthread_mutex_lock(&g_ota.lock);
            g_ota.status.state = OTA_STATE_FAILED;
            snprintf(g_ota.status.message, sizeof(g_ota.status.message), 
                     "MD5 mismatch: expected %s, got %s", args->md5, actual_md5);
            pthread_mutex_unlock(&g_ota.lock);
            LOG_E("MD5 mismatch: expected %s, got %s", args->md5, actual_md5);
            /* 删除下载的文件 */
            unlink(g_ota.download_path);
            goto thread_exit;
        }
        LOG_I("MD5 verification passed");
    } else {
        LOG_W("No expected MD5 provided, skipping verification");
    }
    
    /* 3. 升级阶段 */
    pthread_mutex_lock(&g_ota.lock);
    g_ota.status.state = OTA_STATE_UPGRADING;
    snprintf(g_ota.status.message, sizeof(g_ota.status.message), "Upgrading firmware...");
    pthread_mutex_unlock(&g_ota.lock);
    
    /* 备份当前固件 */
    struct stat st;
    if (stat(g_ota.firmware_path, &st) == 0) {
        if (rename(g_ota.firmware_path, g_ota.backup_path) != 0) {
            pthread_mutex_lock(&g_ota.lock);
            g_ota.status.state = OTA_STATE_FAILED;
            snprintf(g_ota.status.message, sizeof(g_ota.status.message), 
                     "Failed to backup current firmware: %s", strerror(errno));
            pthread_mutex_unlock(&g_ota.lock);
            LOG_E("Failed to backup firmware: %s", strerror(errno));
            goto thread_exit;
        }
        LOG_I("Current firmware backed up to %s", g_ota.backup_path);
    }
    
    /* 替换为新固件 */
    if (rename(g_ota.download_path, g_ota.firmware_path) != 0) {
        pthread_mutex_lock(&g_ota.lock);
        g_ota.status.state = OTA_STATE_FAILED;
        snprintf(g_ota.status.message, sizeof(g_ota.status.message), 
                 "Failed to install new firmware: %s", strerror(errno));
        pthread_mutex_unlock(&g_ota.lock);
        LOG_E("Failed to install new firmware: %s", strerror(errno));
        /* 尝试恢复备份 */
        rename(g_ota.backup_path, g_ota.firmware_path);
        goto thread_exit;
    }
    
    /* 设置执行权限 */
    if (chmod(g_ota.firmware_path, 0755) != 0) {
        LOG_W("Failed to set executable permission: %s", strerror(errno));
    }
    
    /* 升级成功 */
    pthread_mutex_lock(&g_ota.lock);
    g_ota.status.state = OTA_STATE_SUCCESS;
    snprintf(g_ota.status.message, sizeof(g_ota.status.message), 
             "OTA upgrade success, please restart the gateway");
    strncpy(g_ota.status.new_version, "unknown", sizeof(g_ota.status.new_version) - 1);
    g_ota.status.new_version[sizeof(g_ota.status.new_version) - 1] = '\0';
    pthread_mutex_unlock(&g_ota.lock);
    
    LOG_I("OTA upgrade success, please restart the gateway");
    
thread_exit:
    pthread_mutex_lock(&g_ota.lock);
    g_ota.upgrading = 0;
    pthread_mutex_unlock(&g_ota.lock);
    free(args);
    return NULL;
}

/* 初始化 OTA 管理器 */
int ota_manager_init(void)
{
    memset(&g_ota, 0, sizeof(g_ota));
    
    /* 初始化锁 */
    if (pthread_mutex_init(&g_ota.lock, NULL) != 0) {
        return -1;
    }
    
    /* 从配置读取 [ota] 配置 */
    g_ota.enable = config_get_bool("ota", "enable", true);
    
    const char *firmware_path = config_get_string("ota", "firmware_path", DEFAULT_FIRMWARE_PATH);
    strncpy(g_ota.firmware_path, firmware_path, sizeof(g_ota.firmware_path) - 1);
    g_ota.firmware_path[sizeof(g_ota.firmware_path) - 1] = '\0';
    
    const char *backup_path = config_get_string("ota", "backup_path", DEFAULT_BACKUP_PATH);
    strncpy(g_ota.backup_path, backup_path, sizeof(g_ota.backup_path) - 1);
    g_ota.backup_path[sizeof(g_ota.backup_path) - 1] = '\0';
    
    const char *download_path = config_get_string("ota", "download_path", DEFAULT_DOWNLOAD_PATH);
    strncpy(g_ota.download_path, download_path, sizeof(g_ota.download_path) - 1);
    g_ota.download_path[sizeof(g_ota.download_path) - 1] = '\0';
    
    /* 设置初始状态 */
    g_ota.status.state = OTA_STATE_IDLE;
    g_ota.status.progress_percent = 0;
    strncpy(g_ota.status.current_version, EG_VERSION_STRING, 
            sizeof(g_ota.status.current_version) - 1);
    g_ota.status.current_version[sizeof(g_ota.status.current_version) - 1] = '\0';
    g_ota.status.new_version[0] = '\0';
    snprintf(g_ota.status.message, sizeof(g_ota.status.message), "OTA manager initialized");
    
    g_ota.initialized = 1;
    
    LOG_I("OTA manager initialized, enable=%d, firmware=%s", 
          g_ota.enable, g_ota.firmware_path);
    
    return 0;
}

/* 销毁 OTA 管理器 */
void ota_manager_destroy(void)
{
    if (!g_ota.initialized) {
        return;
    }
    
    /* 等待升级线程完成（如果正在升级）- 现在线程是 joinable 的，可以安全 join */
    if (g_ota.upgrading) {
        pthread_join(g_ota.thread, NULL);
    }
    
    pthread_mutex_destroy(&g_ota.lock);
    g_ota.initialized = 0;
    LOG_I("OTA manager destroyed");
}

/* 启动 OTA 升级 */
int ota_start_upgrade(const char *url, const char *expected_md5)
{
    /* 检查是否启用 */
    if (!g_ota.enable) {
        LOG_E("OTA is disabled");
        return EG_ERR_NOT_INIT;
    }
    
    /* 检查参数 */
    if (!url || strlen(url) == 0) {
        LOG_E("Invalid URL");
        return EG_ERR_INVALID_PARAM;
    }
    
    /* 防止并发升级 - 在锁保护下检查和设置 */
    pthread_mutex_lock(&g_ota.lock);
    if (g_ota.upgrading) {
        pthread_mutex_unlock(&g_ota.lock);
        LOG_W("OTA upgrade already in progress");
        return EG_ERR_BUSY;
    }
    g_ota.upgrading = 1;
    pthread_mutex_unlock(&g_ota.lock);
    
    /* 分配参数 */
    ota_upgrade_args_t *args = (ota_upgrade_args_t *)malloc(sizeof(ota_upgrade_args_t));
    if (!args) {
        pthread_mutex_lock(&g_ota.lock);
        g_ota.upgrading = 0;
        pthread_mutex_unlock(&g_ota.lock);
        LOG_E("Failed to allocate memory");
        return EG_ERR_NOMEM;
    }
    
    strncpy(args->url, url, sizeof(args->url) - 1);
    args->url[sizeof(args->url) - 1] = '\0';
    
    if (expected_md5) {
        strncpy(args->md5, expected_md5, sizeof(args->md5) - 1);
    } else {
        args->md5[0] = '\0';
    }
    args->md5[sizeof(args->md5) - 1] = '\0';
    
    /* 创建 joinable 线程 */
    if (pthread_create(&g_ota.thread, NULL, ota_upgrade_thread, args) != 0) {
        LOG_E("Failed to create upgrade thread");
        pthread_mutex_lock(&g_ota.lock);
        g_ota.upgrading = 0;
        pthread_mutex_unlock(&g_ota.lock);
        free(args);
        return EG_ERR_GENERAL;
    }
    LOG_I("OTA upgrade started, URL: %s", url);
    
    return EG_OK;
}

/* 获取当前 OTA 状态 */
void ota_get_status(ota_status_t *status)
{
    if (!status) {
        return;
    }
    
    pthread_mutex_lock(&g_ota.lock);
    memcpy(status, &g_ota.status, sizeof(ota_status_t));
    pthread_mutex_unlock(&g_ota.lock);
}

/* 处理 MQTT 下发的 OTA 命令 JSON */
int ota_handle_mqtt_command(const char *json_str)
{
    if (!json_str || strlen(json_str) == 0) {
        return -1;
    }
    
    /* 手动解析 JSON：查找 cmd 字段 */
    char *cmd_start = strstr(json_str, "\"cmd\"");
    if (!cmd_start) {
        return -1;
    }
    
    /* 查找 cmd 的值 */
    char *cmd_val = strchr(cmd_start, ':');
    if (!cmd_val) {
        return -1;
    }
    
    /* 跳过冒号和引号、空白 */
    cmd_val++;
    while (*cmd_val == ' ' || *cmd_val == '\t' || *cmd_val == '"') {
        cmd_val++;
    }
    
    /* 检查是否是 "ota" 命令 */
    if (strncmp(cmd_val, "ota", 3) != 0) {
        return -1;
    }
    
    /* 查找 url 字段 */
    char url[512] = {0};
    char *url_start = strstr(json_str, "\"url\"");
    if (url_start) {
        char *url_val = strchr(url_start, ':');
        if (url_val) {
            url_val++;
            while (*url_val == ' ' || *url_val == '\t' || *url_val == '"') {
                url_val++;
            }
            /* 复制 URL 值 */
            int i = 0;
            while (*url_val && *url_val != '"' && i < (int)sizeof(url) - 1) {
                url[i++] = *url_val++;
            }
            url[i] = '\0';
        }
    }
    
    if (strlen(url) == 0) {
        LOG_E("OTA command missing URL");
        return -1;
    }
    
    /* 查找 md5 字段 */
    char md5[64] = {0};
    char *md5_start = strstr(json_str, "\"md5\"");
    if (md5_start) {
        char *md5_val = strchr(md5_start, ':');
        if (md5_val) {
            md5_val++;
            while (*md5_val == ' ' || *md5_val == '\t' || *md5_val == '"') {
                md5_val++;
            }
            /* 复制 MD5 值 */
            int i = 0;
            while (*md5_val && *md5_val != '"' && i < (int)sizeof(md5) - 1) {
                md5[i++] = *md5_val++;
            }
            md5[i] = '\0';
        }
    }
    
    LOG_I("Received OTA command, URL: %s, MD5: %s", url, strlen(md5) > 0 ? md5 : "(none)");
    
    /* 启动升级 */
    return ota_start_upgrade(url, strlen(md5) > 0 ? md5 : NULL);
}
