cmake_minimum_required(VERSION 3.10)
project(CTPL_Extended_Example)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Include directories
include_directories(${CMAKE_CURRENT_SOURCE_DIR})

# Example executable
execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${CMAKE_CURRENT_SOURCE_DIR}/ctpl_extended.h
    ${CMAKE_CURRENT_BINARY_DIR}/ctpl_extended.h
)

add_executable(example_extended example_extended.cpp)

# Link against pthread on Unix-like systems
if(UNIX)
    target_link_libraries(example_extended pthread)
endif()

# Original example executable
add_executable(example example.cpp)

if(UNIX)
    target_link_libraries(example pthread)
endif()

# Test executable
add_executable(test_extended test_extended.cpp)

if(UNIX)
    target_link_libraries(test_extended pthread)
endif()
