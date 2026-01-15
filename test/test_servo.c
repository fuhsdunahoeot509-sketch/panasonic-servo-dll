/**
 * 松下伺服 DLL 测试程序
 */

#include <stdio.h>
#include <stdlib.h>
#include "panasonic_servo.h"

#ifdef _WIN32
#include <windows.h>
#include <conio.h>
#define SLEEP_MS(x) Sleep(x)
#else
#include <unistd.h>
#define SLEEP_MS(x) usleep((x) * 1000)
#endif

int main(int argc, char* argv[]) {
    int ret;
    AdapterInfo adapters[16];
    int adapter_count;
    
    printf("=== 松下伺服 DLL 测试 ===\n");
    printf("版本: %s\n\n", servo_get_version());
    
    // 初始化
    ret = servo_init(NULL);
    if (ret != SERVO_OK) {
        printf("初始化失败: %d\n", ret);
        return 1;
    }
    
    // 获取网卡列表
    adapter_count = servo_get_adapters(adapters, 16);
    printf("找到 %d 个网卡:\n", adapter_count);
    for (int i = 0; i < adapter_count; i++) {
        printf("  [%d] %s - %s\n", i, adapters[i].name, adapters[i].desc);
    }
    
    if (adapter_count == 0) {
        printf("未找到网卡!\n");
        return 1;
    }
    
    // 选择网卡
    int choice = 0;
    if (argc > 1) {
        choice = atoi(argv[1]);
    } else {
        printf("\n请选择网卡 [0-%d]: ", adapter_count - 1);
        scanf("%d", &choice);
    }
    
    if (choice < 0 || choice >= adapter_count) {
        printf("无效选择\n");
        return 1;
    }
    
    // 连接
    printf("\n正在连接到 %s...\n", adapters[choice].desc);
    ret = servo_connect(adapters[choice].name);
    if (ret != SERVO_OK) {
        printf("连接失败: %d\n", ret);
        return 1;
    }
    
    printf("连接成功!\n\n");
    
    // 显示状态
    printf("当前位置: %.2f mm\n", servo_get_position_mm());
    printf("状态字: 0x%04X\n", servo_get_statusword());
    printf("状态: %d\n\n", servo_get_state());
    
    // 简单测试
    printf("按任意键开始测试移动...\n");
    #ifdef _WIN32
    _getch();
    #else
    getchar();
    #endif
    
    // 移动测试
    printf("移动到 10mm...\n");
    servo_move_to_mm(10.0, 20.0);
    servo_wait_target(10000);
    printf("到达位置: %.2f mm\n\n", servo_get_position_mm());
    
    SLEEP_MS(1000);
    
    printf("移动到 0mm...\n");
    servo_move_to_mm(0.0, 20.0);
    servo_wait_target(10000);
    printf("到达位置: %.2f mm\n\n", servo_get_position_mm());
    
    // 断开
    printf("测试完成，断开连接...\n");
    servo_disconnect();
    
    return 0;
}
