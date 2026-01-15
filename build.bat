@echo off
chcp 65001 >nul
echo ========================================
echo 松下伺服 DLL 编译脚本
echo ========================================
echo.

cd /d "%~dp0"

REM 检查 SOEM 是否存在
if not exist "soem" (
    echo [1/4] 下载 SOEM 源码...
    git clone https://github.com/OpenEtherCATsociety/SOEM.git soem
    if errorlevel 1 (
        echo 错误: 下载 SOEM 失败，请确保已安装 Git
        pause
        exit /b 1
    )
) else (
    echo [1/4] SOEM 已存在，跳过下载
)

REM 检查 MinGW
where gcc >nul 2>&1
if errorlevel 1 (
    echo.
    echo 错误: 未找到 GCC 编译器
    echo 请安装 MinGW-w64 或将其添加到 PATH
    echo.
    echo 推荐下载: https://github.com/niXman/mingw-builds-binaries/releases
    echo 选择: x86_64-xxx-posix-seh
    pause
    exit /b 1
)

echo [2/4] 创建构建目录...
if not exist "build" mkdir build
cd build

echo [3/4] 运行 CMake...
cmake -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release ..
if errorlevel 1 (
    echo 错误: CMake 配置失败
    pause
    exit /b 1
)

echo [4/4] 编译...
mingw32-make -j4
if errorlevel 1 (
    echo 错误: 编译失败
    pause
    exit /b 1
)

echo.
echo ========================================
echo 编译成功!
echo ========================================
echo.
echo DLL 文件: %cd%\panasonic_servo.dll
echo 测试程序: %cd%\servo_test.exe
echo.
echo 使用前请确保已安装 Npcap (https://npcap.com/)
echo.
pause
