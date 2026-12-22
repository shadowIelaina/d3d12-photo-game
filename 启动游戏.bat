@echo off
chcp 65001 >nul 2>nul
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0"

rem ===========================================================================
rem  This file is pure ASCII on purpose.
rem  All Chinese messages live in tools\msg\*.txt and are printed with "type".
rem  cmd only ever sees ASCII here, so it can never mis-parse a Chinese line
rem  into a command (that is what broke v0.1.3 / v0.1.4 on real Windows).
rem ===========================================================================

set "BUILD_DIR=build"
set "EXE=%BUILD_DIR%\Release\LanternPhotographer.exe"
set "MSG=%~dp0tools\msg"
set "LOGFILE=%~dp0%BUILD_DIR%\Release\lantern.log"

call :say build_check.txt

rem ---------- 1. find VS2022 or Build Tools 2022 ----------
rem -products * is required, otherwise vswhere hides Build Tools instances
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
rem for /f strips the trailing CR that set /p would keep
for /f "usebackq delims=" %%v in ("%TEMP%\lantern_vs.txt") do set "VS_PATH=%%v"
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
call :say vs_ok.txt

rem ---------- 2. prefer the CMake that ships with VS, then PATH ----------
set "CMAKE="
set "VS_CMAKE=%VS_PATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if exist "%VS_CMAKE%" set "CMAKE=%VS_CMAKE%"
if defined CMAKE goto :cmake_ok
where cmake >nul 2>nul
if not errorlevel 1 set "CMAKE=cmake"
if defined CMAKE goto :cmake_ok
goto :err_cmake

:cmake_ok
call :say cmake_ok.txt

rem ---------- 3. configure on first run, then always incremental build ----------
rem Every launch builds first: the old "exe exists -> skip build" path is gone,
rem so a freshly pulled change can never be masked by a stale exe. When nothing
rem changed, cmake --build only re-checks timestamps and returns in seconds.
if exist "%BUILD_DIR%\CMakeCache.txt" goto :build

call :say configuring.txt
"%CMAKE%" -S . -B "%BUILD_DIR%" -G "Visual Studio 17 2022" -A x64
if errorlevel 1 goto :err_configure

:build
call :say building.txt
"%CMAKE%" --build "%BUILD_DIR%" --config Release --parallel
if errorlevel 1 goto :err_build

if not exist "%EXE%" goto :err_noexe

:launch
call :say launching.txt
start /wait "" "%EXE%"
set "RC=%ERRORLEVEL%"
echo(Game exited with exit code %RC%
if not exist "%LOGFILE%" goto :launch_no_log
echo(Log file: %LOGFILE%
goto :launch_hint

:launch_no_log
echo(Log file not found: %LOGFILE%

:launch_hint
call :say exit_hint.txt
pause >nul
exit /b %RC%

rem ---------- error branches: text only, then wait for a key ----------
:err_toolchain
call :say err_toolchain.txt
goto :fail

:err_cmake
call :say err_cmake.txt
goto :fail

:err_configure
call :say err_configure.txt
goto :fail

:err_build
call :say err_build.txt
goto :fail

:err_noexe
call :say err_noexe.txt
goto :fail

rem ---------- helpers ----------
:say
rem %1 is a file name inside tools\msg, printed byte for byte by type
if not exist "%MSG%\%~1" goto :say_missing
type "%MSG%\%~1"
exit /b 0
:say_missing
echo([ERROR] Missing message file under tools\msg
echo([ERROR] Please re-extract the whole zip package, tools\msg is required.
exit /b 0

:fail
call :say pause_hint.txt
pause >nul
exit /b 1
