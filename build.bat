@echo off

REM Build script for CTPL Extended (Windows)

REM Create build directory
if not exist build mkdir build
cd build

REM Generate build files with CMake
cmake ..

REM Compile all targets
msbuild CTPL_Extended_Example.sln /p:Configuration=Release

REM Run extended example
Release\example_extended.exe

REM Run tests
Release\test_extended.exe
