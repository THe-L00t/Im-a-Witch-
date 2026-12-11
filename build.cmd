@echo off
chcp 65001 >nul
rem 사용법: build.cmd [Debug^|Release]   (기본 Debug)
setlocal
set CONFIG=%~1
if "%CONFIG%"=="" set CONFIG=Debug
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do set MSBUILD=%%i
if not defined MSBUILD (
  echo MSBuild를 찾지 못했습니다.
  exit /b 1
)
"%MSBUILD%" "%~dp0Im-a-Witch.slnx" /m /nologo /v:minimal /p:Configuration=%CONFIG% /p:Platform=x64
exit /b %ERRORLEVEL%
