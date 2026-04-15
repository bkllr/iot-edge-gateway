#include "opcua_server.h"
#include "data_model.h"
#include "config_manager.h"
#include "logger.h"

/* 检测 open62541 是否可用 */
#if defined(HAS_OPEN62541)

/* 包含 open62541 头文件 */
#ifdef UA_ENABLE_AMALGAMATION
#include <open62541.h>
#else
#include <open62541/server.h>
#include <open62541/server_config_default.h>
#endif

/* RTU 最大从站数 */
#define OPCUA_MAX_RTU_SLAVES    3
#define OPCUA_MAX_REGS_PER_SLAVE 10

typedef struct {
    UA_Server *server;
    pthread_t thread;
    volatile int running;
    bool enable;
    int port;
    /* 节点 ID 保存，用于更新值 */
    UA_NodeId temp_node;
    UA_NodeId humi_node;
    UA_NodeId pressure_node;
    UA_NodeId rtu_nodes[OPCUA_MAX_RTU_SLAVES][OPCUA_MAX_REGS_PER_SLAVE];
    int rtu_slave_count;
    int rtu_reg_count;
} opcua_server_ctx_t;

static opcua_server_ctx_t g_opcua = {0};

/* 内部函数声明 */
static int add_sensor_nodes(UA_Server *server);
static int add_rtu_nodes(UA_Server *server);
static void update_node_values(void);
static void *opcua_server_thread(void *arg);

/* 添加传感器节点 */
static int add_sensor_nodes(UA_Server *server)
{
    UA_StatusCode retval;

    /* 创建 EdgeGateway 文件夹节点 */
    UA_ObjectAttributes gatewayAttr = UA_ObjectAttributes_default;
    gatewayAttr.displayName = UA_LOCALIZEDTEXT("en-US", "EdgeGateway");
    UA_NodeId gatewayNodeId = UA_NODEID_STRING(1, "EdgeGateway");
    UA_QualifiedName gatewayName = UA_QUALIFIEDNAME(1, "EdgeGateway");
    retval = UA_Server_addObjectNode(server, gatewayNodeId,
                                     UA_NODEID_NUMERIC(0, UA_NS0ID_OBJECTSFOLDER),
                                     UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES),
                                     gatewayName,
                                     UA_NODEID_NUMERIC(0, UA_NS0ID_FOLDERTYPE),
                                     gatewayAttr, NULL, NULL);
    if (retval != UA_STATUSCODE_GOOD) {
        LOG_E("Failed to add EdgeGateway folder: 0x%08x", retval);
        return EG_ERR_GENERAL;
    }

    /* 创建 Sensors 文件夹节点 */
    UA_ObjectAttributes sensorsAttr = UA_ObjectAttributes_default;
    sensorsAttr.displayName = UA_LOCALIZEDTEXT("en-US", "Sensors");
    UA_NodeId sensorsNodeId = UA_NODEID_STRING(1, "Sensors");
    UA_QualifiedName sensorsName = UA_QUALIFIEDNAME(1, "Sensors");
    retval = UA_Server_addObjectNode(server, sensorsNodeId,
                                     gatewayNodeId,
                                     UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES),
                                     sensorsName,
                                     UA_NODEID_NUMERIC(0, UA_NS0ID_FOLDERTYPE),
                                     sensorsAttr, NULL, NULL);
    if (retval != UA_STATUSCODE_GOOD) {
        LOG_E("Failed to add Sensors folder: 0x%08x", retval);
        return EG_ERR_GENERAL;
    }

    /* 创建 Temperature 变量节点 */
    UA_VariableAttributes tempAttr = UA_VariableAttributes_default;
    UA_Float tempValue = 0.0f;
    UA_Variant_setScalar(&tempAttr.value, &tempValue, &UA_TYPES[UA_TYPES_FLOAT]);
    tempAttr.displayName = UA_LOCALIZEDTEXT("en-US", "Temperature");
    tempAttr.description = UA_LOCALIZEDTEXT("en-US", "Temperature in Celsius");
    tempAttr.dataType = UA_TYPES[UA_TYPES_FLOAT].typeId;
    tempAttr.accessLevel = UA_ACCESSLEVELMASK_READ;
    g_opcua.temp_node = UA_NODEID_STRING(1, "Temperature");
    retval = UA_Server_addVariableNode(server, g_opcua.temp_node,
                                       sensorsNodeId,
                                       UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES),
                                       UA_QUALIFIEDNAME(1, "Temperature"),
                                       UA_NODEID_NUMERIC(0, UA_NS0ID_BASEDATAVARIABLETYPE),
                                       tempAttr, NULL, NULL);
    if (retval != UA_STATUSCODE_GOOD) {
        LOG_E("Failed to add Temperature node: 0x%08x", retval);
        return EG_ERR_GENERAL;
    }

    /* 创建 Humidity 变量节点 */
    UA_VariableAttributes humiAttr = UA_VariableAttributes_default;
    UA_Float humiValue = 0.0f;
    UA_Variant_setScalar(&humiAttr.value, &humiValue, &UA_TYPES[UA_TYPES_FLOAT]);
    humiAttr.displayName = UA_LOCALIZEDTEXT("en-US", "Humidity");
    humiAttr.description = UA_LOCALIZEDTEXT("en-US", "Humidity in percentage");
    humiAttr.dataType = UA_TYPES[UA_TYPES_FLOAT].typeId;
    humiAttr.accessLevel = UA_ACCESSLEVELMASK_READ;
    g_opcua.humi_node = UA_NODEID_STRING(1, "Humidity");
    retval = UA_Server_addVariableNode(server, g_opcua.humi_node,
                                       sensorsNodeId,
                                       UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES),
                                       UA_QUALIFIEDNAME(1, "Humidity"),
                                       UA_NODEID_NUMERIC(0, UA_NS0ID_BASEDATAVARIABLETYPE),
                                       humiAttr, NULL, NULL);
    if (retval != UA_STATUSCODE_GOOD) {
        LOG_E("Failed to add Humidity node: 0x%08x", retval);
        return EG_ERR_GENERAL;
    }

    /* 创建 Pressure 变量节点 */
    UA_VariableAttributes pressAttr = UA_VariableAttributes_default;
    UA_Float pressValue = 0.0f;
    UA_Variant_setScalar(&pressAttr.value, &pressValue, &UA_TYPES[UA_TYPES_FLOAT]);
    pressAttr.displayName = UA_LOCALIZEDTEXT("en-US", "Pressure");
    pressAttr.description = UA_LOCALIZEDTEXT("en-US", "Pressure in hPa");
    pressAttr.dataType = UA_TYPES[UA_TYPES_FLOAT].typeId;
    pressAttr.accessLevel = UA_ACCESSLEVELMASK_READ;
    g_opcua.pressure_node = UA_NODEID_STRING(1, "Pressure");
    retval = UA_Server_addVariableNode(server, g_opcua.pressure_node,
                                       sensorsNodeId,
                                       UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES),
                                       UA_QUALIFIEDNAME(1, "Pressure"),
                                       UA_NODEID_NUMERIC(0, UA_NS0ID_BASEDATAVARIABLETYPE),
                                       pressAttr, NULL, NULL);
    if (retval != UA_STATUSCODE_GOOD) {
        LOG_E("Failed to add Pressure node: 0x%08x", retval);
        return EG_ERR_GENERAL;
    }

    LOG_I("Sensor nodes added successfully");
    return EG_OK;
}

/* 添加 RTU 节点 */
static int add_rtu_nodes(UA_Server *server)
{
    UA_StatusCode retval;

    /* 获取 RTU 配置 */
    g_opcua.rtu_slave_count = config_get_int("modbus_rtu", "slave_count", OPCUA_MAX_RTU_SLAVES);
    if (g_opcua.rtu_slave_count > OPCUA_MAX_RTU_SLAVES) {
        g_opcua.rtu_slave_count = OPCUA_MAX_RTU_SLAVES;
    }
    g_opcua.rtu_reg_count = config_get_int("modbus_rtu", "read_count", OPCUA_MAX_REGS_PER_SLAVE);
    if (g_opcua.rtu_reg_count > OPCUA_MAX_REGS_PER_SLAVE) {
        g_opcua.rtu_reg_count = OPCUA_MAX_REGS_PER_SLAVE;
    }

    /* 创建 RTU 文件夹节点 */
    UA_ObjectAttributes rtuAttr = UA_ObjectAttributes_default;
    rtuAttr.displayName = UA_LOCALIZEDTEXT("en-US", "RTU");
    UA_NodeId rtuNodeId = UA_NODEID_STRING(1, "RTU");
    UA_QualifiedName rtuName = UA_QUALIFIEDNAME(1, "RTU");
    retval = UA_Server_addObjectNode(server, rtuNodeId,
                                     UA_NODEID_STRING(1, "EdgeGateway"),
                                     UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES),
                                     rtuName,
                                     UA_NODEID_NUMERIC(0, UA_NS0ID_FOLDERTYPE),
                                     rtuAttr, NULL, NULL);
    if (retval != UA_STATUSCODE_GOOD) {
        LOG_E("Failed to add RTU folder: 0x%08x", retval);
        return EG_ERR_GENERAL;
    }

    /* 为每个从站创建节点 */
    for (int slave = 0; slave < g_opcua.rtu_slave_count; slave++) {
        char slaveName[32];
        char slaveNodeIdStr[32];
        snprintf(slaveName, sizeof(slaveName), "Slave%d", slave + 1);
        snprintf(slaveNodeIdStr, sizeof(slaveNodeIdStr), "RTU.Slave%d", slave + 1);

        UA_ObjectAttributes slaveAttr = UA_ObjectAttributes_default;
        slaveAttr.displayName = UA_LOCALIZEDTEXT("en-US", slaveName);
        UA_NodeId slaveNodeId = UA_NODEID_STRING(1, slaveNodeIdStr);
        UA_QualifiedName slaveQName = UA_QUALIFIEDNAME(1, slaveName);
        retval = UA_Server_addObjectNode(server, slaveNodeId,
                                         rtuNodeId,
                                         UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES),
                                         slaveQName,
                                         UA_NODEID_NUMERIC(0, UA_NS0ID_FOLDERTYPE),
                                         slaveAttr, NULL, NULL);
        if (retval != UA_STATUSCODE_GOOD) {
            LOG_E("Failed to add %s folder: 0x%08x", slaveName, retval);
            continue;
        }

        /* 为每个寄存器创建变量节点 */
        for (int reg = 0; reg < g_opcua.rtu_reg_count; reg++) {
            char regName[32];
            char regNodeIdStr[64];
            snprintf(regName, sizeof(regName), "Reg%d", reg);
            snprintf(regNodeIdStr, sizeof(regNodeIdStr), "RTU.Slave%d.Reg%d", slave + 1, reg);

            UA_VariableAttributes regAttr = UA_VariableAttributes_default;
            UA_UInt16 regValue = 0;
            UA_Variant_setScalar(&regAttr.value, &regValue, &UA_TYPES[UA_TYPES_UINT16]);
            regAttr.displayName = UA_LOCALIZEDTEXT("en-US", regName);
            regAttr.dataType = UA_TYPES[UA_TYPES_UINT16].typeId;
            regAttr.accessLevel = UA_ACCESSLEVELMASK_READ;
            g_opcua.rtu_nodes[slave][reg] = UA_NODEID_STRING_ALLOC(1, regNodeIdStr);
            retval = UA_Server_addVariableNode(server, g_opcua.rtu_nodes[slave][reg],
                                               slaveNodeId,
                                               UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES),
                                               UA_QUALIFIEDNAME(1, regName),
                                               UA_NODEID_NUMERIC(0, UA_NS0ID_BASEDATAVARIABLETYPE),
                                               regAttr, NULL, NULL);
            if (retval != UA_STATUSCODE_GOOD) {
                LOG_E("Failed to add %s: 0x%08x", regNodeIdStr, retval);
            }
        }
    }

    LOG_I("RTU nodes added successfully (%d slaves, %d regs each)",
          g_opcua.rtu_slave_count, g_opcua.rtu_reg_count);
    return EG_OK;
}

/* 更新节点值 */
static void update_node_values(void)
{
    uint16_t regs[2];
    UA_Variant value;

    /* 更新温度 */
    if (data_model_read_input_registers(REG_ADDR_TEMP_HUMIDITY_BASE, 2, regs) == EG_OK) {
        UA_Float temp = regs[0] / 10.0f;
        UA_Variant_setScalar(&value, &temp, &UA_TYPES[UA_TYPES_FLOAT]);
        UA_Server_writeValue(g_opcua.server, g_opcua.temp_node, value);

        UA_Float humi = regs[1] / 10.0f;
        UA_Variant_setScalar(&value, &humi, &UA_TYPES[UA_TYPES_FLOAT]);
        UA_Server_writeValue(g_opcua.server, g_opcua.humi_node, value);
    }

    /* 更新压力 */
    if (data_model_read_input_registers(REG_ADDR_PRESSURE_BASE, 1, regs) == EG_OK) {
        UA_Float press = regs[0] / 10.0f;
        UA_Variant_setScalar(&value, &press, &UA_TYPES[UA_TYPES_FLOAT]);
        UA_Server_writeValue(g_opcua.server, g_opcua.pressure_node, value);
    }

    /* 更新 RTU 数据 */
    for (int slave = 0; slave < g_opcua.rtu_slave_count; slave++) {
        uint16_t base_addr = REG_ADDR_RTU_BASE + (slave * OPCUA_MAX_REGS_PER_SLAVE);
        for (int reg = 0; reg < g_opcua.rtu_reg_count; reg++) {
            if (data_model_read_holding_registers(base_addr + reg, 1, regs) == EG_OK) {
                UA_UInt16 regValue = regs[0];
                UA_Variant_setScalar(&value, &regValue, &UA_TYPES[UA_TYPES_UINT16]);
                UA_Server_writeValue(g_opcua.server, g_opcua.rtu_nodes[slave][reg], value);
            }
        }
    }
}

/* OPC UA 服务器线程 */
static void *opcua_server_thread(void *arg)
{
    (void)arg;
    LOG_I("OPC UA server thread started on port %d", g_opcua.port);

    UA_StatusCode status = UA_Server_run_startup(g_opcua.server);
    if (status != UA_STATUSCODE_GOOD) {
        LOG_E("OPC UA server startup failed: 0x%08x", status);
        return NULL;
    }

    int update_counter = 0;
    while (g_opcua.running && g_running) {
        /* 运行一次 OPC UA 迭代 */
        UA_Server_run_iterate(g_opcua.server, true);

        /* 每 10 次迭代更新一次节点值（约每秒） */
        if (++update_counter >= 10) {
            update_counter = 0;
            update_node_values();
        }
    }

    UA_Server_run_shutdown(g_opcua.server);
    LOG_I("OPC UA server thread stopped");
    return NULL;
}

/* 初始化 OPC UA 服务端 */
int opcua_server_init(void)
{
    memset(&g_opcua, 0, sizeof(g_opcua));

    /* 从配置读取 [opcua] 配置 */
    g_opcua.enable = config_get_bool("opcua", "enable", false);
    g_opcua.port = config_get_int("opcua", "port", 4840);

    if (!g_opcua.enable) {
        LOG_I("OPC UA server disabled (enable=false in config)");
        return EG_OK;
    }

    /* 创建 UA_Server */
    g_opcua.server = UA_Server_new();
    if (!g_opcua.server) {
        LOG_E("Failed to create OPC UA server");
        return EG_ERR_NOMEM;
    }

    /* 配置服务器 */
    UA_ServerConfig *config = UA_Server_getConfig(g_opcua.server);
    UA_StatusCode retval = UA_ServerConfig_setMinimal(config, g_opcua.port, NULL);
    if (retval != UA_STATUSCODE_GOOD) {
        LOG_E("Failed to configure OPC UA server: 0x%08x", retval);
        UA_Server_delete(g_opcua.server);
        g_opcua.server = NULL;
        return EG_ERR_GENERAL;
    }

    /* 添加节点 */
    if (add_sensor_nodes(g_opcua.server) != EG_OK) {
        UA_Server_delete(g_opcua.server);
        g_opcua.server = NULL;
        return EG_ERR_GENERAL;
    }

    if (add_rtu_nodes(g_opcua.server) != EG_OK) {
        UA_Server_delete(g_opcua.server);
        g_opcua.server = NULL;
        return EG_ERR_GENERAL;
    }

    LOG_I("OPC UA server initialized (port %d)", g_opcua.port);
    return EG_OK;
}

/* 启动 OPC UA 服务端线程 */
int opcua_server_start(void)
{
    if (!g_opcua.enable) {
        return EG_OK;
    }

    if (!g_opcua.server) {
        LOG_E("OPC UA server not initialized");
        return EG_ERR_NOT_INIT;
    }

    g_opcua.running = 1;
    if (pthread_create(&g_opcua.thread, NULL, opcua_server_thread, NULL) != 0) {
        LOG_E("Failed to create OPC UA server thread");
        g_opcua.running = 0;
        return EG_ERR_GENERAL;
    }

    return EG_OK;
}

/* 停止 OPC UA 服务端 */
void opcua_server_stop(void)
{
    if (!g_opcua.enable || !g_opcua.server) {
        return;
    }

    g_opcua.running = 0;
    pthread_join(g_opcua.thread, NULL);

    UA_Server_delete(g_opcua.server);
    g_opcua.server = NULL;

    /* 释放动态分配的 RTU 节点 ID 字符串 */
    for (int slave = 0; slave < g_opcua.rtu_slave_count; slave++) {
        for (int reg = 0; reg < g_opcua.rtu_reg_count; reg++) {
            UA_NodeId_clear(&g_opcua.rtu_nodes[slave][reg]);
        }
    }

    LOG_I("OPC UA server stopped");
}

#else /* !HAS_OPEN62541 */

/* 空实现 - open62541 未安装 */
int opcua_server_init(void)
{
    LOG_I("OPC UA server disabled (open62541 not available)");
    return EG_OK;
}

int opcua_server_start(void)
{
    return EG_OK;
}

void opcua_server_stop(void)
{
}

#endif /* HAS_OPEN62541 */
