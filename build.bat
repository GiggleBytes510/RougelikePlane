@echo off
chcp 65001 >nul
title 编译飞机大战

echo ============================================
echo         飞机大战 - C++ 编译脚本
echo ============================================
echo.

:: 尝试 MSVC
where cl >nul 2>nul
if %errorlevel% equ 0 (
    echo [检测到] Microsoft Visual C++ (MSVC)
    echo [编译中] cl /EHsc /O2 main.cpp ...
    cl /EHsc /O2 /Fe:"飞机大战.exe" main.cpp user32.lib gdi32.lib
    if %errorlevel% equ 0 (
        echo.
        echo ============================================
        echo   编译成功！双击 "飞机大战.exe" 运行
        echo ============================================
        pause
        exit /b 0
    ) else (
        echo [错误] MSVC 编译失败，尝试 MinGW...
    )
)

:: 尝试 MinGW
where g++ >nul 2>nul
if %errorlevel% equ 0 (
    echo [检测到] MinGW (g++)
    echo [编译中] g++ -O2 main.cpp ...
    g++ -O2 -static -std=c++11 main.cpp -o "飞机大战.exe" -lgdi32 -mwindows
    if %errorlevel% equ 0 (
        echo.
        echo ============================================
        echo   编译成功！双击 "飞机大战.exe" 运行
        echo ============================================
        pause
        exit /b 0
    ) else (
        echo [错误] MinGW 编译失败
    )
)

echo.
echo ============================================
echo   未检测到可用的 C++ 编译器！
echo.
echo   请安装以下任一编译器：
echo   1. Visual Studio (含 MSVC)
echo      https://visualstudio.microsoft.com/
echo   2. MinGW-w64
echo      https://www.mingw-w64.org/
echo.
echo   安装后请在命令行中重新运行此脚本
echo ============================================
pause
exit /b 1
