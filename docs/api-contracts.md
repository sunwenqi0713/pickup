# pickup 接口契约与工程约定

本文记录各模块共同遵循的错误处理、日志输出、宏命名与关闭语义约定。具体接口细节以各头文件注释为准。

## 1. 错误处理分层

| 方式 | 适用场景 | 代表接口 |
|------|----------|----------|
| `std::optional<T>` | 预期内的失败与严格解析；调用方需要区分「失败」和合法结果 | `base64::decodeStrict`、`url::decodeStrict`、`url::formDecode`、`hex::decode*`、`Time::tryFromISO8601`、`INIReader::error` |
| `bool` | 无附加信息的谓词或单步操作 | `FileUtils`、`DynamicLibrary::load`、`ThreadPool::tryAddTask`、`Channel::trySend/tryReceive`、`PluginManager::loadPlugin` |
| 返回值 + 查询 | 需要保留上一次错误说明 | `DynamicLibrary::lastError`、`INIReader::error()`（含文件打开/语法错误及行号） |
| `Result` / `SuccessResult` | 旧有结果封装；`SuccessResult<Value>` 为独立值类型（内部 `std::optional<Value>`），不再继承 `Result<bool, Value>`，成功语义为「有值」，避免与 `Result<bool, ...>` 的布尔解释冲突 | `utils/Result.hpp`、`utils/SuccessResult.hpp` |
| 异常 | 调用方违反前置条件或资源约束（属于编程错误/不可忽略失败） | `std::invalid_argument`（字段越界、非法延迟/周期、空任务、负超时且非 `TIMEOUT_INFINITE`）、`std::length_error`/`std::bad_alloc`（缓冲区容量溢出、分配失败）、`std::overflow_error`（时间戳纳秒溢出）、`std::logic_error`（工作线程内 `ThreadPool::stop`）、`std::runtime_error`（在任务内 `Timer::stop`） |
| `std::terminate()` | 不可恢复的对象生命周期错误 | `Thread` 析构时仍 `joinable()`（与 `std::thread` 一致）；`Timer` 的异常处理器（`setExceptionHandler`）自身抛异常 |
| `assert` | 仅用于调试期校验内部不变量，**不用于**可恢复的运行期错误（Release 下不生效） | 库内运行期错误统一使用异常或返回值 |

补充约定：

- **宽松/严格成对接口**：`base64::decode`、`url::decode` 为宽松接口，遇非法输入返回已解析前缀或按字面保留，仅用于展示/日志；协议解析、配置传输等场景必须使用对应的严格接口（`decodeStrict` / `formDecode`）或 `hex::decode*`。
- **时间解析**：`Time::fromISO8601` 解析失败返回 epoch（与合法 epoch 无法区分），需要区分时使用 `Time::tryFromISO8601` 返回 `std::optional`。
- **数字解析**：`INIReader` 的数值读取要求整串被完整消费（允许首尾空白），非法字符、部分解析、溢出或非有限浮点值回退默认值。
- **线程边界**：`ThreadPool` 工作线程捕获并吞掉任务异常，异常只能通过 `submit()` 的 `std::future` 传给提交方；`Timer` 默认吞掉任务异常，可通过 `setExceptionHandler` 设置处理器记录；`Observable` 通知时保持其余观察者继续接收，全部通知后重抛首个异常。
- **并发组件关闭后行为**：关闭/停止均为线程安全的幂等操作；不得在回调或工作线程内执行可能自等待的销毁/停止操作（`ThreadPool::stop` 在工作线程内抛 `std::logic_error`，`Timer::stop` 在任务内抛 `std::runtime_error`，`Thread` 在工作线程内析构触发 `std::terminate`；`Timer` 支持在任务内销毁——工作线程只持有共享状态 `Impl`，当前任务返回后自行退出）。

## 2. 日志与输出约定

- 库代码（`include/` 与 `src/`）**不向 `std::cout`/`std::cerr`/`std::clog` 写入**，不依赖全局 iostream 状态，便于嵌入 GUI/服务端等无控制台环境。
- 诊断输出由使用方决定：
  - `PluginManager::setErrorCallback(ErrorCallback)`：注册诊断回调（默认空，不输出）；回调在不持内部锁的调用线线上执行。
  - `Timer::setExceptionHandler(handler)`：任务异常处理器；库不输出日志，处理器在工作线程、锁外调用，不得抛出。
  - `DynamicLibrary::lastError()`、`INIReader::error()`：查询式错误信息。
  - `Factory::create` 等失败返回 `nullptr` 或空值，不输出。
- 示例程序（`examples/`）与使用方应用可以在自身代码中使用标准流输出。

## 3. 命名与宏前缀

库对外宏统一使用 `PICKUP_` 前缀，避免污染使用方命名空间：

| 宏/定义 | 来源 | 说明 |
|---------|------|------|
| `PICKUP_API` | `platform.h` | 公开符号导出/导入；由 CMake 定义的 `PICKUP_EXPORT_API`/`PICKUP_IMPORT_API` 驱动，静态库下为空 |
| `PICKUP_EXPORT_API` / `PICKUP_IMPORT_API` | CMake 目标定义 | 共享库构建侧/使用侧由 `target_compile_definitions` 设置 |
| `PICKUP_PLUGIN_EXPORT` | `plugin/Plugin.h` | 插件动态库导出属性 |
| `PICKUP_REGISTER_PLUGIN(PluginClass)` | `plugin/Plugin.h` | 导出 `createPlugin`/`destroyPlugin` 工厂函数 |
| `PICKUP_SCOPE_GUARD(cleanup_expr)` / `PICKUP_NAMED_SCOPE_GUARD(name, cleanup_expr)` / `PICKUP_CONCAT(a, b)` | `utils/ScopeGuard.hpp` | 作用域守卫及内部拼接宏 |
| `PICKUP_WIN_OS`、`PICKUP_MAC_OS`、`PICKUP_UNIX_OS`、`PICKUP_ANDROID_OS`、`PICKUP_FREE_BSD_OS`、`PICKUP_MSVC_COMPILER`、`PICKUP_GCC_COMPILER`、`PICKUP_CLANG_COMPILER`、`PICKUP_MINGW_COMPILER`、`PICKUP_DEBUG_MODE` | `utils/platform.h` | 平台/编译器/调试检测 |
| `PICKUP_*` CMake 选项 | `CMakeLists.txt` | 构建、测试、Protobuf、Sanitizer 等选项，见 README |

兼容别名（已标注 `@deprecated`，将在后续主版本移除）：`PLUGIN_EXPORT`、`REGISTER_PLUGIN`、`SCOPE_GUARD`、`NAMED_SCOPE_GUARD`、`CONCAT`、`CONCAT_IMPL`。新代码不得继续使用无前缀名称。

## 4. 关闭与等待语义

| 组件 | 关闭/停止操作 | 关闭后行为 | 等待/阻塞 | 禁止/特殊情形 |
|------|---------------|------------|-----------|---------------|
| `Channel<T>` | `close()`（唤醒所有等待者） | 禁止 `send`/`trySend`（返回 `false`）；队列中剩余数据仍可通过 `receive`/`tryReceive` 取出，排空后接收返回 `false` | `send` 在有界通道满时阻塞；`receive` 在空时阻塞；带 `timeoutMs` 版本超时返回 `false` | 容量 0 表示无界；不提供自动扩容 |
| `CircularQueue<T>` | `close()`（唤醒所有等待者） | `enqueue`/`tryEnqueue` 返回 `false`；剩余元素仍可 `dequeue`/`tryDequeue`，排空后 `dequeue` 返回 `false` | 满时 `enqueue` 阻塞，空时 `dequeue` 阻塞 | 容量必须大于 0，否则构造抛 `std::invalid_argument` |
| `CircularBuffer` | `deallocate()` | 存储清空并重置读写位置；`available()`/`used()` 返回 0 | 非线程安全，无阻塞操作 | 仅未分配且容量 ≥ 2 时 `allocate` 成功，重复 `allocate` 需先 `deallocate`；禁止拷贝、支持移动 |
| `CounterLatch` | 计数降到 0 或对初始为 0 的门闩调用 `wait()` 后进入完成态 | 所有 `wait()`（含多个并发等待者）立即返回；`countUp()` 返回 `false`；`countDown()` 无效果 | `wait()` 阻塞直到计数为 0 或已关闭；不会修改计数 | 不可拷贝/移动 |
| `Event` | `reset()`（持锁重置状态） | 重置后 `wait` 按新状态等待 | `wait(TIMEOUT_INFINITE)` 无限等待；`wait(TIMEOUT_IMMEDIATE)` 立即检查；有限毫秒超时返回 `false` | 其他负数超时抛 `std::invalid_argument`；自动重置模式成功返回后在持锁内复位 |
| `ThreadPool` | `stop()`（等待所有工作线程退出） | 硬停止：队列中尚未执行的任务被丢弃；支持 `stop()` 后重新 `start()` | `stop()` 幂等且线程安全；`waitForAllDone()` 等待已提交任务完成，`stop()` 后立即返回 | 禁止在工作线程任务内调用 `stop()`（抛 `std::logic_error`）；`addTask` 未运行时丢弃任务；`tryAddTask` 满/未运行返回 `false`；任务异常被捕获不终止线程 |
| `Thread` | 无 `stop()`；由用户 `join()` 或 `detach()` | `detach()` 后不再可 `join()` | `join()` 等待线程结束 | 析构时仍 `joinable()` 触发 `std::terminate()`（对齐 `std::thread`）；工作线程不捕获 `Thread` 对象指针，线程名/回调按值持有 |
| `Timer` | `stop()`（阻塞直至工作线程退出，并 join）；析构自动请求停止，在工作线程外析构时等待线程退出，在任务内析构时分离当前工作线程、当前任务返回后自行退出 | `stop()` 后定时器进入已销毁状态，调度/取消/设置异常处理器接口不再接受操作（抛 `std::invalid_argument`） | `stop()` 由单一拥有者线程调用；任务在工作线程上按到期顺序串行执行；可通过 `setExceptionHandler` 设置异常处理器 | 不可在任务内 `stop()`（抛 `std::runtime_error`）；允许在任务内销毁 `Timer`（工作线程只持有共享状态）；延迟/周期仅接受非 bool、宽度 ≤ 64 位整型 Rep 与标准时长单位（nano～hours），且须满足非负/非零与溢出约束，非法值抛 `std::invalid_argument`；异常处理器不得抛出（否则 `std::terminate`） |
| `PluginManager` | `destroyAll()`（按注册逆序对全部插件调用 `shutdown()` 后清空；动态库所有权绑定到插件删除器，保证先销毁插件再 `dlclose`） | 清空后 `pluginCount()==0`，重复 `destroyAll` 安全；重复名称/空插件被忽略 | 所有公共接口持内部互斥量；错误回调在锁外调用 | `initializePlugins()` 幂等；初始化失败不回滚已初始化插件 |
| `Application` | `stop()`（幂等，反向停止所有组件；析构自动调用） | 停止后不再运行；可安全多次调用 | `run()` = `start()` + 等待退出信号 + `stop()`，阻塞直到 `quit()` 或进程信号；`quit()` 线程安全但非异步信号安全 | 构造时向 `SignalHandler` 注册回调并在析构时注销；`SignalHandler` 析构恢复安装前的进程信号处理器，`checkSignals()` 只可在普通线程调用 |

补充说明：

- `SPSCQueue`/`MPSCQueue` 为固定容量环形队列，无锁/非严格无锁说明见各自头文件；容量语义：`SPSCQueue(capacity)` 可用槽位数为 `capacity`（最小容量 1），`MPSCQueue` 最小容量为 2（容量 1 构造时提升为 2），`size()` 不会无符号下溢，队列满时 `tryPush` 返回 `false`。
- `ThreadPool` 队列有界/无界由 `setMaxQueueSize` 控制（0 为无界），`addTask` 在队列满时阻塞等待空位。
- 所有并发组件的 `close()`/`stop()` 均设计为幂等，但对象析构期间不得有其它线程并发调用其方法（除非另有说明）。

## 5. 编码与时间接口语义

- **base64**：`encode` 为标准 Base64（`+`/`/`，带 `=` 填充）；`toUrlSafe`/`fromUrlSafe` 在标准与 URL 安全字母表间转换；`decodeStrict` 校验长度为 4 的倍数、字符合法性、填充位置/数量及末尾未使用位为零；`decode` 为宽松前缀解码。
- **url**：`encode` 遵循 RFC 3986（仅保留 `A-Z a-z 0-9 - _ . ~`，其余字节编码为 `%XX` 大写，空格为 `%20`，`+` 作为普通字符编码为 `%2B`）；`decode`/`decodeStrict` 不把 `+` 当作空格；`formEncode`/`formDecode` 提供 `application/x-www-form-urlencoded` 语义（空格 ↔ `+`）。
- **hex**：`encode`/`decode` 要求偶数长度且仅含十六进制字符；`decodeWithSeparator` 先移除所有分隔符，允许连续及首尾分隔符，剩余部分必须为偶数长度且全为十六进制字符。
- **INI**：`INIReader` 支持 `[section]`、`key=value`、`#`/`;` 注释；`getInteger/getReal/getFloat/getBoolean` 解析失败或越界返回默认值；`error()` 报告文件打开失败或语法错误行号。
- **时间**：`Time` 为无时区语义的挂钟字段值类型（普通非多态类，可自由拷贝）；其 `utcstamp()` 将字段按 UTC 解释、`localstamp()` 将字段按本地时区解释，纳秒结果溢出 `int64_t` 时抛 `std::overflow_error`。`UtcTime` 与 `LocalTime` 是互不继承的独立值类型，各自表示唯一绝对时刻（字段分别按 UTC / 系统本地时区分解）：`utcstamp()` 与 `localstamp()` 返回该绝对时刻（返回类型标签不同，保留以兼容旧接口），`chrono()` 返回真实绝对时刻，`LocalTime::utcOffset()` 返回其挂钟读数相对 UTC 的偏移。偏移算术保持原类型并按绝对时刻平移（`UtcTime + Timespan -> UtcTime`、`LocalTime + Timespan -> LocalTime`，两同类实例相减得实际经过的 `Timespan`）；`UtcTime` 与 `LocalTime` 之间、`Time` 与两者之间的构造均为显式（禁止隐式跨时区转换），`civil()` 可取出无时区挂钟字段副本。`Time` 构造校验公历月份天数/闰年；`fromISO8601` 支持扩展/紧凑格式及 `Z`/`±HH`/`±HHMM`/`±HH:MM` 偏移、1–9 位小数秒，严格校验日期、偏移范围与整串消费；`Timezone` 从系统时区信息读取名称、标准偏移与夏令时偏移（Windows 使用 `GetTimeZoneInformation`，POSIX 使用 `tm_zone` 并按 1 小时 DST 修正），其 `convert()` 仅按固定总偏移平移挂钟字段。

## 6. 构建与安装约定

- 标准版本由 `target_compile_features(pickup PUBLIC cxx_std_20)` 传播；不设置全局 `CMAKE_CXX_STANDARD`。
- 依赖传播：`Threads::Threads` 为 `PUBLIC`；`${CMAKE_DL_LIBS}` 通过 `$<LINK_ONLY:...>` 进入接口链接；`winmm` 为 Windows 私有依赖；Protobuf 仅在 `PICKUP_ENABLE_PROTOBUF=ON` 时以 `PUBLIC` 链接 `protobuf::libprotobuf` 并写入包配置的 `find_dependency(Protobuf)`。
- 安装包仅导出 CMake 目标 `pickup::pickup` 及配置/版本文件；`ProtoBufConfig.hpp` 可选安装（默认排除）。
- 测试使用 `find_package(GTest QUIET)` 优先系统包，缺失且 `PICKUP_ALLOW_GTEST_DOWNLOAD=ON` 时使用 FetchContent；所有 CTest 用例默认 60 秒超时；Sanitizer 构建选项 `PICKUP_ENABLE_SANITIZERS`（ASan+UBSan）与 `PICKUP_ENABLE_TSAN`（TSan）互斥，仅支持 GCC/Clang。
