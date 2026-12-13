@echo off
chcp 65001 >nul
rem 셰이더 빌드: HLSL -> DXIL (.cso), Shader Model 6.6 (바인드리스).
rem 사용법: compile_shaders.cmd <출력폴더> <Debug|Release>
setlocal enabledelayedexpansion
set "OUT=%~1"
set "CFG=%~2"
set "SRC=%~dp0..\Shaders"
set "KITS=%ProgramFiles(x86)%\Windows Kits\10\bin"
set "DXC="
for /f "delims=" %%d in ('dir /b /ad /o-n "!KITS!\10.*" 2^>nul') do (
  if not defined DXC if exist "!KITS!\%%d\x64\dxc.exe" set "DXC=!KITS!\%%d\x64\dxc.exe"
)
if not defined DXC (
  echo error: Windows SDK의 dxc.exe를 찾지 못했습니다.
  exit /b 1
)
if /i "%CFG%"=="Debug" (set "FLAGS=-Od -Zi -Qembed_debug") else (set "FLAGS=-O3")
if not exist "%OUT%" mkdir "%OUT%"
set ERR=0

call :compile Mesh VSMesh vs
call :compile Mesh PSMesh ps
call :compile Mesh PSMeshSolid ps
call :compile Mesh VSShadow vs
call :compile Mesh PSShadow ps
call :compile Terrain VSTerrain vs
call :compile Terrain PSTerrain ps
call :compile Terrain VSTerrainShadow vs
call :compile Terrain PSTerrainShadow ps
call :compile Terrain VSSection vs
call :compile Terrain PSSection ps
call :compile Terrain VSWater vs
call :compile Terrain PSWater ps
call :compile Post VSFullscreen vs
call :compile Lighting PSVisibilityRT ps
call :compile Lighting PSVisibilityRaster ps
call :compile Lighting PSDenoise ps
call :compile Lighting PSResolve ps
call :compile Lighting PSGapMap ps
call :compile Lighting PSGapMapRT ps
call :compile Outline PSEdge ps
call :compile Shafts PSShaftBlur ps
call :compile Shafts PSShaftShape ps
call :compile Shafts PSShafts ps
call :compile Post PSComposite ps
call :compile Post PSBright ps
call :compile Post PSBlur ps
call :compile Post PSFinal ps

if not "!ERR!"=="0" (
  echo error: 셰이더 컴파일 실패
  exit /b 1
)
echo 셰이더 28개 컴파일 완료 ^(%CFG%^)
exit /b 0

:compile
"!DXC!" -nologo -HV 2021 -T %3_6_6 -E %2 !FLAGS! -WX -I "%SRC%" -Fo "%OUT%\%1_%2.cso" "%SRC%\%1.hlsl"
if errorlevel 1 (
  echo error: %1.hlsl %2
  set ERR=1
)
exit /b 0
