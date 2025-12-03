# CTPL Extended Compilation Guide

This guide provides instructions for compiling and running CTPL Extended in different environments.

## Prerequisites

- C++17 or later compiler
- CMake 3.10 or later (optional, but recommended)

## Supported Compilers

- GCC 7.0+
- Clang 5.0+
- Visual Studio 2017+
- MinGW-w64 7.0+

## Compilation Methods

### Method 1: Using CMake (Recommended)

CMake is the recommended way to build CTPL Extended as it provides a cross-platform build system.

#### Linux/macOS

1. Open a terminal and navigate to the CTPL Extended directory
2. Create a build directory:
   ```bash
   mkdir -p build
   cd build
   ```
3. Generate build files:
   ```bash
   cmake ..
   ```
4. Compile all targets:
   ```bash
   make -j$(nproc)
   ```
5. Run the extended example:
   ```bash
   ./example_extended
   ```
6. Run the tests:
   ```bash
   ./test_extended
   ```

#### Windows

1. Open the Command Prompt or PowerShell and navigate to the CTPL Extended directory
2. Create a build directory:
   ```cmd
   mkdir build
   cd build
   ```
3. Generate build files:
   ```cmd
   cmake ..
   ```
4. Compile all targets:
   ```cmd
   msbuild CTPL_Extended_Example.sln /p:Configuration=Release
   ```
5. Run the extended example:
   ```cmd
   Release\example_extended.exe
   ```
6. Run the tests:
   ```cmd
   Release\test_extended.exe
   ```

### Method 2: Using Build Scripts

I have provided build scripts for both Linux/macOS and Windows to simplify the compilation process.

#### Linux/macOS

1. Open a terminal and navigate to the CTPL Extended directory
2. Make the build script executable:
   ```bash
   chmod +x build.sh
   ```
3. Run the build script:
   ```bash
   ./build.sh
   ```

#### Windows

1. Open the Command Prompt and navigate to the CTPL Extended directory
2. Run the build script:
   ```cmd
   build.bat
   ```

### Method 3: Direct Compilation

If you don't want to use CMake, you can compile the examples and tests directly using your compiler.

#### Linux/macOS (GCC/Clang)

1. Open a terminal and navigate to the CTPL Extended directory
2. Compile the extended example:
   ```bash
   g++ -std=c++17 -pthread example_extended.cpp -o example_extended
   ```
3. Compile the tests:
   ```bash
   g++ -std=c++17 -pthread test_extended.cpp -o test_extended
   ```
4. Run the extended example:
   ```bash
   ./example_extended
   ```
5. Run the tests:
   ```bash
   ./test_extended
   ```

#### Windows (MinGW-w64)

1. Open the MinGW-w64 Command Prompt and navigate to the CTPL Extended directory
2. Compile the extended example:
   ```cmd
   g++ -std=c++17 -pthread example_extended.cpp -o example_extended.exe
   ```
3. Compile the tests:
   ```cmd
   g++ -std=c++17 -pthread test_extended.cpp -o test_extended.exe
   ```
4. Run the extended example:
   ```cmd
   example_extended.exe
   ```
5. Run the tests:
   ```cmd
   test_extended.exe
   ```

#### Windows (Visual Studio)

1. Open the Visual Studio Developer Command Prompt and navigate to the CTPL Extended directory
2. Compile the extended example:
   ```cmd
   cl /std:c++17 /EHsc example_extended.cpp
   ```
3. Compile the tests:
   ```cmd
   cl /std:c++17 /EHsc test_extended.cpp
   ```
4. Run the extended example:
   ```cmd
   example_extended.exe
   ```
5. Run the tests:
   ```cmd
   test_extended.exe
   ```

## Troubleshooting

### CMake Not Found

If you get an error saying "cmake: command not found", you need to install CMake:

#### Linux (Debian/Ubuntu)
```bash
sudo apt-get install cmake
```

#### Linux (Fedora)
```bash
sudo dnf install cmake
```

#### macOS (Homebrew)
```bash
brew install cmake
```

#### Windows
Download and install CMake from the official website: https://cmake.org/download/

### Compiler Not Found

If you get an error saying "g++: command not found" or "cl: command not found", you need to install a C++ compiler:

#### Linux (Debian/Ubuntu)
```bash
sudo apt-get install g++
```

#### Linux (Fedora)
```bash
sudo dnf install g++
```

#### macOS
Install Xcode from the App Store, which includes Clang.

#### Windows
- Install MinGW-w64 from https://www.mingw-w64.org/
- Or install Visual Studio from https://visualstudio.microsoft.com/

### pthread Library Not Found

If you get an error about the pthread library, make sure you're linking with `-pthread` (GCC/Clang) or including the appropriate headers (Visual Studio).

## Integration into Your Project

To use CTPL Extended in your own project, simply include the `ctpl_extended.h` file in your code:

```cpp
#include <ctpl_extended.h>
```

Then compile your project with C++17 support and link with the pthread library (if using GCC/Clang).
