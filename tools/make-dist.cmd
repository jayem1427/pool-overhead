@echo off
rem Builds Pool+ and packs dist\PoolPlus-<version>.zip, the release Ignition installs:
rem   plugins\PoolPlus.asi, plugins\PoolPlus.ini, scripts\poolplus_hud.luau, README.md, LICENSE
rem The version comes from src\version.hpp. Needs what build.cmd needs, and tar (Windows 10 and later).
setlocal
set "ROOT=%~dp0.."
for /f "tokens=3" %%v in ('findstr /c:"#define POOLPLUS_VERSION" "%ROOT%\src\version.hpp"') do set "VER=%%~v"
if "%VER%"=="" ( echo No POOLPLUS_VERSION in src\version.hpp. & exit /b 1 )
call "%ROOT%\build.cmd" || exit /b 1
set "STAGE=%ROOT%\bin\dist-stage"
if exist "%STAGE%" rmdir /s /q "%STAGE%"
mkdir "%STAGE%\plugins" "%STAGE%\scripts" || exit /b 1
copy /y "%ROOT%\bin\PoolPlus.asi" "%STAGE%\plugins\" >nul || exit /b 1
copy /y "%ROOT%\src\PoolPlus.ini" "%STAGE%\plugins\" >nul || exit /b 1
copy /y "%ROOT%\scripts\poolplus_hud.luau" "%STAGE%\scripts\" >nul || exit /b 1
copy /y "%ROOT%\README.md" "%STAGE%\" >nul || exit /b 1
copy /y "%ROOT%\LICENSE" "%STAGE%\" >nul || exit /b 1
if not exist "%ROOT%\dist" mkdir "%ROOT%\dist"
set "ZIP=%ROOT%\dist\PoolPlus-%VER%.zip"
if exist "%ZIP%" del "%ZIP%"
"%SystemRoot%\System32\tar.exe" -a -c -f "%ZIP%" -C "%STAGE%" plugins scripts README.md LICENSE || exit /b 1
rmdir /s /q "%STAGE%"
echo Packed dist\PoolPlus-%VER%.zip
