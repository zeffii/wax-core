@echo off
rem One-click build of native Wax (Release). Double-click it, or run "build.bat run" to start wax-app afterwards ("build.bat ask": asks; "build.bat nopause": no pause at the end, for build3.bat).
rem Needs Visual Studio 2022 or its Build Tools with "Desktop development with C++" (see docs\BUILDING.md).
setlocal
cd /d "%~dp0"

rem Find Visual Studio and set up its compiler and CMake for this window (skipped when that is already done).
where cl >nul 2>nul
if not errorlevel 1 goto configure
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto novs
set "VSDIR="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto nocpp
if not exist "%VSDIR%\Common7\Tools\VsDevCmd.bat" goto nocpp
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul

:configure
echo.
echo === Configuring ===
cmake -S . -B build
if errorlevel 1 goto failed

echo.
echo === Building (Release) ===
cmake --build build --config Release --parallel %NUMBER_OF_PROCESSORS%
if errorlevel 1 goto failed

set "APP=build\Release\wax-app.exe"
if not exist "%APP%" set "APP=build\wax-app.exe"
echo.
echo === Built: %APP% ===
if /i "%~1"=="run" start "" "%APP%"
if /i "%~1"=="run" exit /b 0
if /i not "%~1"=="ask" goto done
choice /c RQ /n /m "Press R to run wax-app, or Q to close: "
if errorlevel 2 exit /b 0
start "" "%APP%"
exit /b 0

:done
if /i not "%~1"=="nopause" pause
exit /b 0

:novs
echo Visual Studio 2022 was not found. Install it, or its Build Tools, with "Desktop development with C++".
goto failed

:nocpp
echo Visual Studio was found, but without the C++ tools. Add "Desktop development with C++" in the Visual Studio Installer.
goto failed

:failed
echo.
echo === The build failed: the messages above say why ===
if /i not "%~1"=="nopause" pause
exit /b 1
