/**
 * 松下A6伺服驱动器 EtherCAT 控制 DLL
 * 基于 SOEM (Simple Open EtherCAT Master)
 * 
 * 驱动器: MADLN05BE (EtherCAT)
 * 电机: MSMF012L1V2M (23bit编码器)
 */

#ifndef PANASONIC_SERVO_H
#define PANASONIC_SERVO_H

#ifdef __cplusplus
extern "C" {
#endif

#ifdef PANASONIC_SERVO_EXPORTS
    #define SERVO_API __declspec(dllexport)
#else
    #define SERVO_API __declspec(dllimport)
#endif

#include <stdint.h>
#include <stdbool.h>

// ==================== 错误码 ====================
typedef enum {
    SERVO_OK = 0,
    SERVO_ERR_NOT_CONNECTED = -1,
    SERVO_ERR_NO_SLAVE = -2,
    SERVO_ERR_STATE_CHANGE = -3,
    SERVO_ERR_ENABLE_FAILED = -4,
    SERVO_ERR_TIMEOUT = -5,
    SERVO_ERR_INVALID_PARAM = -6,
    SERVO_ERR_FAULT = -7,
    SERVO_ERR_ADAPTER_OPEN = -8,
} ServoError;

// ==================== 状态定义 ====================
typedef enum {
    SERVO_STATE_DISCONNECTED = 0,
    SERVO_STATE_NOT_READY,
    SERVO_STATE_READY,
    SERVO_STATE_SWITCHED_ON,
    SERVO_STATE_ENABLED,
    SERVO_STATE_MOVING,
    SERVO_STATE_TARGET_REACHED,
    SERVO_STATE_FAULT,
} ServoState;

// ==================== 配置结构 ====================
typedef struct {
    int32_t encoder_resolution;     // 编码器分辨率 (默认 8388608 = 23bit)
    double lead_screw_pitch;        // 丝杆导程 mm/转 (默认 4.0)
    double max_position;            // 最大行程 mm (默认 100.0)
    uint32_t default_velocity;      // 默认速度 counts/s
    uint32_t default_acceleration;  // 默认加速度 counts/s²
} ServoConfig;

// ==================== 网卡信息 ====================
typedef struct {
    char name[256];
    char desc[256];
} AdapterInfo;

// ==================== API 函数 ====================

/**
 * 获取可用网卡列表
 * @param adapters 输出数组
 * @param max_count 数组最大容量
 * @return 实际找到的网卡数量
 */
SERVO_API int servo_get_adapters(AdapterInfo* adapters, int max_count);

/**
 * 初始化伺服控制器
 * @param config 配置参数，NULL 使用默认值
 * @return SERVO_OK 成功
 */
SERVO_API int servo_init(const ServoConfig* config);

/**
 * 连接到伺服驱动器
 * @param adapter_name 网卡名称 (从 servo_get_adapters 获取)
 * @return SERVO_OK 成功
 */
SERVO_API int servo_connect(const char* adapter_name);

/**
 * 断开连接
 */
SERVO_API void servo_disconnect(void);

/**
 * 使能伺服
 * @return SERVO_OK 成功
 */
SERVO_API int servo_enable(void);

/**
 * 禁用伺服
 */
SERVO_API void servo_disable(void);

/**
 * 获取当前状态
 * @return ServoState
 */
SERVO_API ServoState servo_get_state(void);

/**
 * 获取当前位置 (mm)
 * @return 位置值
 */
SERVO_API double servo_get_position_mm(void);

/**
 * 获取当前位置 (编码器计数)
 * @return 编码器计数值
 */
SERVO_API int32_t servo_get_position_counts(void);

/**
 * 获取状态字
 * @return 16位状态字
 */
SERVO_API uint16_t servo_get_statusword(void);

/**
 * 获取错误码
 * @return 驱动器错误码
 */
SERVO_API uint16_t servo_get_error_code(void);

/**
 * 移动到绝对位置 (mm)
 * @param position_mm 目标位置
 * @param speed_mm_per_sec 速度 mm/s，0 使用默认值
 * @return SERVO_OK 成功
 */
SERVO_API int servo_move_to_mm(double position_mm, double speed_mm_per_sec);

/**
 * 移动到绝对位置 (编码器计数)
 * @param position_counts 目标位置
 * @param velocity 速度 counts/s，0 使用默认值
 * @return SERVO_OK 成功
 */
SERVO_API int servo_move_to_counts(int32_t position_counts, uint32_t velocity);

/**
 * 相对移动 (mm)
 * @param delta_mm 移动距离
 * @param speed_mm_per_sec 速度 mm/s，0 使用默认值
 * @return SERVO_OK 成功
 */
SERVO_API int servo_move_relative_mm(double delta_mm, double speed_mm_per_sec);

/**
 * 回零点
 * @param speed_mm_per_sec 速度 mm/s，0 使用默认值
 * @return SERVO_OK 成功
 */
SERVO_API int servo_home(double speed_mm_per_sec);

/**
 * 设置当前位置为零点
 * @return SERVO_OK 成功
 */
SERVO_API int servo_set_zero_position(void);

/**
 * 等待运动完成
 * @param timeout_ms 超时时间 (毫秒)
 * @return SERVO_OK 成功, SERVO_ERR_TIMEOUT 超时
 */
SERVO_API int servo_wait_target(uint32_t timeout_ms);

/**
 * 检查是否正在运动
 * @return true 正在运动
 */
SERVO_API bool servo_is_moving(void);

/**
 * 清除故障
 * @return SERVO_OK 成功
 */
SERVO_API int servo_clear_fault(void);

/**
 * 获取版本信息
 * @return 版本字符串
 */
SERVO_API const char* servo_get_version(void);

#ifdef __cplusplus
}
#endif

#endif // PANASONIC_SERVO_H
