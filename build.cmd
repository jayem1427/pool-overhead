@echo off
rem Builds PoolOverhead.asi, a VISE plugin, with the Visual Studio 2022 Build Tools (C++ workload).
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
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%~dp0bin" mkdir "%~dp0bin"
cl /nologo /std:c++20 /O2 /MT /EHsc /W3 /LD /I "%VISE_SDK%\include" "%~dp0src\PoolOverhead.cpp" /Fo"%~dp0bin\\" /Fe"%~dp0bin\PoolOverhead.asi" /link /NOLOGO user32.lib || exit /b 1
copy /y "%~dp0src\PoolOverhead.ini" "%~dp0bin\" >nul
echo Built bin\PoolOverhead.asi
