@echo off
rem Shader check capture set: saves the same fixed views as BMP (1920x1080).
rem Usage: capture_set.cmd <out_dir> [hour] [extra args...]
rem   capture_set.cmd C:\temp\cap             day 10.7
rem   capture_set.cmd C:\temp\cap 18.3        dusk
rem   capture_set.cmd C:\temp\cap 10.7 --debug-view 10
rem Uses bin\Release\Witch.exe. A window opens briefly for each view.
rem (ASCII only on purpose: cmd misparsed this file when it had UTF-8 Korean text.)
setlocal enabledelayedexpansion
set "OUT=%~1"
set "HOUR=%~2"
if "%OUT%"=="" (
  echo Usage: capture_set.cmd ^<out_dir^> [hour] [extra args...]
  exit /b 1
)
if "%HOUR%"=="" set "HOUR=10.7"
set "EXE=%~dp0..\bin\Release\Witch.exe"
if not exist "%EXE%" (
  echo error: %EXE% not found. Run build.cmd Release first.
  exit /b 1
)
if not exist "%OUT%" mkdir "%OUT%"
set "EXTRA="
shift
shift
:args
if not "%~1"=="" (
  set "EXTRA=!EXTRA! %1"
  shift
  goto args
)
set "BASE=--time %HOUR% --yaw-step 7 --pos 0.35,-0.55 --pitch 35 --lock-cube 0,0"
set ERR=0

rem name    camera (--look moves the aim point from the cube center, smaller --fov = closer)
rem The cube covers 18.8 m since 2026-12-14 (kCubeScale 2.35 in Engine/Render/Diorama.h).
rem   hero      = whole cube: distance 21 * 2.35, default aim height.
rem   close-ups = same views as before the change: distance 21, aim height given explicitly (the default was 0.6).
call :shot hero   "--distance 49.35 --fov 28.4"
call :shot bridge "--distance 21 --fov 7 --look 2.5,-2.0 --target-height 0.6"
call :shot witch  "--distance 21 --fov 6 --look 0.35,-0.55 --target-height 0.8"
call :shot house  "--distance 21 --fov 13 --look 1.6,2.6 --target-height 1.3"
call :shot fence  "--distance 21 --fov 9 --look -2.0,-1.5 --target-height 0.6"
call :shot oak    "--distance 21 --fov 9 --look -1.5,1.5 --target-height 0.6"
call :shot meadow "--distance 21 --fov 7 --look -2.4,-2.6 --target-height 0.6"

if not "!ERR!"=="0" exit /b 1
echo 7 captures saved: %OUT%
exit /b 0

:shot
"%EXE%" --capture "%OUT%\%~1.bmp" %BASE% %~2 !EXTRA!
if errorlevel 1 (
  echo error: %~1
  set ERR=1
)
exit /b 0
