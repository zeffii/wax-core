@echo off
rem Pull webtracker and wax-core, then build wax-core (build.bat), then ask whether to run it. "build2.bat run" starts wax-app without asking.
rem webtracker is looked for beside this folder (..\webtracker); set WEBTRACKER to its folder if it is elsewhere.
setlocal
cd /d "%~dp0"
if not defined WEBTRACKER set "WEBTRACKER=%~dp0..\webtracker"

echo === Pulling webtracker ===
if exist "%WEBTRACKER%\.git" (
  git -C "%WEBTRACKER%" pull --ff-only
  if errorlevel 1 goto pullfailed
) else (
  echo webtracker was not found at %WEBTRACKER%: skipped. Set WEBTRACKER to its folder to pull it too.
)

echo.
echo === Pulling wax-core ===
git pull --ff-only
if errorlevel 1 goto pullfailed

rem with nothing given, it asks after the build whether to run wax-app (R)
if "%~1"=="" (call "%~dp0build.bat" ask) else (call "%~dp0build.bat" %*)
exit /b %errorlevel%

:pullfailed
echo.
echo === A pull failed (local changes in the way, or no network): the messages above say why. Nothing was built. ===
pause
exit /b 1
