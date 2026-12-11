@echo off
rem Configure and build the browser (WebAssembly) version.
rem Needs Emscripten 3.1.56 (emsdk) and the Qt 6.8.3 wasm_singlethread kit.
rem Tools live in .tools\ next to this script (not committed; see .gitignore).
set "EMSDK=%~dp0.tools\emsdk"
set "QT_WASM=%~dp0.tools\Qt\6.8.3\wasm_singlethread"
set "QT_HOST=%~dp0.tools\Qt\6.8.3\msvc2022_64"
set "VS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
set "CMAKE_BIN=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"
set "NINJA_BIN=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja"
call "%EMSDK%\emsdk_env.bat" >nul
set "PATH=%CMAKE_BIN%;%NINJA_BIN%;%PATH%"
call "%QT_WASM%\bin\qt-cmake.bat" -S . -B build\web -G Ninja -DQT_ROOT_PATH="%QT_WASM%" -DQT_HOST_PATH="%QT_HOST%" -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b 1
"%CMAKE_BIN%\cmake.exe" --build build\web
if errorlevel 1 exit /b 1
echo BUILD OK
