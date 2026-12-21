# pickup

C++20 通用基础工具库：提供缓冲区、编解码、时间日期、字符串/数值工具，以及事件、线程池、队列、定时器等并发辅助组件。

库本身**不向标准输出/错误流写日志**，不依赖任何第三方库（`ProtoBufConfig` 为可选扩展，默认不安装）。

## 模块与分层

| 层级 | 模块 | 说明 |
|------|------|------|
| 基础工具层 | `pickup/utils` | `StringUtils`、`LexicalCast`、`Print`、`Flags`、`Factory`、`Observer`、`ScopeGuard`、`Result`/`SuccessResult`、`Lazy`、`DynamicLibrary`、`FileUtils`、`ByteSwap`、`Endian`、`BitOperator`、`platform.h` |
| 基础工具层 | `pickup/buffer` | `ByteBuffer`、`CircularBuffer` |
| 基础工具层 | `pickup/codec` | `base64`、`hex`、`url`（严格/宽松两档语义） |
| 基础工具层 | `pickup/time` | `Timestamp`、`Timespan`、`Time`（无时区挂钟值类型）、`UtcTime`/`LocalTime`（独立值类型）、`Timezone`、`StopWatch` |
| 基础工具层 | `pickup/config`、`pickup/math` | `INIReader`、角度换算与数值工具 |
| 并发辅助层 | `pickup/thread`、`pickup/timer` | `Thread`、`ThreadPool`、`Event`、`Semaphore`、`CounterLatch`、`SPSCQueue`、`MPSCQueue`、`CircularQueue`、`Channel`、`Timer` |
| 可选扩展层 | `pickup/application`、`pickup/plugin`、`pickup/config/ProtoBufConfig.hpp` | `Application`/`Component`/`SignalHandler`、`PluginManager`、`ProtoBufConfig`。这些模块具有进程级副作用或额外依赖，按需选用：`SignalHandler` 会安装/恢复进程信号处理器；`ProtoBufConfig` 需要 Protobuf 且默认不安装 |

## 环境要求

- 支持 C++20 的编译器（GCC、Clang、MSVC 2022）
- CMake >= 3.15
- 平台：Linux（链接 `Threads::Threads` 与 `${CMAKE_DL_LIBS}`）、Windows（额外链接 `winmm`）、macOS
- 集成测试可选 GoogleTest 1.15.2（优先使用已安装的 GTest，未找到且 `PICKUP_ALLOW_GTEST_DOWNLOAD=ON` 时通过 FetchContent 下载）

## 构建与测试

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DPICKUP_BUILD_TESTS=ON \
  -DPICKUP_BUILD_EXAMPLES=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure --timeout 120
```

### 构建选项

| 选项 | 默认 | 说明 |
|------|------|------|
| `PICKUP_BUILD_STATIC` | `ON` | `ON` 构建静态库；`OFF` 构建共享库（Windows 下自动导出/导入 `PICKUP_API` 标注的符号） |
| `PICKUP_BUILD_TESTS` | `OFF` | 构建单元测试（`pickup_test`） |
| `PICKUP_BUILD_EXAMPLES` | `OFF` | 构建 `examples/` 示例 |
| `PICKUP_ENABLE_WARNINGS` | `ON` | 启用 `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion` 或 MSVC `/W4` |
| `PICKUP_ENABLE_PROTOBUF` | `OFF` | 安装并启用 `ProtoBufConfig.hpp`，需要系统提供 Protobuf（`find_dependency(Protobuf)` 会写入包配置） |
| `PICKUP_ENABLE_SANITIZERS` | `OFF` | 以 ASan + UBSan 编译库与测试（仅 GCC/Clang） |
| `PICKUP_ENABLE_TSAN` | `OFF` | 以 ThreadSanitizer 编译库与测试（仅 GCC/Clang，与上一项互斥） |
| `PICKUP_ALLOW_GTEST_DOWNLOAD` | `ON` | 未找到系统 GTest 时允许通过 FetchContent 下载 googletest |

## 接入方式

### 1. 安装后通过 `find_package` 使用（推荐）

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DPICKUP_BUILD_STATIC=ON
cmake --build build --parallel
cmake --install build --prefix /path/to/prefix
```

```cmake
find_package(pickup CONFIG REQUIRED)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE pickup::pickup)
```

安装布局：

- 头文件：`<prefix>/include/pickup/...`（`ProtoBufConfig.hpp` 仅在 `PICKUP_ENABLE_PROTOBUF=ON` 时安装）
- 库文件：`<prefix>/lib`（Windows 共享库 DLL 位于 `<prefix>/bin`，使用方需将其加入 `PATH` 或复制到可执行文件旁）
- CMake 包：`<prefix>/lib/cmake/pickup/pickupConfig.cmake`、`pickupConfigVersion.cmake`、`pickupTargets.cmake`
- 文档：`<prefix>/share/doc/pickup/README.md`、`CHANGELOG.md`、`LICENSE`、`api-contracts.md`、`versioning.md`

导入目标 `pickup::pickup` 自动传播：C++20 要求、头文件目录、`Threads::Threads` 与动态库加载库（`${CMAKE_DL_LIBS}`），并在 `pickupConfig.cmake` 中通过 `find_dependency(Threads)`（以及启用时的 `find_dependency(Protobuf)`）补齐依赖。

### 2. 通过 `add_subdirectory` 使用

```cmake
set(PICKUP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PICKUP_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/pickup)

target_link_libraries(my_app PRIVATE pickup::pickup)
```

`cmake/consumer/` 下提供了可独立配置的最小使用方示例，同时支持上述两种接入方式（见 CI 的安装后消费验证）。注意：在 `add_subdirectory` 模式下，`project()` 会创建构建目标，建议设置 `EXCLUDE_FROM_ALL` 或只链接所需目标。

## 共享库与导出宏

- 构建共享库（`PICKUP_BUILD_STATIC=OFF`）时，CMake 为目标定义 `PICKUP_EXPORT_API`（构建侧）并经 `INTERFACE` 传播 `PICKUP_IMPORT_API`（使用侧）。
- `include/pickup/utils/platform.h` 将其映射为 `PICKUP_API`：Windows 为 `__declspec(dllexport/dllimport)`，GCC/Clang 为 `__attribute__((visibility("default")))`，静态库构建下为空。
- 公开的非模板类与自由函数已标注 `PICKUP_API`（模板/纯头文件类无需导出）。第三方插件动态库使用 `PICKUP_PLUGIN_EXPORT` / `PICKUP_REGISTER_PLUGIN` 宏导出工厂符号。
- MSVC 下导出类包含标准库成员会触发 C4251；使用方须与库使用相同的工具链和运行库配置。

## 版本与兼容性

当前稳定版本：**1.0.0**（tag `v1.0.0`）。版本号遵循 [SemVer 2.0.0](https://semver.org/lang/zh-CN/)，定义在根 `CMakeLists.txt` 的 `project(pickup VERSION ...)`；CMake 包配置按 `SameMajorVersion` 校验请求版本。

- 兼容策略、废弃流程、ABI 说明与发布步骤见 [docs/versioning.md](docs/versioning.md)。
- 各版本变更记录见 [CHANGELOG.md](CHANGELOG.md)。
- 递增 `MAJOR`：公开接口/行为不兼容变更、提升工具链基线、移除已废弃的兼容别名（当前 `PLUGIN_EXPORT` 等无前缀宏计划在 `2.0.0` 移除）。
- 递增 `MINOR`：向后兼容的新增接口、模块与构建选项；递增 `PATCH`：向后兼容的问题修复。
- 版本承诺针对源码级兼容；共享库不承诺跨版本 ABI 兼容，升级后请使用同一版本重新编译链接。

## 文档

- 接口契约与约定（错误处理、日志、宏前缀、关闭语义、编码/时间接口）：[docs/api-contracts.md](docs/api-contracts.md)
- 版本号规则、兼容策略、废弃流程与发布步骤：[docs/versioning.md](docs/versioning.md)
- 版本变更记录：[CHANGELOG.md](CHANGELOG.md)
- 代码审查问题修复计划（本地维护，不纳入版本控制）：`docs/review-fix-plan.md`

## License

[MIT](LICENSE)
