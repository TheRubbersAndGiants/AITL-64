
cmake_minimum_required(VERSION 3.16)
project(AITL64 VERSION 5.0.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(aitl64 SHARED src/aitl64_core.cpp)
target_include_directories(aitl64 PUBLIC include)

add_executable(aitl64_tests tests/test_suite.cpp)
target_link_libraries(aitl64_tests PRIVATE aitl64)

if(APPLE)
    target_compile_options(aitl64 PRIVATE -O3 -mcpu=native)
    target_link_libraries(aitl64 PRIVATE "-framework Accelerate")
else()
    target_compile_options(aitl64 PRIVATE -O3 -march=native -pthread)
    target_link_libraries(aitl64 PRIVATE pthread rt)
endif()

enable_testing()
add_test(NAME AITL64_CoreTests COMMAND aitl64_tests)

