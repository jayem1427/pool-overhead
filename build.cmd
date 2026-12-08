@echo off
rem Builds PoolOverhead.asi with the Visual Studio 2022 Build Tools (C++ workload).
rem Point VICEHOOK_SDK at the SDK folder from the ViceHook release zip (the one with inc\ and lib\).
setlocal
if "%VICEHOOK_SDK%"=="" set "VICEHOOK_SDK=%~dp0SDK"
if not exist "%VICEHOOK_SDK%\inc\natives.h" (
  echo ViceHook SDK not found at %VICEHOOK_SDK% - set VICEHOOK_SDK to its folder.
  exit /b 1
)
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if "%VS%"=="" ( echo Visual Studio C++ build tools not found. & exit /b 1 )
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%~dp0bin" mkdir "%~dp0bin"
cl /nologo /std:c++17 /O2 /MT /EHsc /W3 /LD /I "%VICEHOOK_SDK%\inc" "%~dp0src\PoolOverhead.cpp" /Fo"%~dp0bin\\" /Fe"%~dp0bin\PoolOverhead.asi" /link /NOLOGO "%VICEHOOK_SDK%\lib\ViceHook.lib" user32.lib || exit /b 1
copy /y "%~dp0src\PoolOverhead.ini" "%~dp0bin\" >nul
echo Built bin\PoolOverhead.asi
