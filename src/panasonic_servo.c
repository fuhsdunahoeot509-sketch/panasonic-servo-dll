/**
 * 松下A6伺服驱动器 EtherCAT 控制 DLL 实现
 * 基于 SOEM (Simple Open EtherCAT Master)
 */

#define PANASONIC_SERVO_EXPORTS
#include "panasonic_servo.h"
#include "ethercat.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#ifdef _WIN32
#include <windows.h>
#define SLEEP_MS(x) Sleep(x)
#else
#include <unistd.h>
#define SLEEP_MS(x) usleep((x) * 1000)
#endif

// ==================== 版本 ====================
#define SERVO_VERSION "1.0.0"

// ==================== CiA402 常量 ====================
#define CONTROLWORD         0x6040
#define STATUSWORD          0x6041
#define MODES_OF_OPERATION  0x6060
#define MODES_OF_OPERATION_DISPLAY 0x6061
#define TARGET_POSITION     0x607A
#define POSITION_ACTUAL     0x6064
#define ERROR_CODE          0x603F
#define PROFILE_VELOCITY    0x6081
#define PROFILE_ACCELERATION 0x6083
#define PROFILE_DECELERATION 0x6084

// 控制字命令
#define CMD_SHUTDOWN        0x0006
#define CMD_SWITCH_ON       0x0007
#define CMD_ENABLE_OPERATION 0x000F
#define CMD_DISABLE_VOLTAGE 0x0000
#define CMD_FAULT_RESET     0x0080

// PP 模式位
#define PP_NEW_SETPOINT     0x0010
#define PP_CHANGE_IMMEDIATELY 0x0020
#define PP_ABS_REL          0x0040

// 状态字标志
#define STATUS_READY_TO_SWITCH_ON 0x0001
#define STATUS_SWITCHED_ON  0x0002
#define STATUS_OPERATION_ENABLED 0x0004
#define STATUS_FAULT        0x0008
#define STATUS_VOLTAGE_ENABLED 0x0010
#define STATUS_QUICK_STOP   0x0020
#define STATUS_SWITCH_ON_DISABLED 0x0040
#define STATUS_TARGET_REACHED 0x0400
#define STATUS_SETPOINT_ACK 0x1000

// 运行模式
#define MODE_PP 1

// 默认编码器分辨率
#define DEFAULT_ENCODER_RESOLUTION 8388608

// ==================== PDO 结构 ====================
#pragma pack(push, 1)
typedef struct {
    uint16_t controlword;
    int32_t target_position;
    int8_t modes_of_operation;
    uint8_t padding;
} RxPdo;

typedef struct {
    uint16_t statusword;
    int32_t position_actual_value;
    int8_t modes_of_operation_display;
    uint16_t error_code;
    uint8_t padding;
} TxPdo;
#pragma pack(pop)

// ==================== 全局状态 ====================
static struct {
    // SOEM
    char io_map[4096];
    ec_slavet ec_slave[EC_MAXSLAVE];
    int ec_slavecount;
    ec_groupt ec_group[EC_MAXGROUP];
    uint8 esibuf[EC_MAXEEPBUF];
    uint32 esimap[EC_MAXEEPBITMAP];
    ec_eringt ec_elist;
    ec_idxstackT ec_idxstack;
    ec_SMcommtypet ec_SMcommtype;
    ec_PDOassignt ec_PDOassign;
    ec_PDOdesct ec_PDOdesc;
    ec_eabortt ec_eabort;
    boolean EcatError;
    int64 ec_DCtime;
    ecx_portt ecx_port;
    ecx_redportt ecx_redport;
    ecx_contextt ecx_context;
    
    // 配置
    ServoConfig config;
    
    // 状态
    bool connected;
    bool pdo_running;
    
    // PDO 数据
    volatile uint16_t current_statusword;
    volatile int32_t current_position;
    volatile uint16_t current_error;
    volatile int8_t current_mode_disp;
    
    volatile uint16_t target_controlword;
    volatile int32_t target_position_cmd;
    volatile int8_t target_mode;
    
    // 零点偏移
    int32_t zero_offset_counts;
    
    // PDO 线程
    #ifdef _WIN32
    HANDLE pdo_thread;
    HANDLE pdo_stop_event;
    CRITICAL_SECTION pdo_lock;
    #else
    pthread_t pdo_thread;
    volatile bool pdo_stop;
    pthread_mutex_t pdo_lock;
    #endif
    
} g_servo = {0};

// ==================== 辅助函数 ====================

static int32_t mm_to_counts(double mm) {
    return (int32_t)(mm / g_servo.config.lead_screw_pitch * g_servo.config.encoder_resolution);
}

static double counts_to_mm(int32_t counts) {
    return (double)counts / g_servo.config.encoder_resolution * g_servo.config.lead_screw_pitch;
}

static int32_t speed_mm_to_counts(double mm_per_sec) {
    return (int32_t)(mm_per_sec / g_servo.config.lead_screw_pitch * g_servo.config.encoder_resolution);
}

// ==================== PDO 线程 ====================

#ifdef _WIN32
static DWORD WINAPI pdo_thread_func(LPVOID param) {
#else
static void* pdo_thread_func(void* param) {
#endif
    RxPdo tx_buf = {0};
    int wkc;
    
    printf("[PDO] Thread started\n");
    
    while (1) {
        #ifdef _WIN32
        if (WaitForSingleObject(g_servo.pdo_stop_event, 0) == WAIT_OBJECT_0) {
            break;
        }
        EnterCriticalSection(&g_servo.pdo_lock);
        #else
        if (g_servo.pdo_stop) break;
        pthread_mutex_lock(&g_servo.pdo_lock);
        #endif
        
        // 准备输出数据
        tx_buf.controlword = g_servo.target_controlword;
        tx_buf.target_position = g_servo.target_position_cmd;
        tx_buf.modes_of_operation = g_servo.target_mode;
        
        // 写入从站输出
        memcpy(g_servo.ec_slave[1].outputs, &tx_buf, sizeof(RxPdo));
        
        #ifdef _WIN32
        LeaveCriticalSection(&g_servo.pdo_lock);
        #else
        pthread_mutex_unlock(&g_servo.pdo_lock);
        #endif
        
        // 发送/接收 PDO
        ecx_send_processdata(&g_servo.ecx_context);
        wkc = ecx_receive_processdata(&g_servo.ecx_context, EC_TIMEOUTRET);
        
        if (wkc > 0 && g_servo.ec_slave[1].inputs != NULL) {
            TxPdo* rx_buf = (TxPdo*)g_servo.ec_slave[1].inputs;
            g_servo.current_statusword = rx_buf->statusword;
            g_servo.current_position = rx_buf->position_actual_value;
            g_servo.current_mode_disp = rx_buf->modes_of_operation_display;
            g_servo.current_error = rx_buf->error_code;
        }
        
        SLEEP_MS(5);
    }
    
    printf("[PDO] Thread stopped\n");
    
    #ifdef _WIN32
    return 0;
    #else
    return NULL;
    #endif
}

static void start_pdo_thread(void) {
    #ifdef _WIN32
    InitializeCriticalSection(&g_servo.pdo_lock);
    g_servo.pdo_stop_event = CreateEvent(NULL, TRUE, FALSE, NULL);
    g_servo.pdo_thread = CreateThread(NULL, 0, pdo_thread_func, NULL, 0, NULL);
    #else
    pthread_mutex_init(&g_servo.pdo_lock, NULL);
    g_servo.pdo_stop = false;
    pthread_create(&g_servo.pdo_thread, NULL, pdo_thread_func, NULL);
    #endif
    g_servo.pdo_running = true;
}

static void stop_pdo_thread(void) {
    if (!g_servo.pdo_running) return;
    
    #ifdef _WIN32
    SetEvent(g_servo.pdo_stop_event);
    WaitForSingleObject(g_servo.pdo_thread, 2000);
    CloseHandle(g_servo.pdo_thread);
    CloseHandle(g_servo.pdo_stop_event);
    DeleteCriticalSection(&g_servo.pdo_lock);
    #else
    g_servo.pdo_stop = true;
    pthread_join(g_servo.pdo_thread, NULL);
    pthread_mutex_destroy(&g_servo.pdo_lock);
    #endif
    
    g_servo.pdo_running = false;
}

// ==================== PDO 映射配置 ====================

static int configure_pdo_mapping(uint16 slave) {
    int retval = 0;
    uint8 u8val;
    uint16 u16val;
    uint32 u32val;
    
    printf("[PDO] Configuring slave %d...\n", slave);
    
    // 1. Clear SM2/SM3
    u8val = 0;
    retval += ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1C12, 0, FALSE, sizeof(u8val), &u8val, EC_TIMEOUTRXM);
    retval += ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1C13, 0, FALSE, sizeof(u8val), &u8val, EC_TIMEOUTRXM);
    
    // 2. Configure RxPDO (0x1600)
    u8val = 0;
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1600, 0, FALSE, sizeof(u8val), &u8val, EC_TIMEOUTRXM);
    
    u32val = 0x60400010; // Controlword
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1600, 1, FALSE, sizeof(u32val), &u32val, EC_TIMEOUTRXM);
    u32val = 0x607A0020; // Target Position
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1600, 2, FALSE, sizeof(u32val), &u32val, EC_TIMEOUTRXM);
    u32val = 0x60600008; // Modes of Operation
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1600, 3, FALSE, sizeof(u32val), &u32val, EC_TIMEOUTRXM);
    u32val = 0x00000008; // Padding
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1600, 4, FALSE, sizeof(u32val), &u32val, EC_TIMEOUTRXM);
    
    u8val = 4;
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1600, 0, FALSE, sizeof(u8val), &u8val, EC_TIMEOUTRXM);
    
    // 3. Configure TxPDO (0x1A00)
    u8val = 0;
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1A00, 0, FALSE, sizeof(u8val), &u8val, EC_TIMEOUTRXM);
    
    u32val = 0x60410010; // Statusword
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1A00, 1, FALSE, sizeof(u32val), &u32val, EC_TIMEOUTRXM);
    u32val = 0x60640020; // Position Actual Value
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1A00, 2, FALSE, sizeof(u32val), &u32val, EC_TIMEOUTRXM);
    u32val = 0x60610008; // Modes of Operation Display
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1A00, 3, FALSE, sizeof(u32val), &u32val, EC_TIMEOUTRXM);
    u32val = 0x603F0010; // Error Code
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1A00, 4, FALSE, sizeof(u32val), &u32val, EC_TIMEOUTRXM);
    u32val = 0x00000008; // Padding
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1A00, 5, FALSE, sizeof(u32val), &u32val, EC_TIMEOUTRXM);
    
    u8val = 5;
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1A00, 0, FALSE, sizeof(u8val), &u8val, EC_TIMEOUTRXM);
    
    // 4. Assign SM
    u16val = 0x1600;
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1C12, 1, FALSE, sizeof(u16val), &u16val, EC_TIMEOUTRXM);
    u8val = 1;
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1C12, 0, FALSE, sizeof(u8val), &u8val, EC_TIMEOUTRXM);
    
    u16val = 0x1A00;
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1C13, 1, FALSE, sizeof(u16val), &u16val, EC_TIMEOUTRXM);
    u8val = 1;
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x1C13, 0, FALSE, sizeof(u8val), &u8val, EC_TIMEOUTRXM);
    
    printf("[PDO] Configuration done\n");
    return 0;
}

static int configure_preop_params(uint16 slave) {
    int8_t i8val;
    uint16_t u16val;
    int32_t i32val;
    uint32_t u32val;
    
    printf("[PreOP] Configuring parameters...\n");
    
    // 启用绝对值编码器模式
    i8val = 1;
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x300F, 0, FALSE, sizeof(i8val), &i8val, EC_TIMEOUTRXM);
    
    // 禁用硬件限位
    u32val = 1;
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x3504, 0, FALSE, sizeof(u32val), &u32val, EC_TIMEOUTRXM);
    
    // 清理 SI 输入映射
    u32val = 0;
    for (int i = 0; i < 10; i++) {
        ecx_SDOwrite(&g_servo.ecx_context, slave, 0x3400 + i, 0, FALSE, sizeof(u32val), &u32val, EC_TIMEOUTRXM);
    }
    
    // 禁用软件限位
    i32val = -2000000000;
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x607D, 1, FALSE, sizeof(i32val), &i32val, EC_TIMEOUTRXM);
    i32val = 2000000000;
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x607D, 2, FALSE, sizeof(i32val), &i32val, EC_TIMEOUTRXM);
    
    // 设置 Profile Mode
    i8val = MODE_PP;
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x6060, 0, FALSE, sizeof(i8val), &i8val, EC_TIMEOUTRXM);
    
    // Torque Limit
    u16val = 3000;
    ecx_SDOwrite(&g_servo.ecx_context, slave, 0x6072, 0, FALSE, sizeof(u16val), &u16val, EC_TIMEOUTRXM);
    
    // Profile Velocities
    u32val = 10000000;
    ecx_SDOwrite(&g_servo.ecx_context, slave, PROFILE_VELOCITY, 0, FALSE, sizeof(u32val), &u32val, EC_TIMEOUTRXM);
    u32val = 100000000;
    ecx_SDOwrite(&g_servo.ecx_context, slave, PROFILE_ACCELERATION, 0, FALSE, sizeof(u32val), &u32val, EC_TIMEOUTRXM);
    ecx_SDOwrite(&g_servo.ecx_context, slave, PROFILE_DECELERATION, 0, FALSE, sizeof(u32val), &u32val, EC_TIMEOUTRXM);
    
    printf("[PreOP] Parameters configured\n");
    return 0;
}

// PO2SO 回调
static int po2so_config(uint16 slave) {
    configure_pdo_mapping(slave);
    configure_preop_params(slave);
    return 0;
}

// ==================== API 实现 ====================

SERVO_API int servo_get_adapters(AdapterInfo* adapters, int max_count) {
    ec_adaptert* adapter = ec_find_adapters();
    int count = 0;
    
    while (adapter != NULL && count < max_count) {
        strncpy(adapters[count].name, adapter->name, sizeof(adapters[count].name) - 1);
        strncpy(adapters[count].desc, adapter->desc, sizeof(adapters[count].desc) - 1);
        adapter = adapter->next;
        count++;
    }
    
    ec_free_adapters(adapter);
    return count;
}

SERVO_API int servo_init(const ServoConfig* config) {
    memset(&g_servo, 0, sizeof(g_servo));
    
    if (config) {
        g_servo.config = *config;
    } else {
        g_servo.config.encoder_resolution = DEFAULT_ENCODER_RESOLUTION;
        g_servo.config.lead_screw_pitch = 4.0;
        g_servo.config.max_position = 100.0;
        g_servo.config.default_velocity = 1000000;
        g_servo.config.default_acceleration = 5000000;
    }
    
    // 初始化 SOEM context
    g_servo.ecx_context.port = &g_servo.ecx_port;
    g_servo.ecx_context.slavelist = g_servo.ec_slave;
    g_servo.ecx_context.slavecount = &g_servo.ec_slavecount;
    g_servo.ecx_context.maxslave = EC_MAXSLAVE;
    g_servo.ecx_context.grouplist = g_servo.ec_group;
    g_servo.ecx_context.maxgroup = EC_MAXGROUP;
    g_servo.ecx_context.esibuf = g_servo.esibuf;
    g_servo.ecx_context.esimap = g_servo.esimap;
    g_servo.ecx_context.esislave = 0;
    g_servo.ecx_context.elist = &g_servo.ec_elist;
    g_servo.ecx_context.idxstack = &g_servo.ec_idxstack;
    g_servo.ecx_context.ecaterror = &g_servo.EcatError;
    g_servo.ecx_context.DCtime = &g_servo.ec_DCtime;
    g_servo.ecx_context.SMcommtype = &g_servo.ec_SMcommtype;
    g_servo.ecx_context.PDOassign = &g_servo.ec_PDOassign;
    g_servo.ecx_context.PDOdesc = &g_servo.ec_PDOdesc;
    g_servo.ecx_context.eepSM = &g_servo.ec_eabort;
    g_servo.ecx_context.manualstatechange = 0;
    
    return SERVO_OK;
}

SERVO_API int servo_connect(const char* adapter_name) {
    int wkc;
    
    printf("[Connect] Opening adapter: %s\n", adapter_name);
    
    if (!ecx_init(&g_servo.ecx_context, adapter_name)) {
        printf("[Connect] Failed to open adapter\n");
        return SERVO_ERR_ADAPTER_OPEN;
    }
    
    // 扫描从站
    if (ecx_config_init(&g_servo.ecx_context, FALSE) <= 0) {
        printf("[Connect] No slaves found\n");
        ecx_close(&g_servo.ecx_context);
        return SERVO_ERR_NO_SLAVE;
    }
    
    printf("[Connect] Found %d slave(s)\n", g_servo.ec_slavecount);
    printf("[Connect] Slave 1: %s\n", g_servo.ec_slave[1].name);
    
    // 注册 PO2SO 回调
    g_servo.ec_slave[1].PO2SOconfig = po2so_config;
    
    // 配置 IO 映射
    ecx_config_map_group(&g_servo.ecx_context, g_servo.io_map, 0);
    
    // 启动 PDO 线程
    g_servo.target_controlword = 0;
    g_servo.target_mode = MODE_PP;
    g_servo.target_position_cmd = 0;
    start_pdo_thread();
    
    // 请求 SAFEOP
    printf("[Connect] Requesting SAFEOP...\n");
    ecx_statecheck(&g_servo.ecx_context, 0, EC_STATE_SAFE_OP, EC_TIMEOUTSTATE);
    
    if (g_servo.ec_slave[0].state != EC_STATE_SAFE_OP) {
        printf("[Connect] Failed to reach SAFEOP\n");
        stop_pdo_thread();
        ecx_close(&g_servo.ecx_context);
        return SERVO_ERR_STATE_CHANGE;
    }
    
    printf("[Connect] SAFEOP reached\n");
    
    // 同步初始位置
    SLEEP_MS(200);
    g_servo.target_position_cmd = g_servo.current_position;
    
    // 请求 OP
    printf("[Connect] Requesting OP...\n");
    g_servo.ec_slave[0].state = EC_STATE_OPERATIONAL;
    ecx_writestate(&g_servo.ecx_context, 0);
    
    for (int i = 0; i < 100; i++) {
        ecx_statecheck(&g_servo.ecx_context, 0, EC_STATE_OPERATIONAL, 50000);
        if (g_servo.ec_slave[0].state == EC_STATE_OPERATIONAL) {
            break;
        }
        SLEEP_MS(50);
    }
    
    if (g_servo.ec_slave[0].state != EC_STATE_OPERATIONAL) {
        printf("[Connect] Warning: Could not reach OP state\n");
    } else {
        printf("[Connect] OP state reached!\n");
    }
    
    g_servo.connected = true;
    
    // 自动使能
    return servo_enable();
}

SERVO_API void servo_disconnect(void) {
    if (!g_servo.connected) return;
    
    g_servo.target_controlword = CMD_SHUTDOWN;
    SLEEP_MS(100);
    
    stop_pdo_thread();
    
    g_servo.ec_slave[0].state = EC_STATE_INIT;
    ecx_writestate(&g_servo.ecx_context, 0);
    ecx_close(&g_servo.ecx_context);
    
    g_servo.connected = false;
    printf("[Disconnect] Done\n");
}

SERVO_API int servo_enable(void) {
    if (!g_servo.connected) return SERVO_ERR_NOT_CONNECTED;
    
    printf("[Enable] Starting enable sequence...\n");
    
    // Fault Reset if needed
    if (g_servo.current_statusword & STATUS_FAULT) {
        printf("[Enable] Clearing fault...\n");
        g_servo.target_controlword = CMD_FAULT_RESET;
        SLEEP_MS(200);
        g_servo.target_controlword = 0;
        SLEEP_MS(200);
    }
    
    // Shutdown
    g_servo.target_controlword = CMD_SHUTDOWN;
    SLEEP_MS(100);
    
    // Switch On
    g_servo.target_controlword = CMD_SWITCH_ON;
    SLEEP_MS(100);
    
    // Enable Operation
    g_servo.target_controlword = CMD_ENABLE_OPERATION;
    SLEEP_MS(100);
    
    // Check
    if ((g_servo.current_statusword & 0x006F) == 0x0027) {
        printf("[Enable] Servo enabled! (Status: 0x%04X)\n", g_servo.current_statusword);
        return SERVO_OK;
    } else {
        printf("[Enable] Enable not confirmed (Status: 0x%04X)\n", g_servo.current_statusword);
        return SERVO_ERR_ENABLE_FAILED;
    }
}

SERVO_API void servo_disable(void) {
    g_servo.target_controlword = CMD_SHUTDOWN;
}

SERVO_API ServoState servo_get_state(void) {
    if (!g_servo.connected) return SERVO_STATE_DISCONNECTED;
    
    uint16_t s = g_servo.current_statusword;
    
    if (s & STATUS_FAULT) return SERVO_STATE_FAULT;
    if (!(s & STATUS_READY_TO_SWITCH_ON)) return SERVO_STATE_NOT_READY;
    if (!(s & STATUS_SWITCHED_ON)) return SERVO_STATE_READY;
    if (!(s & STATUS_OPERATION_ENABLED)) return SERVO_STATE_SWITCHED_ON;
    if (s & STATUS_TARGET_REACHED) return SERVO_STATE_TARGET_REACHED;
    return SERVO_STATE_MOVING;
}

SERVO_API double servo_get_position_mm(void) {
    return counts_to_mm(g_servo.current_position - g_servo.zero_offset_counts);
}

SERVO_API int32_t servo_get_position_counts(void) {
    return g_servo.current_position;
}

SERVO_API uint16_t servo_get_statusword(void) {
    return g_servo.current_statusword;
}

SERVO_API uint16_t servo_get_error_code(void) {
    return g_servo.current_error;
}

SERVO_API int servo_move_to_counts(int32_t position_counts, uint32_t velocity) {
    if (!g_servo.connected) return SERVO_ERR_NOT_CONNECTED;
    
    printf("[Move] Target: %d, Velocity: %u\n", position_counts, velocity);
    
    // 设置速度 (通过 SDO)
    if (velocity > 0) {
        ecx_SDOwrite(&g_servo.ecx_context, 1, PROFILE_VELOCITY, 0, FALSE, sizeof(velocity), &velocity, EC_TIMEOUTRXM);
    }
    
    // 更新目标位置
    g_servo.target_position_cmd = position_counts;
    
    // 触发 New Setpoint
    uint16_t base_cmd = CMD_ENABLE_OPERATION | PP_CHANGE_IMMEDIATELY;
    g_servo.target_controlword = base_cmd;
    SLEEP_MS(10);
    
    g_servo.target_controlword = base_cmd | PP_NEW_SETPOINT;
    
    // 等待确认
    for (int i = 0; i < 100; i++) {
        if (g_servo.current_statusword & STATUS_SETPOINT_ACK) {
            printf("[Move] Setpoint acknowledged\n");
            g_servo.target_controlword = base_cmd;
            return SERVO_OK;
        }
        SLEEP_MS(10);
    }
    
    printf("[Move] Warning: Setpoint not acknowledged\n");
    return SERVO_OK;
}

SERVO_API int servo_move_to_mm(double position_mm, double speed_mm_per_sec) {
    uint32_t velocity = 0;
    if (speed_mm_per_sec > 0) {
        velocity = (uint32_t)speed_mm_to_counts(speed_mm_per_sec);
    }
    
    int32_t target_counts = mm_to_counts(position_mm) + g_servo.zero_offset_counts;
    return servo_move_to_counts(target_counts, velocity);
}

SERVO_API int servo_move_relative_mm(double delta_mm, double speed_mm_per_sec) {
    double current_mm = servo_get_position_mm();
    return servo_move_to_mm(current_mm + delta_mm, speed_mm_per_sec);
}

SERVO_API int servo_home(double speed_mm_per_sec) {
    return servo_move_to_mm(0, speed_mm_per_sec);
}

SERVO_API int servo_set_zero_position(void) {
    g_servo.zero_offset_counts = g_servo.current_position;
    printf("[Zero] Set zero offset: %d\n", g_servo.zero_offset_counts);
    return SERVO_OK;
}

SERVO_API int servo_wait_target(uint32_t timeout_ms) {
    uint32_t elapsed = 0;
    while (elapsed < timeout_ms) {
        if (g_servo.current_statusword & STATUS_TARGET_REACHED) {
            return SERVO_OK;
        }
        SLEEP_MS(50);
        elapsed += 50;
    }
    return SERVO_ERR_TIMEOUT;
}

SERVO_API bool servo_is_moving(void) {
    return !(g_servo.current_statusword & STATUS_TARGET_REACHED);
}

SERVO_API int servo_clear_fault(void) {
    if (!g_servo.connected) return SERVO_ERR_NOT_CONNECTED;
    
    g_servo.target_controlword = CMD_FAULT_RESET;
    SLEEP_MS(200);
    g_servo.target_controlword = 0;
    SLEEP_MS(200);
    
    return servo_enable();
}

SERVO_API const char* servo_get_version(void) {
    return SERVO_VERSION;
}
