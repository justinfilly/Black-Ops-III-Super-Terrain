@echo off
rem Builds SuperTerrain.dll with Visual Studio and copies it into Black Ops III. Just double-click it.
rem It needs Visual Studio 2022 or newer with "Desktop development with C++" (the free Community edition is fine).
setlocal
cd /d "%~dp0"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto novs
set "VS="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS goto novs
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
if errorlevel 1 goto novs
cd /d "%~dp0"

echo Building Super Terrain...
if not exist out mkdir out
cl /nologo /std:c++17 /permissive- /O2 /MT /EHsc /W3 /utf-8 /LD /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /DNDEBUG SuperTerrain.cpp st_core.cpp st_material.cpp st_graph.cpp st_draw_win.cpp /Foout\ /Feout\SuperTerrain.dll /link user32.lib gdi32.lib comctl32.lib comdlg32.lib gdiplus.lib ole32.lib > out\build.log 2>&1
if errorlevel 1 goto failed
echo Built "%~dp0out\SuperTerrain.dll"

rem The mod tools set TA_TOOLS_PATH to the Black Ops III folder. Otherwise try Steam's usual place, then ask.
set "BO3=%TA_TOOLS_PATH%"
if not defined BO3 set "BO3=%ProgramFiles(x86)%\Steam\steamapps\common\Call of Duty Black Ops III"
:checkgame
if "%BO3:~-1%"=="\" set "BO3=%BO3:~0,-1%"
if exist "%BO3%\bin\Radiant_modtools.exe" goto install
echo.
echo The Black Ops III mod tools were not found at "%BO3%".
echo Drag your "Call of Duty Black Ops III" folder onto this window and press Enter,
echo or just press Enter to skip installing.
set "BO3="
set /p "BO3=Folder: "
if not defined BO3 goto skipped
set "BO3=%BO3:"=%"
if not defined BO3 goto skipped
goto checkgame

:install
if not exist "%BO3%\bin\plugins\SuperTerrain" mkdir "%BO3%\bin\plugins\SuperTerrain"
copy /y out\SuperTerrain.dll "%BO3%\bin\plugins\SuperTerrain\" >nul
if errorlevel 1 goto inuse
echo.
echo Done. Super Terrain is in "%BO3%\bin\plugins\SuperTerrain"
echo Start Radiant, press Ctrl+Shift+P and tick Super Terrain. It needs MTPlugins 1.1.3 or newer.
pause
exit /b 0

:skipped
echo.
echo Not installed. Copy out\SuperTerrain.dll to bin\plugins\SuperTerrain in your Black Ops III folder yourself.
pause
exit /b 0
:novs
echo The Visual Studio C++ tools were not found.
echo Open Visual Studio Installer, press Modify, tick "Desktop development with C++", install it, then run this again.
pause
exit /b 1
:failed
type out\build.log
echo.
echo The build failed. The messages above are also in out\build.log.
pause
exit /b 1
:inuse
echo.
echo It was built, but could not be copied. Close Radiant and run this again.
pause
exit /b 1
