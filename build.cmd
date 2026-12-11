@echo off
rem Builds PoolPlus.asi, a VISE plugin, with the Visual Studio 2022 Build Tools (C++ workload).
rem Point VISE_SDK at the folder from VISE's Developer SDK zip (the one with include\vise.h).
setlocal
if "%VISE_SDK%"=="" set "VISE_SDK=%~dp0vise-sdk"
if not exist "%VISE_SDK%\include\vise.h" (
  echo VISE SDK not found at %VISE_SDK% - set VISE_SDK to its folder.
  exit /b 1
)
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if "%VS%"=="" ( echo Visual Studio C++ build tools not found. & exit /b 1 )
rem vcvars looks for vswhere on PATH: give it the installer folder, or it says vswhere is not found.
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "SRC=%~dp0src"
set "OUT=%~dp0bin"
if not exist "%OUT%\obj" mkdir "%OUT%\obj"
rem The default PoolPlus.ini goes inside the plugin too (written out when upgrading from NineBall / PoolOverhead).
rc /nologo /fo "%OUT%\obj\PoolPlus.res" "%SRC%\PoolPlus.rc" || exit /b 1
cl /nologo /std:c++20 /O2 /MT /EHsc /W3 /LD /I "%VISE_SDK%\include" ^
  "%SRC%\PoolPlus.cpp" "%SRC%\common\setup.cpp" "%SRC%\camera\camera.cpp" "%SRC%\nineball\nineball.cpp" ^
  "%OUT%\obj\PoolPlus.res" /Fo"%OUT%\obj\\" /Fe"%OUT%\PoolPlus.asi" /link /NOLOGO /IMPLIB:"%OUT%\obj\PoolPlus.lib" user32.lib || exit /b 1
copy /y "%SRC%\PoolPlus.ini" "%OUT%\" >nul
echo Built bin\PoolPlus.asi
