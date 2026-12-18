cmake_minimum_required(VERSION 3.16)
project(mouse VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

add_executable(mouse src/main.cpp)
target_include_directories(mouse PRIVATE include)
target_link_libraries(mouse PRIVATE Threads::Threads)

add_executable(test_mouse tests/test_mouse.cpp)
target_include_directories(test_mouse PRIVATE include)
target_link_libraries(test_mouse PRIVATE Threads::Threads)

if(WIN32)
    target_link_libraries(mouse PRIVATE ws2_32)
    target_link_libraries(test_mouse PRIVATE ws2_32)
endif()

if(MSVC)
    target_compile_options(mouse PRIVATE /O2 /W4)
    target_compile_options(test_mouse PRIVATE /O2 /W4)
else()
    target_compile_options(mouse PRIVATE -O3 -mpopcnt -Wall -Wextra)
    target_compile_options(test_mouse PRIVATE -O3 -mpopcnt -Wall -Wextra)
endif()

enable_testing()
add_test(NAME mouse_suite COMMAND test_mouse)
