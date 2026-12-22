# ============================================================
# Unit Tests
# ============================================================

# 优先使用系统/已安装的 GoogleTest，未找到时按选项决定是否联网下载
find_package(GTest QUIET)

if(NOT TARGET GTest::gtest AND NOT TARGET GTest::GTest)
    if(PICKUP_ALLOW_GTEST_DOWNLOAD)
        include(FetchContent)

        FetchContent_Declare(
            googletest
            GIT_REPOSITORY https://github.com/google/googletest.git
            GIT_TAG        v1.15.2
            GIT_SHALLOW    TRUE
        )

        # 防止 GTest 覆盖父项目的编译器/链接器设置（Windows 必须）
        set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
        # 禁止 GoogleTest 自带的 install 规则，避免污染 pickup 的安装前缀
        set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
        FetchContent_MakeAvailable(googletest)
    else()
        message(FATAL_ERROR
            "GoogleTest not found. Install GTest or configure with "
            "-DPICKUP_ALLOW_GTEST_DOWNLOAD=ON.")
    endif()
endif()

if(TARGET GTest::gtest)
    set(PICKUP_GTEST_LIBS GTest::gtest GTest::gtest_main)
elseif(TARGET GTest::GTest)
    # 旧版 FindGTest 导入目标
    set(PICKUP_GTEST_LIBS GTest::GTest GTest::Main)
else()
    message(FATAL_ERROR "GoogleTest targets not found")
endif()

set(TEST_SOURCES
    anglesTest.cpp
    base64Test.cpp
    BitOperatorTest.cpp
    ByteBufferTest.cpp
    ChannelTest.cpp
    CircularBufferTest.cpp
    CircularQueueTest.cpp
    CounterLatchTest.cpp
    DynamicLibraryTest.cpp
    EndianTest.cpp
    EventTest.cpp
    FactoryTest.cpp
    FlagsTest.cpp
    FileUtilsTest.cpp
    hexTest.cpp
    INIReaderTest.cpp
    LazyTest.cpp
    LexicalCastTest.cpp
    MPSCQueueTest.cpp
    numericTest.cpp
    ObserverTest.cpp
    PluginManagerTest.cpp
    ReviewFixTest.cpp
    SPSCQueueTest.cpp
    ScopeGuardTest.cpp
    SemaphoreTest.cpp
    StopWatchTest.cpp
    StringUtilsTest.cpp
    ThreadPoolTest.cpp
    ThreadTest.cpp
    TimeTest.cpp
    TimestampTest.cpp
    TimespanTest.cpp
    TimezoneTest.cpp
    TimerTest.cpp
    urlTest.cpp
    UtilsCompileTest.cpp
)

add_executable(${PROJECT_NAME}_test ${TEST_SOURCES})

target_link_libraries(${PROJECT_NAME}_test
    PRIVATE
        ${PROJECT_NAME}::${PROJECT_NAME}
        ${PICKUP_GTEST_LIBS}
        Threads::Threads
)

if(PICKUP_SANITIZER_FLAGS)
    target_compile_options(${PROJECT_NAME}_test PRIVATE ${PICKUP_SANITIZER_FLAGS})
    target_link_options(${PROJECT_NAME}_test PRIVATE ${PICKUP_SANITIZER_FLAGS})
endif()

# Windows 共享库构建时把 DLL 复制到测试可执行文件旁，便于直接运行/ctest
if(WIN32 AND NOT PICKUP_BUILD_STATIC)
    add_custom_command(TARGET ${PROJECT_NAME}_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:${PROJECT_NAME}>
            $<TARGET_FILE_DIR:${PROJECT_NAME}_test>
    )
endif()

# Register tests with CTest
include(GoogleTest)
gtest_discover_tests(${PROJECT_NAME}_test
    DISCOVERY_TIMEOUT 30
    PROPERTIES TIMEOUT 60
)
