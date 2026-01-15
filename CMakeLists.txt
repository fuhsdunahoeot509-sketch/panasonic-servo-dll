cmake_minimum_required(VERSION 3.10)
project(panasonic_servo VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 99)

# Windows 特定设置
if(WIN32)
    add_definitions(-D_WIN32_WINNT=0x0600)
    add_definitions(-DWIN32_LEAN_AND_MEAN)
endif()

# Npcap SDK 路径 (可通过 -DNPCAP_SDK_DIR=xxx 指定)
if(NOT DEFINED NPCAP_SDK_DIR)
    set(NPCAP_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/npcap-sdk")
endif()

# 检查 Npcap SDK
if(EXISTS "${NPCAP_SDK_DIR}/Include")
    message(STATUS "Found Npcap SDK at: ${NPCAP_SDK_DIR}")
    set(NPCAP_INCLUDE_DIR "${NPCAP_SDK_DIR}/Include")
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(NPCAP_LIB_DIR "${NPCAP_SDK_DIR}/Lib/x64")
    else()
        set(NPCAP_LIB_DIR "${NPCAP_SDK_DIR}/Lib")
    endif()
else()
    message(WARNING "Npcap SDK not found at ${NPCAP_SDK_DIR}, using system paths")
    set(NPCAP_INCLUDE_DIR "")
    set(NPCAP_LIB_DIR "")
endif()

# SOEM 源码路径
set(SOEM_DIR ${CMAKE_CURRENT_SOURCE_DIR}/soem)

# SOEM 源文件
set(SOEM_SOURCES
    ${SOEM_DIR}/soem/ethercatbase.c
    ${SOEM_DIR}/soem/ethercatcoe.c
    ${SOEM_DIR}/soem/ethercatconfig.c
    ${SOEM_DIR}/soem/ethercatdc.c
    ${SOEM_DIR}/soem/ethercatfoe.c
    ${SOEM_DIR}/soem/ethercatmain.c
    ${SOEM_DIR}/soem/ethercatprint.c
    ${SOEM_DIR}/soem/ethercatsoe.c
    ${SOEM_DIR}/osal/win32/osal.c
    ${SOEM_DIR}/oshw/win32/nicdrv.c
    ${SOEM_DIR}/oshw/win32/oshw.c
)

# SOEM 头文件路径
set(SOEM_INCLUDES
    ${SOEM_DIR}/soem
    ${SOEM_DIR}/osal
    ${SOEM_DIR}/osal/win32
    ${SOEM_DIR}/oshw/win32
)

# 我们的源文件
set(SERVO_SOURCES
    src/panasonic_servo.c
)

# 创建 DLL
add_library(panasonic_servo SHARED
    ${SERVO_SOURCES}
    ${SOEM_SOURCES}
)

target_include_directories(panasonic_servo PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${SOEM_INCLUDES}
    ${NPCAP_INCLUDE_DIR}
)

# Windows 链接库
if(WIN32)
    if(NOT "${NPCAP_LIB_DIR}" STREQUAL "")
        link_directories(${NPCAP_LIB_DIR})
        target_link_directories(panasonic_servo PRIVATE ${NPCAP_LIB_DIR})
    endif()
    
    target_link_libraries(panasonic_servo
        ws2_32
        winmm
        wpcap
        Packet
    )
endif()

# 导出符号
target_compile_definitions(panasonic_servo PRIVATE PANASONIC_SERVO_EXPORTS)

# 安装
install(TARGETS panasonic_servo
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)

install(FILES include/panasonic_servo.h DESTINATION include)

# 测试程序
add_executable(servo_test test/test_servo.c)
target_include_directories(servo_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(servo_test panasonic_servo)
