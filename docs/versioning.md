# 版本与兼容性策略

pickup 采用 [语义化版本 2.0.0](https://semver.org/lang/zh-CN/)（SemVer），版本号格式为 `MAJOR.MINOR.PATCH`，定义在根 `CMakeLists.txt` 的 `project(pickup VERSION ...)` 中，并随安装产物生成 `pickupConfigVersion.cmake`（`COMPATIBILITY SameMajorVersion`）。

## 1. 版本号含义

| 段 | 递增条件 | 对使用方的影响 |
|----|----------|----------------|
| `MAJOR` | 不兼容的公开接口或行为变更 | 需要按迁移说明修改调用代码或构建配置 |
| `MINOR` | 向后兼容地新增接口、模块、构建选项 | 可直接升级，无需改动既有调用 |
| `PATCH` | 向后兼容的问题修复（不改变既定契约） | 可直接升级，建议始终使用最新补丁版本 |

### 1.1 视为不兼容变更（需递增 MAJOR）

- 删除或重命名 `pickup::` 命名空间下的公开类、函数、枚举值、自由函数、头文件路径。
- 修改既有函数签名、返回值类型、默认实参或模板参数约束，导致原调用无法编译或推导结果变化。
- 改变已写入文档或头文件注释的语义契约，例如：
  - 错误报告方式（返回值改为异常、`optional` 改为 `bool` 等）；
  - 解析/编码规则（宽松接口与严格接口的成功条件、大小写、字符集）；
  - 并发组件的关闭、丢弃、阻塞、异常吞噬与析构策略（见 `docs/api-contracts.md` 第 1、4 节）；
  - 前置条件从 `assert` 改为抛异常，或从可恢复错误改为不可恢复终止。
- 提升最低工具链基线（C++ 标准、最低编译器版本、CMake 最低版本、操作系统支持范围）。
- 移除已标记 `@deprecated` 的兼容别名或入口。

### 1.2 视为兼容变更（递增 MINOR / PATCH）

- 新增头文件、类、自由函数、重载、枚举值、构建选项（默认关闭或默认行为不变）。
- 放宽输入约束、提升性能、修复内部数据竞争或资源生命周期缺陷，且不改变对外可观察语义。
- 新增测试、示例、文档、安装规则补充（不破坏既有安装布局）。
- 修复与文档描述不一致的实现缺陷、未定义行为或内存安全缺陷；若修复必然改变旧有可观察行为（例如旧行为明显错误），按不兼容变更处理并在 `CHANGELOG.md` 中明确列出旧行为。

## 2. ABI 与二进制兼容

- SemVer 承诺针对**源码级兼容性**。库的公开类包含标准库成员、模板与内联实现，不同编译器、标准库实现、MSVC 运行库配置之间的 C++ ABI 不保证互通。
- 共享库（`PICKUP_BUILD_STATIC=OFF`）不承诺跨版本的二进制 ABI 兼容：升级 `MINOR` 或 `MAJOR` 后，使用方应使用同一版本重新编译链接。`PATCH` 版本在相同工具链与构建选项下尽量保持 ABI 稳定，但不作为硬性保证。
- 插件动态库（`PICKUP_PLUGIN_EXPORT` / `PICKUP_REGISTER_PLUGIN`）与宿主程序必须使用同一版本、同一工具链与相同运行库配置的 pickup 头文件构建。

## 3. 废弃与移除流程

1. 需要淘汰的接口先在 `MINOR` 版本标记 `@deprecated`（头文件注释注明替代接口与计划移除的主版本），并在 `CHANGELOG.md` 的 `Deprecated` 分类中列出。
2. 兼容别名至少在下一个 `MAJOR` 版本之前保留并可用；移除只能发生在 `MAJOR` 版本，并在 `Removed` 分类中列出。
3. 1.0.0 中已标注废弃的兼容宏：`PLUGIN_EXPORT`、`REGISTER_PLUGIN`、`SCOPE_GUARD`、`NAMED_SCOPE_GUARD`、`CONCAT`、`CONCAT_IMPL`。新代码请使用 `PICKUP_` 前缀名称，这些别名计划在 `2.0.0` 移除。

## 4. 可选模块与平台承诺

- 可选扩展层（`Application`、`Component`、`SignalHandler`、`PluginManager`、`ProtoBufConfig.hpp`）与基础工具层、并发辅助层遵循同一版本策略；可选模块默认不安装或默认关闭时，其变更同样按上述规则判定，但在 `CHANGELOG.md` 中单独标注影响范围。
- 平台支持以 CI 实际验证的组合为准（Linux GCC/Clang、Windows MSVC、aarch64 Linux 交叉编译）。新增平台或放开编译器基线属于 `MINOR`，移除已支持平台属于 `MAJOR`。
- `PICKUP_ENABLE_PROTOBUF` 默认关闭；开启后才安装 `ProtoBufConfig.hpp` 并要求使用方提供 Protobuf。Protobuf 自身的版本兼容由使用方环境决定。

## 5. 变更日志约定

- 每个发布版本在 `CHANGELOG.md` 中保留一节，格式参考 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)，分类为 `Added`、`Changed`、`Deprecated`、`Removed`、`Fixed`、`Security`。
- 面向使用方描述行为变化，不记录内部重构流水账；不兼容变更必须单独指明。
- 未发布的改动记录在 `Unreleased` 节，发布时转为对应版本号并补充日期。

## 6. 发布流程

1. 确认 `CHANGELOG.md` 已整理本次版本条目，版本号与根 `CMakeLists.txt` 的 `project(... VERSION ...)` 一致。
2. 本地完成 Debug / Release 测试，并在可用环境执行 ASan+UBSan、TSan 与安装后 `find_package` 消费验证（CI 会自动执行上述组合）。
3. 提交发布版本改动，创建带注释的附签：`git tag -a vX.Y.Z -m "pickup vX.Y.Z"`。
4. 推送提交与 tag 后，以 tag 对应的源码归档作为发布产物；不单独维护二进制分发，使用方按 README 的构建/安装步骤自行生成。
