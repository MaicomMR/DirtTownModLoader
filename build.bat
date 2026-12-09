@echo off
rem Builds build\version.dll (the Dirt Town Mod Loader) with MSVC.
setlocal
call "%~dp0tools\vsenv.bat" || exit /b 1
cd /d "%~dp0"
if not exist build mkdir build
if not exist build\imgui mkdir build\imgui
set IMGUI=third_party\imgui-1.92.9-docking
set FLAGS=/nologo /O2 /MT /EHsc /std:c++20 /DNDEBUG /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE /I%IMGUI% /DIMGUI_USER_CONFIG="\"../../src/loader_imconfig.h\""
rem Dear ImGui (the game's version, drawn in the game's own context: kit_spawner.cpp); only rebuilt when missing
if not exist build\imgui\imgui_widgets.obj (
  cl %FLAGS% /W1 /c /Fobuild\imgui\ %IMGUI%\imgui.cpp %IMGUI%\imgui_draw.cpp %IMGUI%\imgui_tables.cpp %IMGUI%\imgui_widgets.cpp || (echo BUILD FAILED & exit /b 1)
)
rc /nologo /fo build\version.res src\version.rc || (echo BUILD FAILED & exit /b 1)
ml64 /nologo /c /Fobuild\kit_thunks.obj src\kit_thunks.asm || (echo BUILD FAILED & exit /b 1)
cl %FLAGS% /W3 /Fobuild\ src\loader.cpp src\kit.cpp src\kit_water.cpp src\kit_bring.cpp src\kit_models.cpp src\kit_spawner.cpp src\kit_excavator.cpp src\ml_api.cpp src\mod_config.cpp src\kit_board.cpp src\mod_dirs.cpp src\kit_notice.cpp src\kit_stable.cpp src\luau_bridge.cpp src\inspector.cpp /LD /Fe:build\version.dll ^
  build\kit_thunks.obj build\imgui\imgui.obj build\imgui\imgui_draw.obj build\imgui\imgui_tables.obj build\imgui\imgui_widgets.obj build\version.res /link /DEF:src\version.def user32.lib bcrypt.lib
if errorlevel 1 (echo BUILD FAILED & exit /b 1)
echo built build\version.dll
