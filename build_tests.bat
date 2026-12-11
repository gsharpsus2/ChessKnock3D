@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if not exist build mkdir build
cl /nologo /std:c++20 /EHsc /W4 /utf-8 /Isrc /Fobuild\ /Fe:build\board_tests.exe src\board.cpp tests\board_tests.cpp
if errorlevel 1 exit /b 1
build\board_tests.exe
