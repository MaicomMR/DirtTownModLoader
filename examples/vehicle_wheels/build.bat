@echo off
rem Build and test the example without needing the game or any extracted assets.
setlocal
call "%~dp0..\..\tools\vsenv.bat" || exit /b 1
pushd "%~dp0"
if not exist build mkdir build
cl /nologo /O2 /MT /EHsc /std:c++20 /W4 /WX /DNOMINMAX /DWIN32_LEAN_AND_MEAN tests\wheel_access_test.cpp /Fo:build\wheel_access_test.obj /Fe:build\wheel_access_test.exe
if errorlevel 1 goto failed
build\wheel_access_test.exe
if errorlevel 1 goto failed
cl /nologo /O2 /MT /EHsc /std:c++20 /W4 /WX /DNOMINMAX /DWIN32_LEAN_AND_MEAN src\vehicle_wheels.cpp /LD /Fo:build\vehicle_wheels.obj /Fe:mod\vehicle_wheels.dll /link /IMPLIB:build\vehicle_wheels.lib
if errorlevel 1 goto failed
echo Built mod\vehicle_wheels.dll. Runtime validation in the game is still required.
popd
exit /b 0
:failed
popd
exit /b 1
