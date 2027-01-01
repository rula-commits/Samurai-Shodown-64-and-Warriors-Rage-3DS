@echo off
rem Builds the game on Windows, inside Windows' own Linux (WSL). Double-click it.
rem First put your own sams64.zip, hng64.zip, and sams64_2.zip (optional) in roms.
setlocal
cd /d "%~dp0"
if /i not "%~1"=="/tools" (
  if not exist "roms\sams64.zip" goto noroms
  if not exist "roms\hng64.zip" goto noroms
)
where wsl >nul 2>nul || goto nowsl
set "WSL_UTF8=1"
if not defined DISTRO (
  for %%D in (Ubuntu-24.04 Ubuntu) do if not defined DISTRO wsl -d %%D -u root -- true >nul 2>nul && set "DISTRO=%%D"
)
if not defined DISTRO goto nowsl

echo Getting Ubuntu's build tools...
wsl -d %DISTRO% -u root -- bash -c "export DEBIAN_FRONTEND=noninteractive; apt-get update -qq && apt-get install -y -qq git rsync build-essential cmake python3 python3-pil gcc-arm-none-eabi libnewlib-arm-none-eabi libstdc++-arm-none-eabi-newlib fonts-inter >/dev/null" || goto failed
wsl -d %DISTRO% -- bash port/wsl_build.sh %~1 || goto failed
if /i "%~1"=="/tools" exit /b 0
echo.
echo Done: out\ss64.cia  (for your own console only: it contains the translated game)
if "%~1"=="" pause
exit /b 0

:noroms
echo Put your own sams64.zip and hng64.zip in the roms folder first.
if not exist roms mkdir roms
goto end

:nowsl
echo This needs Ubuntu in Windows' Linux feature, WSL. To install it, open
echo PowerShell as administrator, run this, and restart if it asks you to:
echo.
echo     wsl --install -d Ubuntu-24.04
echo.
echo Choose a user name and password when it asks, then run build.bat again.
goto end

:failed
echo.
echo It did not work. The messages above say why.
:end
if "%~1"=="" pause
exit /b 1
