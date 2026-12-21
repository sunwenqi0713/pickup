#include "pickup/plugin/PluginManager.h"

#include <filesystem>
#include <string_view>
#include <utility>

namespace pickup {
namespace plugin {

#ifdef _WIN32
static constexpr const char* kPluginExtension = ".dll";
#elif defined(__APPLE__)
static constexpr const char* kPluginExtension = ".dylib";
#else
static constexpr const char* kPluginExtension = ".so";
#endif

PluginManager::~PluginManager() { destroyAll(); }

void PluginManager::setErrorCallback(ErrorCallback callback) {
  std::lock_guard<std::mutex> lock(callbackMutex_);
  errorCallback_ = std::move(callback);
}

void PluginManager::reportError(std::string_view message) const {
  ErrorCallback callback;
  {
    std::lock_guard<std::mutex> lock(callbackMutex_);
    callback = errorCallback_;
  }
  if (callback) {
    callback(message);
  }
}

bool PluginManager::loadPlugin(const std::string& path) {
  using CreateFunc = Plugin* (*)();
  using DestroyFunc = void (*)(Plugin*);

  auto library = std::make_unique<utils::DynamicLibrary>();
  if (!library->load(path)) {
    reportError("[PluginManager] failed to load '" + path + "': " + library->lastError());
    return false;
  }

  auto createFn = reinterpret_cast<CreateFunc>(library->getSymbol("createPlugin"));
  if (!createFn) {
    reportError("[PluginManager] symbol 'createPlugin' not found in '" + path + "'");
    return false;
  }

  auto destroyFn = reinterpret_cast<DestroyFunc>(library->getSymbol("destroyPlugin"));
  if (!destroyFn) {
    reportError("[PluginManager] symbol 'destroyPlugin' not found in '" + path + "'");
    return false;
  }

  Plugin* instance = createFn();
  if (!instance) {
    reportError("[PluginManager] createPlugin() returned nullptr for '" + path + "'");
    return false;
  }

  std::string name = instance->name();

  bool duplicate = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    duplicate = index_.find(name) != index_.end();
    if (!duplicate) {
      // 动态库生命周期绑定到插件删除器：删除器先销毁插件实例，随后释放 lib（触发 dlclose）。
      // 这样即使外部 shared_ptr 比管理器存活更久，也不会在已卸载的动态库上调用析构函数。
      auto lib = std::shared_ptr<utils::DynamicLibrary>(std::move(library));
      std::shared_ptr<Plugin> plugin(instance, [destroyFn, lib](Plugin* p) { destroyFn(p); });

      auto [it, inserted] = index_.emplace(name, std::move(plugin));
      if (inserted) {
        try {
          plugins_.push_back({std::move(name), it->second});
        } catch (...) {
          index_.erase(it);
          throw;
        }
        return true;
      }
      duplicate = true;
    }
  }

  // 重复名称：在释放内部锁后销毁实例并上报诊断
  if (duplicate) {
    destroyFn(instance);
    reportError("[PluginManager] plugin '" + name + "' is already loaded");
  }
  return false;
}

void PluginManager::addPlugin(const std::string& name, std::shared_ptr<Plugin> plugin) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (plugin == nullptr || index_.find(name) != index_.end()) {
    return;
  }
  auto [it, inserted] = index_.emplace(name, plugin);
  if (!inserted) {
    return;
  }
  plugins_.push_back({name, std::move(plugin)});
}

bool PluginManager::loadPluginsFromDirectory(const std::string& dir) {
  if (!std::filesystem::exists(dir)) return true;

  for (const auto& entry : std::filesystem::directory_iterator(dir)) {
    if (!entry.is_regular_file()) continue;
    if (entry.path().extension() != kPluginExtension) continue;

    if (!loadPlugin(entry.path().string())) {
      return false;
    }
  }
  return true;
}

bool PluginManager::initializePlugins() {
  bool success = true;
  std::string failedName;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_) {
      return true;
    }

    for (auto& entry : plugins_) {
      if (entry.plugin == nullptr || !entry.plugin->initialize()) {
        success = false;
        failedName = entry.name;
        break;
      }
    }

    if (success) {
      initialized_ = true;
    }
  }

  if (!success) {
    reportError("[PluginManager] plugin '" + failedName + "' failed to initialize");
    return false;
  }
  return true;
}

void PluginManager::destroyAll() {
  std::lock_guard<std::mutex> lock(mutex_);
  initialized_ = false;
  // 按注册逆序先 shutdown 再释放实例（实例的删除器负责其后卸载动态库）
  for (auto it = plugins_.rbegin(); it != plugins_.rend(); ++it) {
    if (it->plugin != nullptr) {
      it->plugin->shutdown();
    }
  }
  plugins_.clear();
  index_.clear();
}

std::shared_ptr<Plugin> PluginManager::getPlugin(const std::string& name) const {
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = index_.find(name);
  return it != index_.end() ? it->second : nullptr;
}

size_t PluginManager::pluginCount() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return plugins_.size();
}

}  // namespace plugin
}  // namespace pickup
