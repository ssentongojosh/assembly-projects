cmake_minimum_required(VERSION 3.10)
project(io_uring C)
add_executable(io_uring http_server.c)
set(CMAKE_BUILD_TYPE Debug)
target_compile_options(io_uring PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(io_uring uring)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

