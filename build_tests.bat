@echo off
rem Configure, build and run the rules tests with MSVC + Ninja (BuildTools bundled CMake). No Qt needed.
rem Release, so the perft tests run to depth 3. The app and its tests share CMakeLists.txt.
set "VS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
set "CMAKE_BIN=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"
set "NINJA=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0"
"%CMAKE_BIN%\cmake.exe" -S . -B build\tests -G Ninja -DCMAKE_MAKE_PROGRAM="%NINJA%" -DCMAKE_BUILD_TYPE=Release -DCHESS3D_BUILD_APP=OFF
if errorlevel 1 exit /b 1
"%CMAKE_BIN%\cmake.exe" --build build\tests
if errorlevel 1 exit /b 1
"%CMAKE_BIN%\ctest.exe" --test-dir build\tests --output-on-failure
if errorlevel 1 exit /b 1
echo TESTS OK
