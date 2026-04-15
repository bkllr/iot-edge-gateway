#include "web_server.h"
#include "config_manager.h"
#include "data_model.h"
#include "logger.h"

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <poll.h>
#include <fcntl.h>

#define WEB_MAX_REQUEST_SIZE  8192
#define WEB_MAX_RESPONSE_SIZE 65536

typedef struct {
    int server_fd;
    pthread_t thread;
    volatile int running;
    bool enable;
    int port;
    char document_root[256];
} web_server_ctx_t;

static web_server_ctx_t g_web = {0};

/* HTML 页面内容 - 工业风格配置管理界面 */
static const char *INDEX_HTML = 
    "<!DOCTYPE html>\n"
    "<html lang=\"zh-CN\">\n"
    "<head>\n"
    "    <meta charset=\"UTF-8\">\n"
    "    <meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">\n"
    "    <title>Edge Gateway 配置管理</title>\n"
    "    <style>\n"
    "        * { margin: 0; padding: 0; box-sizing: border-box; }\n"
    "        body {\n"
    "            font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif;\n"
    "            background: linear-gradient(135deg, #1a1a2e 0%, #16213e 100%);\n"
    "            color: #e0e0e0;\n"
    "            min-height: 100vh;\n"
    "            padding: 20px;\n"
    "        }\n"
    "        .container { max-width: 1200px; margin: 0 auto; }\n"
    "        h1 {\n"
    "            text-align: center;\n"
    "            color: #00d4aa;\n"
    "            margin-bottom: 30px;\n"
    "            font-size: 2.5em;\n"
    "            text-shadow: 0 0 20px rgba(0, 212, 170, 0.3);\n"
    "        }\n"
    "        .status-bar {\n"
    "            background: rgba(0, 0, 0, 0.3);\n"
    "            border: 1px solid #00d4aa;\n"
    "            border-radius: 8px;\n"
    "            padding: 15px;\n"
    "            margin-bottom: 20px;\n"
    "            display: flex;\n"
    "            justify-content: space-around;\n"
    "            flex-wrap: wrap;\n"
    "        }\n"
    "        .status-item {\n"
    "            text-align: center;\n"
    "            padding: 5px 15px;\n"
    "        }\n"
    "        .status-label {\n"
    "            font-size: 0.85em;\n"
    "            color: #888;\n"
    "            margin-bottom: 5px;\n"
    "        }\n"
    "        .status-value {\n"
    "            font-size: 1.2em;\n"
    "            color: #00d4aa;\n"
    "            font-weight: bold;\n"
    "        }\n"
    "        .section {\n"
    "            background: rgba(0, 0, 0, 0.2);\n"
    "            border: 1px solid #333;\n"
    "            border-radius: 10px;\n"
    "            margin-bottom: 20px;\n"
    "            overflow: hidden;\n"
    "        }\n"
    "        .section-header {\n"
    "            background: linear-gradient(90deg, #0f3460 0%, #16213e 100%);\n"
    "            padding: 15px 20px;\n"
    "            font-size: 1.2em;\n"
    "            color: #00d4aa;\n"
    "            font-weight: bold;\n"
    "            border-bottom: 1px solid #333;\n"
    "        }\n"
    "        .section-content { padding: 20px; }\n"
    "        table {\n"
    "            width: 100%;\n"
    "            border-collapse: collapse;\n"
    "        }\n"
    "        th, td {\n"
    "            padding: 12px;\n"
    "            text-align: left;\n"
    "            border-bottom: 1px solid #333;\n"
    "        }\n"
    "        th {\n"
    "            color: #00d4aa;\n"
    "            font-weight: 600;\n"
    "            background: rgba(0, 212, 170, 0.05);\n"
    "        }\n"
    "        input[type=\"text\"] {\n"
    "            width: 100%;\n"
    "            padding: 8px 12px;\n"
    "            background: rgba(0, 0, 0, 0.3);\n"
    "            border: 1px solid #444;\n"
    "            border-radius: 4px;\n"
    "            color: #e0e0e0;\n"
    "            font-size: 0.95em;\n"
    "            transition: border-color 0.3s;\n"
    "        }\n"
    "        input[type=\"text\"]:focus {\n"
    "            outline: none;\n"
    "            border-color: #00d4aa;\n"
    "        }\n"
    "        .btn {\n"
    "            padding: 10px 25px;\n"
    "            border: none;\n"
    "            border-radius: 5px;\n"
    "            cursor: pointer;\n"
    "            font-size: 1em;\n"
    "            transition: all 0.3s;\n"
    "            margin: 5px;\n"
    "        }\n"
    "        .btn-primary {\n"
    "            background: linear-gradient(135deg, #00d4aa 0%, #00a884 100%);\n"
    "            color: #1a1a2e;\n"
    "            font-weight: bold;\n"
    "        }\n"
    "        .btn-primary:hover {\n"
    "            transform: translateY(-2px);\n"
    "            box-shadow: 0 5px 20px rgba(0, 212, 170, 0.4);\n"
    "        }\n"
    "        .btn-secondary {\n"
    "            background: rgba(255, 255, 255, 0.1);\n"
    "            color: #e0e0e0;\n"
    "            border: 1px solid #444;\n"
    "        }\n"
    "        .btn-secondary:hover {\n"
    "            background: rgba(255, 255, 255, 0.2);\n"
    "        }\n"
    "        .actions {\n"
    "            text-align: center;\n"
    "            padding: 20px;\n"
    "            background: rgba(0, 0, 0, 0.2);\n"
    "        }\n"
    "        .message {\n"
    "            position: fixed;\n"
    "            top: 20px;\n"
    "            right: 20px;\n"
    "            padding: 15px 25px;\n"
    "            border-radius: 8px;\n"
    "            color: white;\n"
    "            font-weight: bold;\n"
    "            z-index: 1000;\n"
    "            display: none;\n"
    "            animation: slideIn 0.3s ease;\n"
    "        }\n"
    "        .message.success { background: #00d4aa; color: #1a1a2e; }\n"
    "        .message.error { background: #e74c3c; }\n"
    "        @keyframes slideIn {\n"
    "            from { transform: translateX(100%); opacity: 0; }\n"
    "            to { transform: translateX(0); opacity: 1; }\n"
    "        }\n"
    "        .loading {\n"
    "            display: inline-block;\n"
    "            width: 20px;\n"
    "            height: 20px;\n"
    "            border: 3px solid rgba(0, 212, 170, 0.3);\n"
    "            border-radius: 50%;\n"
    "            border-top-color: #00d4aa;\n"
    "            animation: spin 1s ease-in-out infinite;\n"
    "        }\n"
    "        @keyframes spin { to { transform: rotate(360deg); } }\n"
    "    </style>\n"
    "</head>\n"
    "<body>\n"
    "    <div class=\"container\">\n"
    "        <h1>Edge Gateway 配置管理</h1>\n"
    "        \n"
    "        <div class=\"status-bar\" id=\"statusBar\">\n"
    "            <div class=\"status-item\">\n"
    "                <div class=\"status-label\">版本</div>\n"
    "                <div class=\"status-value\" id=\"version\">-</div>\n"
    "            </div>\n"
    "            <div class=\"status-item\">\n"
    "                <div class=\"status-label\">运行时间</div>\n"
    "                <div class=\"status-value\" id=\"uptime\">-</div>\n"
    "            </div>\n"
    "            <div class=\"status-item\">\n"
    "                <div class=\"status-label\">温度</div>\n"
    "                <div class=\"status-value\" id=\"temp\">-</div>\n"
    "            </div>\n"
    "            <div class=\"status-item\">\n"
    "                <div class=\"status-label\">湿度</div>\n"
    "                <div class=\"status-value\" id=\"humidity\">-</div>\n"
    "            </div>\n"
    "            <div class=\"status-item\">\n"
    "                <div class=\"status-label\">Modbus TCP</div>\n"
    "                <div class=\"status-value\" id=\"modbusTcp\">-</div>\n"
    "            </div>\n"
    "            <div class=\"status-item\">\n"
    "                <div class=\"status-label\">MQTT</div>\n"
    "                <div class=\"status-value\" id=\"mqtt\">-</div>\n"
    "            </div>\n"
    "        </div>\n"
    "        \n"
    "        <div id=\"configContainer\"></div>\n"
    "        \n"
    "        <div class=\"actions\">\n"
    "            <button class=\"btn btn-primary\" onclick=\"saveConfig()\">保存配置</button>\n"
    "            <button class=\"btn btn-secondary\" onclick=\"loadConfig()\">刷新</button>\n"
    "        </div>\n"
    "    </div>\n"
    "    \n"
    "    <div class=\"message\" id=\"message\"></div>\n"
    "    \n"
    "    <script>\n"
    "        let currentConfig = {};\n"
    "        \n"
    "        function showMessage(text, type) {\n"
    "            const msg = document.getElementById('message');\n"
    "            msg.textContent = text;\n"
    "            msg.className = 'message ' + type;\n"
    "            msg.style.display = 'block';\n"
    "            setTimeout(() => { msg.style.display = 'none'; }, 3000);\n"
    "        }\n"
    "        \n"
    "        async function loadConfig() {\n"
    "            try {\n"
    "                const response = await fetch('/api/config');\n"
    "                const data = await response.json();\n"
    "                currentConfig = data.sections;\n"
    "                renderConfig();\n"
    "            } catch (err) {\n"
    "                showMessage('加载配置失败: ' + err.message, 'error');\n"
    "            }\n"
    "        }\n"
    "        \n"
    "        function renderConfig() {\n"
    "            const container = document.getElementById('configContainer');\n"
    "            container.innerHTML = '';\n"
    "            \n"
    "            for (const [sectionName, keys] of Object.entries(currentConfig)) {\n"
    "                const sectionDiv = document.createElement('div');\n"
    "                sectionDiv.className = 'section';\n"
    "                \n"
    "                const headerDiv = document.createElement('div');\n"
    "                headerDiv.className = 'section-header';\n"
    "                headerDiv.textContent = sectionName;\n"
    "                sectionDiv.appendChild(headerDiv);\n"
    "                \n"
    "                const contentDiv = document.createElement('div');\n"
    "                contentDiv.className = 'section-content';\n"
    "                \n"
    "                const table = document.createElement('table');\n"
    "                const thead = document.createElement('thead');\n"
    "                thead.innerHTML = '<tr><th style=\"width: 40%\">配置项</th><th style=\"width: 60%\">值</th></tr>';\n"
    "                table.appendChild(thead);\n"
    "                \n"
    "                const tbody = document.createElement('tbody');\n"
    "                for (const [key, value] of Object.entries(keys)) {\n"
    "                    const row = document.createElement('tr');\n"
    "                    row.innerHTML = \n"
    "                        '<td>' + key + '</td>' +\n"
    "                        '<td><input type=\"text\" data-section=\"' + sectionName + '\" data-key=\"' + key + '\" value=\"' + (value || '') + '\"></td>';\n"
    "                    tbody.appendChild(row);\n"
    "                }\n"
    "                table.appendChild(tbody);\n"
    "                contentDiv.appendChild(table);\n"
    "                sectionDiv.appendChild(contentDiv);\n"
    "                container.appendChild(sectionDiv);\n"
    "            }\n"
    "        }\n"
    "        \n"
    "        async function saveConfig() {\n"
    "            const inputs = document.querySelectorAll('input[data-section]');\n"
    "            let changes = [];\n"
    "            \n"
    "            inputs.forEach(input => {\n"
    "                const section = input.dataset.section;\n"
    "                const key = input.dataset.key;\n"
    "                const value = input.value;\n"
    "                if (currentConfig[section][key] !== value) {\n"
    "                    changes.push({section, key, value});\n"
    "                }\n"
    "            });\n"
    "            \n"
    "            if (changes.length === 0) {\n"
    "                showMessage('没有需要保存的更改', 'success');\n"
    "                return;\n"
    "            }\n"
    "            \n"
    "            try {\n"
    "                for (const change of changes) {\n"
    "                    const response = await fetch('/api/config', {\n"
    "                        method: 'POST',\n"
    "                        headers: {'Content-Type': 'application/json'},\n"
    "                        body: JSON.stringify(change)\n"
    "                    });\n"
    "                    const result = await response.json();\n"
    "                    if (result.status !== 'ok') {\n"
    "                        throw new Error('保存失败: ' + (result.error || '未知错误'));\n"
    "                    }\n"
    "                }\n"
    "                showMessage('配置保存成功', 'success');\n"
    "                loadConfig();\n"
    "            } catch (err) {\n"
    "                showMessage(err.message, 'error');\n"
    "            }\n"
    "        }\n"
    "        \n"
    "        async function loadStatus() {\n"
    "            try {\n"
    "                const response = await fetch('/api/status');\n"
    "                const data = await response.json();\n"
    "                document.getElementById('version').textContent = data.version || '-';\n"
    "                document.getElementById('uptime').textContent = formatUptime(data.uptime || 0);\n"
    "                document.getElementById('temp').textContent = (data.sensors && data.sensors.temperature !== undefined) ? data.sensors.temperature + '\\u00b0C' : '-';\n"
    "                document.getElementById('humidity').textContent = (data.sensors && data.sensors.humidity !== undefined) ? data.sensors.humidity + '%' : '-';\n"
    "                document.getElementById('modbusTcp').textContent = (data.modules && data.modules.modbus_tcp) || '-';\n"
    "                document.getElementById('mqtt').textContent = (data.modules && data.modules.mqtt) || '-';\n"
    "            } catch (err) {\n"
    "                console.error('加载状态失败:', err);\n"
    "            }\n"
    "        }\n"
    "        \n"
    "        function formatUptime(seconds) {\n"
    "            const hours = Math.floor(seconds / 3600);\n"
    "            const mins = Math.floor((seconds % 3600) / 60);\n"
    "            const secs = seconds % 60;\n"
    "            return hours.toString().padStart(2, '0') + ':' + mins.toString().padStart(2, '0') + ':' + secs.toString().padStart(2, '0');\n"
    "        }\n"
    "        \n"
    "        loadConfig();\n"
    "        loadStatus();\n"
    "        setInterval(loadStatus, 5000);\n"
    "    </script>\n"
    "</body>\n"
    "</html>\n";

/* 发送 HTTP 响应 */
static void send_response(int client_fd, int status_code, const char *content_type, const char *body)
{
    const char *status_text;
    switch (status_code) {
        case 200: status_text = "OK"; break;
        case 400: status_text = "Bad Request"; break;
        case 404: status_text = "Not Found"; break;
        case 405: status_text = "Method Not Allowed"; break;
        case 500: status_text = "Internal Server Error"; break;
        default: status_text = "Unknown"; break;
    }
    
    char response[WEB_MAX_RESPONSE_SIZE];
    size_t body_len = body ? strlen(body) : 0;
    
    size_t header_len = snprintf(response, sizeof(response),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
        "Access-Control-Allow-Headers: Content-Type\r\n"
        "Connection: close\r\n"
        "\r\n",
        status_code, status_text, content_type, body_len);
    
    if (body && body_len > 0) {
        if (header_len + body_len < sizeof(response)) {
            memcpy(response + header_len, body, body_len);
            header_len += body_len;
        }
    }
    
    send(client_fd, response, (int)header_len, 0);
}

/* 转义 JSON 字符串 */
static void json_escape(char *dst, const char *src, size_t dst_size)
{
    size_t j = 0;
    for (size_t i = 0; src[i] && j < dst_size - 1; i++) {
        switch (src[i]) {
            case '"':
                if (j < dst_size - 2) { dst[j++] = '\\'; dst[j++] = '"'; }
                break;
            case '\\':
                if (j < dst_size - 2) { dst[j++] = '\\'; dst[j++] = '\\'; }
                break;
            case '\n':
                if (j < dst_size - 2) { dst[j++] = '\\'; dst[j++] = 'n'; }
                break;
            case '\r':
                if (j < dst_size - 2) { dst[j++] = '\\'; dst[j++] = 'r'; }
                break;
            case '\t':
                if (j < dst_size - 2) { dst[j++] = '\\'; dst[j++] = 't'; }
                break;
            default:
                dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
}

/* 处理 GET /api/config - 读取配置并转为 JSON */
static void handle_api_config_get(int client_fd)
{
    /* 优先使用 config_manager 中保存的配置文件路径 */
    const char *config_file = config_get_file_path();
    FILE *fp = NULL;
    
    if (config_file) {
        fp = fopen(config_file, "r");
    }
    if (!fp) {
        config_file = config_get_string("general", "config_file", "config/gateway.ini");
        fp = fopen(config_file, "r");
    }
    if (!fp) {
        fp = fopen("config/gateway.ini", "r");
    }
    if (!fp) {
        send_response(client_fd, 500, "application/json", "{\"error\":\"cannot open config file\"}");
        return;
    }
    
    char response[WEB_MAX_RESPONSE_SIZE];
    char *p = response;
    size_t remaining = sizeof(response) - 1;
    int n;
    
    n = snprintf(p, remaining, "{\"sections\": {");
    if (n < 0 || (size_t)n >= remaining) {
        fclose(fp);
        send_response(client_fd, 500, "application/json", "{\"error\":\"response buffer overflow\"}");
        return;
    }
    p += n; remaining -= (size_t)n;
    
    char line[512];
    char current_section[64] = "";
    int first_section = 1;
    int first_key = 1;
    
    while (fgets(line, sizeof(line), fp) && remaining > 256) {
        /* 去除换行符 */
        line[strcspn(line, "\r\n")] = '\0';
        
        /* 跳过空行和注释 */
        char *trimmed = line;
        while (*trimmed == ' ' || *trimmed == '\t') trimmed++;
        if (*trimmed == '\0' || *trimmed == '#') continue;
        
        /* 解析 section */
        if (trimmed[0] == '[') {
            char *end = strchr(trimmed, ']');
            if (end) {
                /* 关闭上一个 section */
                if (current_section[0]) {
                    n = snprintf(p, remaining, "}");
                    if (n < 0 || (size_t)n >= remaining) {
                        remaining = 0;
                        break;
                    }
                    p += n; remaining -= (size_t)n;
                }
                
                *end = '\0';
                strncpy(current_section, trimmed + 1, sizeof(current_section) - 1);
                current_section[sizeof(current_section) - 1] = '\0';
                
                if (!first_section) {
                    n = snprintf(p, remaining, ", ");
                    if (n < 0 || (size_t)n >= remaining) {
                        remaining = 0;
                        break;
                    }
                    p += n; remaining -= (size_t)n;
                }
                first_section = 0;
                first_key = 1;
                
                char section_escaped[128];
                json_escape(section_escaped, current_section, sizeof(section_escaped));
                n = snprintf(p, remaining, "\"%s\": {", section_escaped);
                if (n < 0 || (size_t)n >= remaining) {
                    remaining = 0;
                    break;
                }
                p += n; remaining -= (size_t)n;
            }
        }
        /* 解析 key = value */
        else if (current_section[0]) {
            char *eq = strchr(trimmed, '=');
            if (eq) {
                *eq = '\0';
                char *key = trimmed;
                char *value = eq + 1;
                
                /* 去除空格 */
                while (*key == ' ' || *key == '\t') key++;
                char *key_end = key + strlen(key) - 1;
                while (key_end > key && (*key_end == ' ' || *key_end == '\t')) *key_end-- = '\0';
                
                while (*value == ' ' || *value == '\t') value++;
                char *val_end = value + strlen(value) - 1;
                while (val_end > value && (*val_end == ' ' || *val_end == '\t')) *val_end-- = '\0';
                
                if (!first_key) {
                    n = snprintf(p, remaining, ", ");
                    if (n < 0 || (size_t)n >= remaining) {
                        remaining = 0;
                        break;
                    }
                    p += n; remaining -= (size_t)n;
                }
                first_key = 0;
                
                char key_escaped[128], value_escaped[256];
                json_escape(key_escaped, key, sizeof(key_escaped));
                json_escape(value_escaped, value, sizeof(value_escaped));
                
                n = snprintf(p, remaining, "\"%s\": \"%s\"", key_escaped, value_escaped);
                if (n < 0 || (size_t)n >= remaining) {
                    remaining = 0;
                    break;
                }
                p += n; remaining -= (size_t)n;
            }
        }
    }
    
    fclose(fp);
    
    if (remaining == 0) {
        send_response(client_fd, 500, "application/json", "{\"error\":\"response buffer overflow\"}");
        return;
    }
    
    /* 关闭最后一个 section */
    if (current_section[0]) {
        n = snprintf(p, remaining, "}");
        if (n < 0 || (size_t)n >= remaining) {
            send_response(client_fd, 500, "application/json", "{\"error\":\"response buffer overflow\"}");
            return;
        }
        p += n; remaining -= (size_t)n;
    }
    
    n = snprintf(p, remaining, "}}");
    if (n < 0 || (size_t)n >= remaining) {
        send_response(client_fd, 500, "application/json", "{\"error\":\"response buffer overflow\"}");
        return;
    }
    p += n;
    
    send_response(client_fd, 200, "application/json", response);
}

/* 处理 POST /api/config - 修改配置 */
static void handle_api_config_post(int client_fd, const char *body)
{
    char section[64] = "";
    char key[64] = "";
    char value[256] = "";
    
    /* 手动解析 JSON: {"section":"xxx","key":"xxx","value":"xxx"} */
    const char *p = body;
    while (*p) {
        /* 查找 key */
        const char *key_start = strchr(p, '"');
        if (!key_start) break;
        key_start++;
        const char *key_end = strchr(key_start, '"');
        if (!key_end) break;
        
        char json_key[32];
        size_t key_len = key_end - key_start;
        if (key_len >= sizeof(json_key)) key_len = sizeof(json_key) - 1;
        strncpy(json_key, key_start, key_len);
        json_key[key_len] = '\0';
        
        /* 查找 value */
        const char *val_start = strchr(key_end, ':');
        if (!val_start) break;
        val_start++;
        while (*val_start == ' ' || *val_start == '\t') val_start++;
        
        char json_val[256] = "";
        if (*val_start == '"') {
            val_start++;
            const char *val_end = strchr(val_start, '"');
            if (val_end) {
                size_t val_len = val_end - val_start;
                if (val_len >= sizeof(json_val)) val_len = sizeof(json_val) - 1;
                strncpy(json_val, val_start, val_len);
                json_val[val_len] = '\0';
            }
            p = val_end ? val_end + 1 : val_start;
        } else {
            /* 非字符串值 */
            const char *val_end = val_start;
            while (*val_end && *val_end != ',' && *val_end != '}') val_end++;
            size_t val_len = val_end - val_start;
            if (val_len >= sizeof(json_val)) val_len = sizeof(json_val) - 1;
            strncpy(json_val, val_start, val_len);
            json_val[val_len] = '\0';
            p = val_end;
        }
        
        if (strcmp(json_key, "section") == 0) {
            strncpy(section, json_val, sizeof(section) - 1);
            section[sizeof(section) - 1] = '\0';
        } else if (strcmp(json_key, "key") == 0) {
            strncpy(key, json_val, sizeof(key) - 1);
            key[sizeof(key) - 1] = '\0';
        } else if (strcmp(json_key, "value") == 0) {
            strncpy(value, json_val, sizeof(value) - 1);
            value[sizeof(value) - 1] = '\0';
        }
        
        /* 跳过逗号 */
        const char *comma = strchr(p, ',');
        if (comma) p = comma + 1;
        else break;
    }
    
    if (!section[0] || !key[0]) {
        send_response(client_fd, 400, "application/json", "{\"error\":\"missing section or key\"}");
        return;
    }
    
    /* 读取配置文件并修改 */
    /* 优先使用 config_manager 中保存的配置文件路径 */
    const char *config_file = config_get_file_path();
    if (!config_file) {
        config_file = config_get_string("general", "config_file", "config/gateway.ini");
    }
    char temp_file[512];
    snprintf(temp_file, sizeof(temp_file), "%s.tmp", config_file);
    
    FILE *fp_in = fopen(config_file, "r");
    if (!fp_in) {
        send_response(client_fd, 500, "application/json", "{\"error\":\"cannot open config file\"}");
        return;
    }
    
    FILE *fp_out = fopen(temp_file, "w");
    if (!fp_out) {
        fclose(fp_in);
        send_response(client_fd, 500, "application/json", "{\"error\":\"cannot create temp file\"}");
        return;
    }
    
    char line[512];
    char current_section[64] = "";
    
    while (fgets(line, sizeof(line), fp_in)) {
        char line_copy[512];
        strncpy(line_copy, line, sizeof(line_copy) - 1);
        line_copy[sizeof(line_copy) - 1] = '\0';
        
        /* 去除换行符用于解析 */
        line_copy[strcspn(line_copy, "\r\n")] = '\0';
        
        char *trimmed = line_copy;
        while (*trimmed == ' ' || *trimmed == '\t') trimmed++;
        
        /* 检查是否是 section */
        if (trimmed[0] == '[') {
            char *end = strchr(trimmed, ']');
            if (end) {
                *end = '\0';
                strncpy(current_section, trimmed + 1, sizeof(current_section) - 1);
                current_section[sizeof(current_section) - 1] = '\0';
            }
        }
        /* 检查是否是目标 key */
        else if (strcmp(current_section, section) == 0 && trimmed[0] != '#' && trimmed[0] != '\0') {
            char *eq = strchr(trimmed, '=');
            if (eq) {
                *eq = '\0';
                char *k = trimmed;
                while (*k == ' ' || *k == '\t') k++;
                char *k_end = k + strlen(k) - 1;
                while (k_end > k && (*k_end == ' ' || *k_end == '\t')) *k_end-- = '\0';
                
                if (strcmp(k, key) == 0) {
                    /* 找到目标 key，写入新值 */
                    fprintf(fp_out, "%s = %s\n", key, value);
                    continue; /* 跳过原始行 */
                }
            }
        }
        
        fputs(line, fp_out);
    }
    
    fclose(fp_in);
    fclose(fp_out);
    
    /* 替换原文件 */
    if (rename(temp_file, config_file) != 0) {
        send_response(client_fd, 500, "application/json", "{\"error\":\"cannot save config\"}");
        return;
    }
    
    /* 触发热加载 */
    config_reload();
    
    send_response(client_fd, 200, "application/json", "{\"status\":\"ok\"}");
}

/* 处理 GET /api/status - 获取系统状态 */
static void handle_api_status(int client_fd)
{
    /* 从 data_model 读取传感器数据 */
    uint16_t temp_raw = 0, humidity_raw = 0, pressure_raw = 0;
    data_model_read_input_registers(REG_ADDR_TEMP_HUMIDITY_BASE, 1, &temp_raw);
    data_model_read_input_registers(REG_ADDR_TEMP_HUMIDITY_BASE + 1, 1, &humidity_raw);
    data_model_read_input_registers(REG_ADDR_PRESSURE_BASE, 1, &pressure_raw);
    
    /* 转换为实际值（原始值是放大了10倍的整数） */
    float temperature = temp_raw / 10.0f;
    float humidity = humidity_raw / 10.0f;
    float pressure = pressure_raw / 10.0f;
    
    /* 获取运行时间（简化实现） */
    static time_t start_time = 0;
    if (start_time == 0) start_time = time(NULL);
    long uptime = (long)(time(NULL) - start_time);
    
    /* 构建 JSON 响应 */
    char response[WEB_MAX_RESPONSE_SIZE];
    snprintf(response, sizeof(response),
        "{"
        "\"version\":\"%s\","
        "\"uptime\":%ld,"
        "\"sensors\":{"
        "\"temperature\":%.1f,"
        "\"humidity\":%.1f,"
        "\"pressure\":%.1f"
        "},"
        "\"modules\":{"
        "\"modbus_tcp\":\"running\","
        "\"mqtt\":\"running\""
        "}"
        "}",
        EG_VERSION_STRING,
        uptime,
        temperature,
        humidity,
        pressure
    );
    
    send_response(client_fd, 200, "application/json", response);
}

/* 处理静态页面请求 */
static void handle_static_page(int client_fd, const char *path)
{
    (void)path;
    send_response(client_fd, 200, "text/html; charset=utf-8", INDEX_HTML);
}

/* 处理客户端请求 */
static void handle_client(int client_fd)
{
    char request[WEB_MAX_REQUEST_SIZE];
    int received = recv(client_fd, request, sizeof(request) - 1, 0);
    
    if (received <= 0) {
        close(client_fd);
        return;
    }
    
    request[received] = '\0';
    
    /* 解析 HTTP 方法和路径 */
    char method[16] = "";
    char path[256] = "";
    
    if (sscanf(request, "%15s %255s", method, path) != 2) {
        send_response(client_fd, 400, "application/json", "{\"error\":\"bad request\"}");
        close(client_fd);
        return;
    }
    
    /* 查找请求体 */
    const char *body = strstr(request, "\r\n\r\n");
    if (body) body += 4;
    else body = "";
    
    /* 路由分发 */
    if (strcmp(method, "GET") == 0) {
        if (strcmp(path, "/api/config") == 0) {
            handle_api_config_get(client_fd);
        } else if (strcmp(path, "/api/status") == 0) {
            handle_api_status(client_fd);
        } else if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0) {
            handle_static_page(client_fd, path);
        } else {
            send_response(client_fd, 404, "application/json", "{\"error\":\"not found\"}");
        }
    } else if (strcmp(method, "POST") == 0) {
        if (strcmp(path, "/api/config") == 0) {
            handle_api_config_post(client_fd, body);
        } else {
            send_response(client_fd, 404, "application/json", "{\"error\":\"not found\"}");
        }
    } else if (strcmp(method, "OPTIONS") == 0) {
        /* CORS 预检请求 */
        send_response(client_fd, 200, "text/plain", "");
    } else {
        send_response(client_fd, 405, "application/json", "{\"error\":\"method not allowed\"}");
    }
    
    close(client_fd);
}

/* Web 服务器线程 */
static void *web_server_thread(void *arg)
{
    (void)arg;
    
    LOG_I("Web server thread started on port %d", g_web.port);
    
    while (g_web.running) {
        struct pollfd pfd;
        pfd.fd = g_web.server_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        
        int ret = poll(&pfd, 1, 1000); /* 1000ms timeout */
        
        if (ret < 0) {
            if (errno == EINTR) continue;
            LOG_E("poll error: %s", strerror(errno));
            break;
        }
        
        if (ret == 0) continue; /* timeout */
        
        if (pfd.revents & POLLIN) {
            struct sockaddr_in client_addr;
            socklen_t addr_len = sizeof(client_addr);
            
            int client_fd = accept(g_web.server_fd, (struct sockaddr *)&client_addr, &addr_len);
            if (client_fd < 0) {
                LOG_W("accept failed: %s", strerror(errno));
                continue;
            }
            
            /* 设置接收超时 */
            struct timeval recv_timeout;
            recv_timeout.tv_sec = 5;
            recv_timeout.tv_usec = 0;
            setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &recv_timeout, sizeof(recv_timeout));
            
            handle_client(client_fd);
        }
    }
    
    LOG_I("Web server thread stopped");
    return NULL;
}

/* 初始化 Web 服务器 */
int web_server_init(void)
{
    memset(&g_web, 0, sizeof(g_web));
    
    /* 从配置读取 */
    g_web.enable = config_get_bool("web", "enable", false);
    g_web.port = config_get_int("web", "port", 8080);
    
    const char *doc_root = config_get_string("web", "document_root", "src/web/static");
    strncpy(g_web.document_root, doc_root, sizeof(g_web.document_root) - 1);
    g_web.document_root[sizeof(g_web.document_root) - 1] = '\0';
    
    if (!g_web.enable) {
        LOG_I("Web server disabled in config");
        return EG_OK;
    }
    
    /* 创建 socket */
    g_web.server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (g_web.server_fd < 0) {
        LOG_E("Failed to create socket: %s", strerror(errno));
        return EG_ERR_IO;
    }
    
    /* 允许地址重用 */
    int opt = 1;
    if (setsockopt(g_web.server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        LOG_W("Failed to set SO_REUSEADDR: %s", strerror(errno));
    }
    
    /* 绑定地址 */
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(g_web.port);
    
    if (bind(g_web.server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        LOG_E("Failed to bind to port %d: %s", g_web.port, strerror(errno));
        close(g_web.server_fd);
        g_web.server_fd = -1;
        return EG_ERR_IO;
    }
    
    /* 开始监听 */
    if (listen(g_web.server_fd, 5) < 0) {
        LOG_E("Failed to listen: %s", strerror(errno));
        close(g_web.server_fd);
        g_web.server_fd = -1;
        return EG_ERR_IO;
    }
    
    /* 设置非阻塞模式 */
    int flags = fcntl(g_web.server_fd, F_GETFL, 0);
    fcntl(g_web.server_fd, F_SETFL, flags | O_NONBLOCK);
    
    LOG_I("Web server initialized on port %d", g_web.port);
    return EG_OK;
}

/* 启动 Web 服务器线程 */
int web_server_start(void)
{
    if (!g_web.enable) {
        return EG_OK;
    }
    
    if (g_web.server_fd < 0) {
        LOG_E("Web server not initialized");
        return EG_ERR_NOT_INIT;
    }
    
    if (g_web.running) {
        LOG_W("Web server already running");
        return EG_OK;
    }
    
    g_web.running = 1;
    
    if (pthread_create(&g_web.thread, NULL, web_server_thread, NULL) != 0) {
        LOG_E("Failed to create web server thread: %s", strerror(errno));
        g_web.running = 0;
        return EG_ERR_GENERAL;
    }
    
    LOG_I("Web server started");
    return EG_OK;
}

/* 停止 Web 服务器 */
void web_server_stop(void)
{
    if (!g_web.running) {
        return;
    }
    
    g_web.running = 0;
    
    if (g_web.server_fd >= 0) {
        close(g_web.server_fd);
        g_web.server_fd = -1;
    }
    
    pthread_join(g_web.thread, NULL);
    
    LOG_I("Web server stopped");
}

/* 获取 Web 服务器端口 */
int web_server_get_port(void)
{
    return g_web.enable ? g_web.port : -1;
}
