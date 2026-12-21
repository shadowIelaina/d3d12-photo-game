@echo off
chcp 65001 >nul 2>nul
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0"

set "BUILD_DIR=build"
set "EXE=%BUILD_DIR%\Release\LanternPhotographer.exe"

if not exist "%EXE%" goto :need_build
echo( [信息] 已检测到已构建版本，直接启动。
goto :launch

:need_build
echo( [信息] 首次运行，开始检查构建环境。

rem ---------- 1. 查找 VS2022 或 Build Tools 2022 的安装路径 ----------
rem vswhere 的 -products * 才能把 Build Tools 实例也列出来
set "VS_PATH="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" goto :run_vswhere
set "VSWHERE=%ProgramFiles%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" goto :run_vswhere
goto :vs_fallback

:run_vswhere
if not exist "%TEMP%" goto :vs_fallback
"%VSWHERE%" -latest -products * -version "[17.0,18.0)" -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > "%TEMP%\lantern_vs.txt" 2>nul
if not exist "%TEMP%\lantern_vs.txt" goto :vs_fallback
set /p VS_PATH=<"%TEMP%\lantern_vs.txt"
del /q "%TEMP%\lantern_vs.txt" >nul 2>nul

:vs_fallback
if defined VS_PATH goto :vs_ok
if exist "%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" set "VS_PATH=%ProgramFiles%\Microsoft Visual Studio\2022\Community"
if exist "%ProgramFiles%\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat" set "VS_PATH=%ProgramFiles%\Microsoft Visual Studio\2022\Professional"
if exist "%ProgramFiles%\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat" set "VS_PATH=%ProgramFiles%\Microsoft Visual Studio\2022\Enterprise"
if exist "%ProgramFiles%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" set "VS_PATH=%ProgramFiles%\Microsoft Visual Studio\2022\BuildTools"
if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" set "VS_PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\Community"
if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat" set "VS_PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\Professional"
if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat" set "VS_PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\Enterprise"
if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" set "VS_PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools"
if defined VS_PATH goto :vs_ok
goto :err_toolchain

:vs_ok
echo( [信息] 已检测到 VS2022 或 Build Tools 2022 的 C++ 工具链。

rem ---------- 2. 优先使用 VS 自带 CMake，其次查系统 PATH ----------
set "CMAKE="
set "VS_CMAKE=%VS_PATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if exist "%VS_CMAKE%" set "CMAKE=%VS_CMAKE%"
if defined CMAKE goto :cmake_ok
where cmake >nul 2>nul
if not errorlevel 1 set "CMAKE=cmake"
if defined CMAKE goto :cmake_ok
goto :err_cmake

:cmake_ok
echo( [信息] 已找到可用的 CMake。

rem ---------- 3. 首次配置与 Release 构建 ----------
echo( [信息] 正在配置工程，生成器 Visual Studio 17 2022，架构 x64。
"%CMAKE%" -S . -B "%BUILD_DIR%" -G "Visual Studio 17 2022" -A x64
if errorlevel 1 goto :err_configure

echo( [信息] 开始 Release 构建，首次编译可能需要几分钟。
"%CMAKE%" --build "%BUILD_DIR%" --config Release --parallel
if errorlevel 1 goto :err_build

if not exist "%EXE%" goto :err_noexe

:launch
echo( [信息] 启动游戏。
start "" "%EXE%"
exit /b 0

rem ---------- 错误提示：只打印文本，然后暂停 ----------
:err_toolchain
echo(
echo( [错误] 未检测到 VS2022 / Build Tools 2022 的 C++ 工具链。
echo(        请打开 Visual Studio Installer，勾选「使用 C++ 的桌面开发」工作负载。
echo(        同时请勾选 Windows 10 或 11 SDK。
echo(        只安装 Build Tools 时，请勾选「C++ 生成工具」和 Windows SDK。
echo(        安装完成后重新双击本脚本。
echo(        下载地址 https://visualstudio.microsoft.com/zh-hans/downloads/
goto :fail

:err_cmake
echo(
echo( [错误] 没有找到可用的 CMake。
echo(        已检查 VS2022 / Build Tools 2022 自带 CMake 和系统 PATH。
echo(        请在 Visual Studio Installer 中勾选「C++ CMake 工具」。
echo(        或单独安装 CMake 3.20 或更高版本，并加入系统 PATH。
echo(        下载地址 https://cmake.org/download/
goto :fail

:err_configure
echo(
echo( [错误] CMake 配置失败。
echo(        请检查 VS2022 或 Build Tools 2022 是否安装 C++ 生成工具和 Windows 10 或 11 SDK。
echo(        如果 build 目录来自旧版本，请删除 build 目录后重试。
goto :fail

:err_build
echo(
echo( [错误] 编译失败。
echo(        请向上滚动，查看第一条 error C 或 LNK 开头的错误信息。
goto :fail

:err_noexe
echo(
echo( [错误] 构建结束，但没有找到 LanternPhotographer.exe。
echo(        请检查 build\Release 目录，或删除 build 后重试。
goto :fail

:fail
echo(
echo( 按任意键关闭此窗口。
pause >nul
exit /b 1
