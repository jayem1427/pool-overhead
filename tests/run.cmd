@echo off
rem Builds and runs the rule tests (no game, no VISE SDK needed). Needs the Visual Studio 2022 Build Tools.
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if "%VS%"=="" ( echo Visual Studio C++ build tools not found. & exit /b 1 )
rem vcvars looks for vswhere on PATH: give it the installer folder, or it says vswhere is not found.
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%~dp0..\bin" mkdir "%~dp0..\bin"
cl /nologo /std:c++20 /O2 /MT /EHsc /W4 "%~dp0rules_test.cpp" /Fo"%~dp0..\bin\\" /Fe"%~dp0..\bin\rules_test.exe" || exit /b 1
"%~dp0..\bin\rules_test.exe"
