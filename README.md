# 松下A6伺服驱动器 EtherCAT 控制 DLL

基于 SOEM (Simple Open EtherCAT Master) 的 C 语言 DLL，用于控制松下 A6 系列伺服驱动器。

## 硬件支持

- **驱动器**: MADLN05BE (EtherCAT)
- **电机**: MSMF012L1V2M (23bit 编码器)
- **控制模式**: CiA402 Profile Position (PP)

## 功能特性

- EtherCAT 实时通讯 (5ms PDO 周期)
- 显式 PDO 映射配置
- CiA402 状态机管理
- 绝对/相对位置控制
- 软件零点设定
- 多线程安全

## 文件说明

```
c_dll/
├── include/
│   └── panasonic_servo.h    # API 头文件
├── src/
│   └── panasonic_servo.c    # API 实现
├── test/
│   └── test_servo.c         # 测试程序
├── .github/
│   └── workflows/
│       └── build.yml        # GitHub Actions 自动编译
├── CMakeLists.txt           # CMake 构建配置
└── README.md                # 本文件
```

## 使用前准备

### 必须安装 Npcap

DLL 依赖 Npcap 进行网卡抓包，请下载安装：

**下载地址**: https://npcap.com/

安装时勾选 "Install Npcap in WinPcap API-compatible Mode"

## 获取编译好的 DLL

### 方法 1: GitHub Actions 自动编译

1. Fork 或创建此仓库到你的 GitHub
2. 推送代码后，GitHub Actions 会自动编译
3. 在 Actions 页面下载编译产物 (Artifacts)

### 方法 2: 本地编译

需要安装：
- CMake 3.10+
- MinGW-w64 或 Visual Studio 2019+
- Git

```bash
# 克隆 SOEM
git clone https://github.com/OpenEtherCATsociety/SOEM.git soem

# 下载 Npcap SDK
# https://npcap.com/dist/npcap-sdk-1.13.zip
# 解压到 npcap-sdk 目录

# 编译
mkdir build && cd build
cmake -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release ..
mingw32-make
```

## API 使用示例

### C/C++

```c
#include "panasonic_servo.h"

int main() {
    // 初始化
    servo_init(NULL);
    
    // 获取网卡
    AdapterInfo adapters[16];
    int count = servo_get_adapters(adapters, 16);
    
    // 连接 (会自动使能)
    servo_connect(adapters[0].name);
    
    // 移动到 10mm，速度 20mm/s
    servo_move_to_mm(10.0, 20.0);
    servo_wait_target(10000);
    
    // 获取位置
    double pos = servo_get_position_mm();
    
    // 断开
    servo_disconnect();
    return 0;
}
```

### C# (P/Invoke)

```csharp
using System;
using System.Runtime.InteropServices;

public class PanasonicServo
{
    [DllImport("panasonic_servo.dll")]
    public static extern int servo_init(IntPtr config);
    
    [DllImport("panasonic_servo.dll")]
    public static extern int servo_connect(string adapter_name);
    
    [DllImport("panasonic_servo.dll")]
    public static extern void servo_disconnect();
    
    [DllImport("panasonic_servo.dll")]
    public static extern int servo_move_to_mm(double position_mm, double speed_mm_per_sec);
    
    [DllImport("panasonic_servo.dll")]
    public static extern double servo_get_position_mm();
    
    [DllImport("panasonic_servo.dll")]
    public static extern int servo_wait_target(uint timeout_ms);
}
```

### Python (ctypes)

```python
import ctypes

dll = ctypes.CDLL("panasonic_servo.dll")

# 定义函数签名
dll.servo_init.argtypes = [ctypes.c_void_p]
dll.servo_init.restype = ctypes.c_int

dll.servo_connect.argtypes = [ctypes.c_char_p]
dll.servo_connect.restype = ctypes.c_int

dll.servo_move_to_mm.argtypes = [ctypes.c_double, ctypes.c_double]
dll.servo_move_to_mm.restype = ctypes.c_int

dll.servo_get_position_mm.restype = ctypes.c_double

# 使用
dll.servo_init(None)
dll.servo_connect(b"\\Device\\NPF_{...}")
dll.servo_move_to_mm(10.0, 20.0)
print(f"Position: {dll.servo_get_position_mm()} mm")
dll.servo_disconnect()
```

## API 参考

### 初始化与连接

| 函数 | 说明 |
|------|------|
| `servo_init(config)` | 初始化，config 为 NULL 使用默认配置 |
| `servo_get_adapters(adapters, max)` | 获取网卡列表 |
| `servo_connect(name)` | 连接并自动使能 |
| `servo_disconnect()` | 断开连接 |

### 状态查询

| 函数 | 说明 |
|------|------|
| `servo_get_state()` | 获取状态枚举 |
| `servo_get_position_mm()` | 获取位置 (mm) |
| `servo_get_position_counts()` | 获取编码器计数 |
| `servo_get_statusword()` | 获取 CiA402 状态字 |
| `servo_get_error_code()` | 获取驱动器错误码 |
| `servo_is_moving()` | 是否正在运动 |

### 运动控制

| 函数 | 说明 |
|------|------|
| `servo_move_to_mm(pos, speed)` | 绝对定位 (mm) |
| `servo_move_to_counts(pos, vel)` | 绝对定位 (编码器) |
| `servo_move_relative_mm(delta, speed)` | 相对移动 |
| `servo_home(speed)` | 回零点 |
| `servo_wait_target(timeout_ms)` | 等待到位 |

### 其他

| 函数 | 说明 |
|------|------|
| `servo_enable()` | 使能伺服 |
| `servo_disable()` | 禁用伺服 |
| `servo_set_zero_position()` | 设定当前为零点 |
| `servo_clear_fault()` | 清除故障 |
| `servo_get_version()` | 获取版本 |

## 错误码

| 值 | 名称 | 说明 |
|----|------|------|
| 0 | SERVO_OK | 成功 |
| -1 | SERVO_ERR_NOT_CONNECTED | 未连接 |
| -2 | SERVO_ERR_NO_SLAVE | 未找到从站 |
| -3 | SERVO_ERR_STATE_CHANGE | 状态切换失败 |
| -4 | SERVO_ERR_ENABLE_FAILED | 使能失败 |
| -5 | SERVO_ERR_TIMEOUT | 超时 |
| -6 | SERVO_ERR_INVALID_PARAM | 参数无效 |
| -7 | SERVO_ERR_FAULT | 驱动器故障 |
| -8 | SERVO_ERR_ADAPTER_OPEN | 网卡打开失败 |

## 注意事项

1. **必须以管理员权限运行**，否则无法访问网卡
2. **确保 Npcap 已正确安装**
3. 网卡名称格式为 `\Device\NPF_{GUID}`
4. 首次连接后建议等待 200ms 再发送运动指令

## License

MIT License
