cmake_minimum_required(VERSION 3.10)
project(baseline_basic C)
add_executable(baseline_basic http_server.c)
set(CMAKE_BUILD_TYPE Debug)
target_compile_options(baseline_basic PRIVATE -Wall -Wextra -Wpedantic)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

