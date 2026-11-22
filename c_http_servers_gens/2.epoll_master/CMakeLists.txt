cmake_minimum_required(VERSION 3.10)
project(epoll_master C)
add_executable(epoll_master http_server.c)
set(CMAKE_BUILD_TYPE Debug)
target_compile_options(epoll_master PRIVATE -Wall -Wextra -Wpedantic)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

