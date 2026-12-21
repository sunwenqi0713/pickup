set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)

# 交叉编译时 try_compile 生成的测试可执行文件无法在宿主机运行，
# 使用静态库检查即可完成编译器/依赖探测
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
