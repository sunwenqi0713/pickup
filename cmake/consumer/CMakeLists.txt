cmake_minimum_required(VERSION 3.15)

project(pickup_consumer LANGUAGES CXX)

# 默认通过 find_package 消费已安装的 pickup；
# 传 -DPICKUP_CONSUME_SUBDIRECTORY=ON -DPICKUP_SOURCE_DIR=<path> 测试 add_subdirectory 消费
option(PICKUP_CONSUME_SUBDIRECTORY "Consume pickup via add_subdirectory" OFF)
set(PICKUP_SOURCE_DIR "" CACHE PATH "Path to pickup source tree (add_subdirectory mode)")

if(PICKUP_CONSUME_SUBDIRECTORY)
    if(NOT PICKUP_SOURCE_DIR)
        message(FATAL_ERROR "PICKUP_SOURCE_DIR is required when PICKUP_CONSUME_SUBDIRECTORY=ON")
    endif()
    set(PICKUP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(PICKUP_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    add_subdirectory("${PICKUP_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/pickup")
else()
    find_package(pickup CONFIG REQUIRED)
endif()

add_executable(pickup_consumer main.cpp)
target_link_libraries(pickup_consumer PRIVATE pickup::pickup)

enable_testing()
add_test(NAME pickup_consumer COMMAND pickup_consumer)
