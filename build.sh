#!/bin/bash

# Build script for CTPL Extended

# Create build directory
mkdir -p build
cd build

# Generate build files with CMake
cmake ..

# Compile all targets
make -j$(nproc)

# Run extended example
./example_extended

# Run tests
./test_extended
