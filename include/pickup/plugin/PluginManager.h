#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "pickup/utils/platform.h"

#include "pickup/plugin/Plugin.h"
#include "pickup/utils/DynamicLibrary.h"

namespace pickup {
namespace plugin {

/**
 * @brief 插件管理器，负责插件的加载、注册、初始化与销毁
 *
 * - 支持从动态库加载或直接注册已有插件实例
 * - 两阶段初始化：先加载创建，后统一初始化
 * - 注册阶段与初始化阶段分离：`initializePlugins()` 成功（或进行中）后禁止继续
 *   加载/注册新插件；`destroyAll()` 清空后恢复可注册状态
 * - 线程安全：内部互斥锁保护状态；插件实现（initialize/shutdown）与错误回调
 *   均在锁外调用，回调中可安全查询管理器状态
 */
class PICKUP_API PluginManager {
 public:
  PluginManager() = default;
  ~PluginManager();

  PluginManager(const PluginManager&) = delete;
  PluginManager& operator=(const PluginManager&) = delete;

  /**
   * @brief 从动态库加载并创建插件
   * @param path 动态库路径
   * @return 成功返回 true
   * @note 此阶段仅创建插件实例，不调用 initialize()
   */
  [[nodiscard]] bool loadPlugin(const std::string& path);

  /**
   * @brief 直接注册一个已有的插件实例
   * @param name   插件名称
   * @param plugin 插件实例
   * @note 适用于非动态库的插件，如静态注册或测试；初始化开始后注册会被拒绝并
   *       通过错误回调诊断
   */
  void addPlugin(const std::string& name, std::shared_ptr<Plugin> plugin);

  /**
   * @brief 加载目录下所有平台对应的插件文件
   * @param dir 插件目录；目录不存在时返回 true（视为空目录）
   * @return 全部加载成功返回 true，任意失败返回 false
   */
  [[nodiscard]] bool loadPluginsFromDirectory(const std::string& dir);

  /**
   * @brief 初始化所有已加载的插件
   * @return 全部初始化成功返回 true；失败时已初始化的插件不会被回滚
   * @note 重复调用无效（幂等）；`initialize()` 在锁外逐个调用。成功或失败前的
   *       初始化进行期间不接受新的插件注册
   */
  [[nodiscard]] bool initializePlugins();

  /**
   * @brief 销毁所有插件并卸载动态库（按注册逆序）
   */
  void destroyAll();

  /**
   * @brief 按名称查找插件
   * @return 找到返回插件共享指针，未找到返回 nullptr
   */
  [[nodiscard]] std::shared_ptr<Plugin> getPlugin(const std::string& name) const;

  /** @brief 当前已加载的插件数量 */
  [[nodiscard]] size_t pluginCount() const;

  /**
   * @brief 诊断回调类型；库本身不向任何标准流输出
   */
  using ErrorCallback = std::function<void(std::string_view)>;

  /**
   * @brief 设置错误诊断回调（默认空，不产生任何输出）
   * @param callback 回调在调用线程上、不持内部锁时执行
   */
  void setErrorCallback(ErrorCallback callback);

 private:
  void reportError(std::string_view message) const;

  struct PluginEntry {
    std::string name;
    /// 插件实例；动态库的所有权由 plugin 的删除器持有，保证 dlclose 发生在 ~Plugin 之后
    std::shared_ptr<Plugin> plugin;
  };

  std::vector<PluginEntry> plugins_;                                   ///< 按注册顺序排列
  std::unordered_map<std::string, std::shared_ptr<Plugin>> index_;  ///< 名称索引
  mutable std::mutex mutex_;
  mutable std::mutex callbackMutex_;  ///< 保护 errorCallback_
  std::mutex initMutex_;              ///< 串行化 initializePlugins/destroyAll
  ErrorCallback errorCallback_;
  bool initialized_{false};
  bool initializing_{false};  ///< initializePlugins 执行中（禁止注册）
};

}  // namespace plugin
}  // namespace pickup
