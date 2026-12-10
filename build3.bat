@echo off
rem Like build2.bat, but it stays open: pull webtracker and wax-core, build wax-core, then
rem   Space: pull and build again,  R: run wax-app (and stay),  Q or Esc: close.
rem webtracker is looked for beside this folder (..\webtracker); set WEBTRACKER to its folder if it is elsewhere.
rem (Close wax-app before building again: Windows won't let a running wax-app.exe be replaced.)
setlocal
cd /d "%~dp0"
if not defined WEBTRACKER set "WEBTRACKER=%~dp0..\webtracker"

:again
cls
echo === Pulling webtracker ===
if exist "%WEBTRACKER%\.git" (
  git -C "%WEBTRACKER%" pull --ff-only
) else (
  echo webtracker was not found at %WEBTRACKER%: skipped. Set WEBTRACKER to its folder to pull it too.
)
echo.
echo === Pulling wax-core ===
git pull --ff-only
if errorlevel 1 (
  echo.
  echo === A pull failed ^(local changes in the way, or no network^): the messages above say why. Nothing was built. ===
  goto ask
)
call "%~dp0build.bat" nopause

:ask
set "APP=build\Release\wax-app.exe"
if not exist "%APP%" set "APP=build\wax-app.exe"
echo.
rem the commit this build is of (and webtracker's, the tables are generated from it)
<nul set /p "=wax-core:   "
git log -1 --format="%%h  %%ad  %%s" --date=short
if exist "%WEBTRACKER%\.git" (
  <nul set /p "=webtracker: "
  git -C "%WEBTRACKER%" log -1 --format="%%h  %%ad  %%s" --date=short
)
echo.
echo Space: pull and build again    R: run wax-app    Q: close
rem (choice can't take Space, so PowerShell reads the key)
for /f "usebackq delims=" %%k in (`powershell -NoProfile -Command "[Console]::ReadKey($true).Key"`) do set "KEY=%%k"
if /i "%KEY%"=="Spacebar" goto again
if /i "%KEY%"=="R" (
  if exist "%APP%" (start "" "%APP%") else (echo wax-app hasn't been built yet.)
  goto ask
)
if /i "%KEY%"=="Q" exit /b 0
if /i "%KEY%"=="Escape" exit /b 0
goto ask
