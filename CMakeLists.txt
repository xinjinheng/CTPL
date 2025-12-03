cmake_minimum_required(VERSION 3.10)
project(CTPL_Enhanced)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 查找Boost库
find_package(Boost REQUIRED COMPONENTS lockfree)

# 包含头文件目录
include_directories(${Boost_INCLUDE_DIRS})

# 创建示例可执行文件
add_executable(example_enhanced example_enhanced.cpp)

# 链接Boost库
target_link_libraries(example_enhanced ${Boost_LIBRARIES})

# 如果是Windows系统，需要链接pthread库吗？
if(WIN32)
    # Windows系统不需要额外链接pthread
else()
    # 其他系统需要链接pthread
    target_link_libraries(example_enhanced pthread)
endif()