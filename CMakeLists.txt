cmake_minimum_required(VERSION 3.15)

project(pickup
    VERSION 1.0.0
    DESCRIPTION "C++ utility library"
    LANGUAGES CXX
)

# Generate compile_commands.json for IDE/tools
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# 保持严格标准（不启用 gnu 扩展）；C++ 标准版本由库目标的 PUBLIC 编译特性传播
set(CMAKE_CXX_EXTENSIONS OFF)

# ============================================================
# Options
# ============================================================

option(PICKUP_BUILD_STATIC "Build static library (OFF for shared)" ON)
option(PICKUP_BUILD_TESTS "Build unit tests" OFF)
option(PICKUP_BUILD_EXAMPLES "Build examples" OFF)
option(PICKUP_ENABLE_WARNINGS "Enable compiler warnings" ON)
option(PICKUP_ENABLE_PROTOBUF "Install ProtoBufConfig.hpp support (requires Protobuf)" OFF)
option(PICKUP_ENABLE_SANITIZERS "Build with ASan + UBSan (GCC/Clang only)" OFF)
option(PICKUP_ENABLE_TSAN "Build with ThreadSanitizer (GCC/Clang only)" OFF)
option(PICKUP_ALLOW_GTEST_DOWNLOAD
    "Download GoogleTest via FetchContent when no installed GTest is found" ON)

if(PICKUP_ENABLE_SANITIZERS AND PICKUP_ENABLE_TSAN)
    message(FATAL_ERROR "PICKUP_ENABLE_SANITIZERS and PICKUP_ENABLE_TSAN are mutually exclusive")
endif()

if(PICKUP_ENABLE_SANITIZERS OR PICKUP_ENABLE_TSAN)
    if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        message(FATAL_ERROR
            "Sanitizers require GCC or Clang (current compiler: ${CMAKE_CXX_COMPILER_ID})")
    endif()
    if(PICKUP_ENABLE_TSAN)
        set(PICKUP_SANITIZER_FLAGS -fsanitize=thread -fno-omit-frame-pointer)
    else()
        set(PICKUP_SANITIZER_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer)
    endif()
endif()

find_package(Threads REQUIRED)

# ============================================================
# Sources
# ============================================================

set(PICKUP_SOURCES
    src/application/Application.cpp
    src/application/Component.cpp
    src/application/SignalHandler.cpp
    src/codec/base64.cpp
    src/codec/hex.cpp
    src/codec/url.cpp
    src/math/angles.cpp
    src/plugin/PluginManager.cpp
    src/thread/Event.cpp
    src/thread/Thread.cpp
    src/thread/ThreadPool.cpp
    src/time/Time.cpp
    src/time/Timespan.cpp
    src/time/Timestamp.cpp
    src/time/Timezone.cpp
    src/timer/Timer.cpp
    src/buffer/ByteBuffer.cpp
    src/buffer/CircularBuffer.cpp
    src/config/INIReader.cpp
    src/utils/DynamicLibrary.cpp
    src/utils/FileUtils.cpp
    src/utils/Observer.cpp
    src/utils/StringUtils.cpp
)

# ============================================================
# Library Target
# ============================================================

if(PICKUP_BUILD_STATIC)
    add_library(${PROJECT_NAME} STATIC ${PICKUP_SOURCES})
else()
    add_library(${PROJECT_NAME} SHARED ${PICKUP_SOURCES})
    # 共享库构建：内部编译时导出 PICKUP_API，使用方编译时导入 PICKUP_API
    target_compile_definitions(${PROJECT_NAME}
        PRIVATE PICKUP_EXPORT_API
        INTERFACE PICKUP_IMPORT_API
    )
endif()

# Create alias for use in subdirectories and by consumers
add_library(${PROJECT_NAME}::${PROJECT_NAME} ALIAS ${PROJECT_NAME})

# C++20 要求随目标传播给测试、示例与下游使用方
target_compile_features(${PROJECT_NAME} PUBLIC cxx_std_20)

target_include_directories(${PROJECT_NAME}
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

# 线程库与动态库 API 依赖属于接口依赖，静态库使用方同样需要链接
target_link_libraries(${PROJECT_NAME} PUBLIC Threads::Threads)
if(CMAKE_DL_LIBS)
    target_link_libraries(${PROJECT_NAME} PUBLIC $<LINK_ONLY:${CMAKE_DL_LIBS}>)
endif()

if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE winmm)
endif()

if(PICKUP_ENABLE_PROTOBUF)
    find_package(Protobuf REQUIRED)
    target_link_libraries(${PROJECT_NAME} PUBLIC protobuf::libprotobuf)
endif()

if(PICKUP_SANITIZER_FLAGS)
    target_compile_options(${PROJECT_NAME} PRIVATE ${PICKUP_SANITIZER_FLAGS})
    if(NOT PICKUP_BUILD_STATIC)
        target_link_options(${PROJECT_NAME} PRIVATE ${PICKUP_SANITIZER_FLAGS})
    endif()
endif()

# ============================================================
# Compiler Warnings
# ============================================================

if(MSVC)
    # 强制 MSVC 以 UTF-8 编码读写源文件，避免中文注释被 GBK 误解析导致语法错误
    target_compile_options(${PROJECT_NAME} PUBLIC /utf-8)
    if(NOT PICKUP_BUILD_STATIC)
        # C4251：导出类含 std:: 成员；使用方须与库使用同一工具链/运行库，
        # 该警告在此设计下是预期噪音
        target_compile_options(${PROJECT_NAME} PRIVATE /wd4251)
    endif()
endif()

if(PICKUP_ENABLE_WARNINGS)
    if(MSVC)
        target_compile_options(${PROJECT_NAME} PRIVATE /W4)
    else()
        target_compile_options(${PROJECT_NAME} PRIVATE
            -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion
        )
    endif()
endif()

# ============================================================
# Subdirectories
# ============================================================

if(PICKUP_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(PICKUP_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# ============================================================
# Install
# ============================================================

include(GNUInstallDirs)

install(TARGETS ${PROJECT_NAME}
    EXPORT ${PROJECT_NAME}Targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(PICKUP_ENABLE_PROTOBUF)
    install(DIRECTORY include/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
        PATTERN ".gitkeep" EXCLUDE
    )
else()
    # 未启用 Protobuf 时不安装需要额外第三方依赖的头文件
    install(DIRECTORY include/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
        PATTERN ".gitkeep" EXCLUDE
        PATTERN "ProtoBufConfig.hpp" EXCLUDE
    )
endif()

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE)
    install(FILES
        ${CMAKE_CURRENT_SOURCE_DIR}/README.md
        ${CMAKE_CURRENT_SOURCE_DIR}/CHANGELOG.md
        ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE
        ${CMAKE_CURRENT_SOURCE_DIR}/docs/api-contracts.md
        ${CMAKE_CURRENT_SOURCE_DIR}/docs/versioning.md
        DESTINATION ${CMAKE_INSTALL_DOCDIR}
    )
endif()

install(EXPORT ${PROJECT_NAME}Targets
    FILE ${PROJECT_NAME}Targets.cmake
    NAMESPACE ${PROJECT_NAME}::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}
)

# Generate and install package config files
include(CMakePackageConfigHelpers)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/${PROJECT_NAME}Config.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}
)

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}
)
