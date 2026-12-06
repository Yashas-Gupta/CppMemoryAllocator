cmake_minimum_required(VERSION 3.16)

project(MemoryAllocator LANGUAGES CXX)

# C++ standard configuration
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Allocator library
add_library(allocator STATIC
    src/BumpAllocator.cpp
)

target_include_directories(allocator PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Test executable
add_executable(allocator_tests
    tests/allocator_tests.cpp
)

# Link the allocator library with the tests
target_link_libraries(allocator_tests PRIVATE allocator)

# Compiler warnings
target_compile_options(allocator PRIVATE
    -Wall -Wextra -Wpedantic
)

target_compile_options(allocator_tests PRIVATE
    -Wall -Wextra -Wpedantic -UNDEBUG
)

# Register tests with CTest
enable_testing()

add_test(NAME AllocatorTests COMMAND allocator_tests)