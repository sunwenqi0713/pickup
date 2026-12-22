# Changelog

本文件记录 pickup 各版本的公开变更。格式参考 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)，版本号遵循 [SemVer 2.0.0](https://semver.org/lang/zh-CN/)，兼容策略与发布流程见 [docs/versioning.md](docs/versioning.md)。

## [Unreleased]

### Changed

- **`Timer` 时长参数类型收窄（源兼容性变更）**：调度接口的 `delay`/`period` 仅接受非 `bool`、宽度不超过 64 位的整型 `Rep` 与标准时长单位（`nano`/`micro`/`milli`/`seconds`/`minutes`/`hours`）；浮点 `Rep` 或自定义 `Period` 在编译期由 `static_assert` 拒绝。
- **时长转纳秒实现简化**：内部 `tryToNanoseconds` 改为受支持单位的编译期系数表与乘法前溢出检查，移除 128 位乘除与浮点分支；溢出返回 `false`、不修改输出、Timer 抛 `std::invalid_argument` 的行为不变。

## [1.0.0] - 2026-12-21

首个稳定版本。确定库的分层边界与公共接口契约，集中修复了插件、缓冲区、并发组件与时间/编码解析中的内存安全和语义缺陷，并补齐工程化构建与文档。最低要求 C++20 与 CMake 3.15。

### Added

- 文档：`README.md` 分层定位与接入说明、`docs/api-contracts.md` 接口契约、`docs/versioning.md` 版本策略、`CHANGELOG.md`、`LICENSE`（MIT）。
- 编解码严格接口：`base64::decodeStrict()`、`url::decodeStrict()`、`url::formEncode()` / `url::formDecode()`；`hex::decodeWithSeparator()` 规则文档化。
- 时间解析：`Time::tryFromISO8601()`，用于区分解析失败与合法 epoch。
- 并发辅助：`Channel<T>` 有界容量构造与带超时的发送 `send(value, timeoutMs)`、`trySend()`；`CounterLatch` 多等待者完成态；关闭后允许排空剩余数据。
- 诊断：`PluginManager::setErrorCallback()`，库不再向标准流输出；`Timer::setExceptionHandler()` 任务异常处理器。
- 构建选项：`PICKUP_ENABLE_PROTOBUF`（默认关闭且默认不安装 `ProtoBufConfig.hpp`）、`PICKUP_ENABLE_SANITIZERS`、`PICKUP_ENABLE_TSAN`、`PICKUP_ALLOW_GTEST_DOWNLOAD`。
- 共享库导出：公开类与自由函数统一标注 `PICKUP_API`，由 CMake 按静态/共享构建定义导出/导入宏。
- 工程化：安装包导出依赖 `find_dependency(Threads)` 与可选 `Protobuf`；`cmake/consumer/` 最小使用方工程；`cmake/toolchains/aarch64-linux-gnu.cmake`；GitHub Actions CI（Linux GCC/Clang、Windows MSVC 静态/共享、Sanitizer、交叉编译、安装后消费验证）。
- 测试：`tests/UtilsCompileTest.cpp` 对公开头做独立编译与常用模板实例化校验，并覆盖本轮所有修复场景。

### Changed

- **错误处理约定**：统一 `optional` / `bool` / 返回值查询 / 异常 / `std::terminate` 的适用边界，详见 `docs/api-contracts.md`。
- **宏命名**：公开宏统一为 `PICKUP_` 前缀（`PICKUP_SCOPE_GUARD`、`PICKUP_NAMED_SCOPE_GUARD`、`PICKUP_PLUGIN_EXPORT`、`PICKUP_REGISTER_PLUGIN` 等）。
- **日志**：`Factory`、`FileUtils`、`PluginManager` 移除标准流输出。
- **`SuccessResult<T>`**：改为独立值类型，不再继承 `Result<bool, T>`，消除「有值即成功」与基类布尔成功语义的冲突。
- **`LexicalCast`**：字符串源统一归一化处理（支持字符串字面量）；浮点解析先拷贝再交给 `strtof`/`strtod`；拒绝空串、前后空白、部分解析及 `nan`/`inf`。
- **`Print` / `numeric`**：`toString`、`EqualZero` 重载拆分为互斥约束，消除 `toString(1)`、`EqualZero(0.0f)` 等调用歧义。
- **`Flags`**：构造、逻辑与比较运算支持 `constexpr`。
- **`INIReader`**：数值读取要求整串被消费，仅接受十进制或 `0x` 十六进制整数，浮点拒绝十六进制与非有限值，失败回退默认值。
- **codec**：`base64::decode` 仍为宽松前缀解码，协议解析应使用 `decodeStrict`；`url::encode` 改为 RFC 3986（空格编码为 `%20`，`+` 编码为 `%2B`），`url::decode` 不再将 `+` 视作空格，表单语义由 `formEncode` / `formDecode` 提供。
- **时间**：`Time` 收敛为无时区语义的挂钟字段值类型；`UtcTime` / `LocalTime` 改为互不继承的独立值类型，各自表示唯一绝对时刻（字段分别按 UTC / 本地时区分解），偏移算术保持原类型并按绝对时刻平移，`LocalTime::utcOffset()` 返回本地偏移，`UtcTime` / `LocalTime` 的 `utcstamp()` / `localstamp()` 均返回该绝对时刻；跨类型换算与 `Time` 字段沿用均为显式构造。`Time` 构造按月份/闰年校验日期；`Time::fromISO8601` 改为严格完整解析（支持 1–9 位小数秒、`Z`/`±HH`/`±HHMM`/`±HH:MM` 偏移，失败仍返回 epoch，推荐改用 `tryFromISO8601`）；`utcstamp()` / `localstamp()` 溢出抛 `std::overflow_error`；`Timezone` 从系统时区信息读取名称、标准偏移与夏令时偏移。
- **`CounterLatch`**：首个等待者返回不再篡改计数，全部等待者均可返回；完成后 `countUp()` 返回 `false`。
- **`Lazy`**：`getIfCreated()` 改为按值返回 `std::optional<T>`。
- **`Observable`**：`changed_` 读写持锁；通知采用观察者快照并在锁外逐个回调，单个回调异常不阻断其余观察者，全部通知后重抛首个异常。
- **`CircularQueue<T>`**：容量为 0 时构造抛 `std::invalid_argument`；关闭后仍可取出剩余元素。
- **`Thread`**：工作线程按值持有线程名与回调，不再捕获 `Thread` 对象指针；析构时仍 `joinable()` 触发 `std::terminate()`（与 `std::thread` 一致）。
- **`Event`**：`wait` 区分 `TIMEOUT_INFINITE` 无限等待、`TIMEOUT_IMMEDIATE` 立即检查与有限超时；其他负数超时抛 `std::invalid_argument`；`reset()` 持锁。
- **`ThreadPool`**：统一互斥量保护生命周期与任务队列；`stop()` 丢弃未执行任务、支持停止后重新启动；工作线程内调用 `stop()` 抛 `std::logic_error`；任务异常被捕获并通过 `future` 传递。
- **`Timer`**：内部状态与工作线程收敛为共享 `Impl`，工作线程不再捕获 `Timer` 对象，支持在任务内安全销毁 `Timer`（当前任务返回后工作线程自行退出）；非法延迟、零/负重复周期、空任务统一抛 `std::invalid_argument`（Debug/Release 一致）；时间点溢出检查并钳制续排；执行前判空；移除 `protected` 虚钩子 `executeTask()`/`onException()`，`Timer` 不再是可继承基类，异常处理改用 `setExceptionHandler()`。
- **`PluginManager`**：`loadPlugin` 重名检查后再入索引；动态库所有权绑定到插件删除器，保证先析构插件再卸载动态库；`initializePlugins()` 幂等，`destroyAll()` 按注册逆序调用 `shutdown()`。
- **`SignalHandler` / `Application`**：`SignalHandler` 析构恢复安装前的信号处理器，回调注册/注销返回令牌并加锁；`Application` 构造注册退出回调、析构注销；`checkSignals()` 明确仅限普通线程调用，`quit()` 不再宣称异步信号安全。
- **CMake**：移除全局 `CMAKE_CXX_STANDARD`，改为 `target_compile_features(pickup PUBLIC cxx_std_20)`；`Threads::Threads` 作为 `PUBLIC` 依赖，Linux 以 `$<LINK_ONLY:${CMAKE_DL_LIBS}>` 传播动态库加载库；测试优先 `find_package(GTest)`；CTest 默认单用例 60 秒超时；示例统一链接 `pickup::pickup`。
- **测试**：`TimerTest` 负延迟用例改为明确断言异常；`TimezoneTest` 去除宿主机时区名称假设；`SPSCQueueTest` 按新容量语义重写并修正生产/消费并发写法；`MPSCQueueTest` 最小容量调整为 2。

### Fixed

- **插件管理**：修复重复注册或加载后索引中写入空名称导致的空指针崩溃；修复管理器先于插件外部句柄释放时在已卸载库上析构插件的风险。
- **`ByteBuffer`**：修复自追加/自 `set` 触发重分配后读取已释放内存；分配失败保持原缓冲区不变并抛 `std::bad_alloc`；补齐尺寸与容量溢出检查；`const` 对象不再通过 `data()`/`operator[]` 等暴露可写指针。
- **`CircularBuffer`**：改用 RAII 存储，禁止拷贝、支持移动，消除自定义析构与隐式拷贝导致的重复释放；修复未分配时 `available()` 下溢；`deallocate()` 重置读写位置。
- **`SPSCQueue` / `MPSCQueue`**：修正满判定以恢复完整容量语义（SPSC 最小容量 1，MPSC 最小容量 2）；修复 MPSC 容量 1 时第二次入队误成功与出队永久失败；MPSC 构造异常不再遗留永久空洞；支持超对齐元素类型；`size()` 不再无符号下溢。
- **`Thread`**：修复线程启动后立即可安全销毁 `Thread` 对象的问题（消除对象销毁后的 use-after-free）。
- **`ThreadPool`**：修复 `waitForAllDone()` 丢失唤醒；修复 `push_back` 抛异常时 `pendingCount_` 不一致；修复停止后仍执行队列残留任务；修复启动/停止并发访问 `threads_` 的竞争。
- **`Event`**：修复负值超时（除 `TIMEOUT_INFINITE`）被当作 `-1ms` 立即返回 `false` 的问题。
- **`Time` / `Timezone`**：修复继承体系导致的切片问题（`Time t = localTime` 丢失时区语义）、`LocalTime` 偏移算术结果退化为 `Time`、`LocalTime::chrono()` 未按真实绝对时刻换算、`UtcTime`/`LocalTime` 自 `Time` 隐式按字段照搬等问题；修复 `±HHMM` 偏移解析只取小时或错误的偏移值；修复 `2024-02-31` 等非法日期被归一化为合法日期；修复 POSIX 下时区名称读取为空、夏令时偏移恒为 0；ISO-8601 解析拒绝尾随垃圾与越界字段。
- **`INIReader`**：修复 `"123abc"` 等部分数字被接受为 `123`。
- **`url` / `base64`**：提供严格接口避免非法转义、非法填充与截断输入被静默接受。
- **`Observer` / `Lazy`**：修复 `Observer::changed_` 的数据竞争与 `Lazy::getIfCreated()` 返回锁内对象引用的问题。
- **`Timer`**：修复零周期重复调度、空任务解引用、负延迟在 Release 下进入未定义行为、工作线程捕获对象指针导致任务内析构风险等边界问题；任务内销毁 `Timer` 不再触发 `std::terminate` 或死锁。

### Deprecated

- 兼容宏别名（计划在 `2.0.0` 移除）：`PLUGIN_EXPORT`、`REGISTER_PLUGIN`、`SCOPE_GUARD`、`NAMED_SCOPE_GUARD`、`CONCAT`、`CONCAT_IMPL`。新代码请使用对应的 `PICKUP_*` 名称。
- `Time::fromISO8601()` 解析失败返回 epoch 且与合法 epoch 无法区分，新代码请使用 `Time::tryFromISO8601()`（`fromISO8601()` 保留，尚未标记废弃）。

### Removed

无（首个正式版本）。

### Security

- 修复缓冲区、插件与线程生命周期中的悬垂指针、重复释放及释放后使用风险；修复多线程队列与通知组件的无符号下溢、异常空洞与数据竞争。

[Unreleased]: https://github.com/sunwenqi0713/pickup/compare/v1.0.0...HEAD
[1.0.0]: https://github.com/sunwenqi0713/pickup/releases/tag/v1.0.0
