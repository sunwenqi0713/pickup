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

  {
    bool reject = false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      reject = initialized_ || initializing_;
    }
    if (reject) {
      reportError("[PluginManager] cannot load plugin '" + path +
                  "' after initializePlugins()");
      return false;
    }
  }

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
  bool rejected = false;
  bool duplicate = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_ || initializing_) {
      rejected = true;
    } else if (index_.find(name) != index_.end()) {
      duplicate = true;
    } else {
      // 动态库生命周期绑定到插件删除器：删除器先销毁插件实例，随后释放 lib（触发 dlclose）。
      // 这样即使外部 shared_ptr 比管理器存活更久，也不会在已卸载的动态库上调用析构函数。
      auto lib = std::shared_ptr<utils::DynamicLibrary>(std::move(library));
      std::shared_ptr<Plugin> plugin(instance, [destroyFn, lib](Plugin* p) {
        destroyFn(p);
      });

      auto [it, inserted] = index_.emplace(name, std::move(plugin));
      if (inserted) {
        try {
          plugins_.push_back({name, it->second});
        } catch (...) {
          index_.erase(it);
          throw;
        }
        return true;
      }
      duplicate = true;
    }
  }

  // 失败路径：在释放内部锁后销毁实例并上报诊断
  if (rejected) {
    destroyFn(instance);
    reportError("[PluginManager] cannot load plugin '" + name + "' after initializePlugins()");
    return false;
  }
  if (duplicate) {
    destroyFn(instance);
    reportError("[PluginManager] plugin '" + name + "' is already loaded");
  }
  return false;
}

void PluginManager::addPlugin(const std::string& name, std::shared_ptr<Plugin> plugin) {
  bool rejected = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_ || initializing_) {
      rejected = true;
    } else if (plugin == nullptr || index_.find(name) != index_.end()) {
      return;
    } else {
      auto [it, inserted] = index_.emplace(name, plugin);
      if (!inserted) {
        return;
      }
      try {
        plugins_.push_back({name, std::move(plugin)});
      } catch (...) {
        index_.erase(it);
        throw;
      }
    }
  }
  if (rejected) {
    reportError("[PluginManager] cannot add plugin '" + name + "' after initializePlugins()");
  }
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
    std::lock_guard<std::mutex> initLock(initMutex_);
    std::vector<PluginEntry> snapshot;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (initialized_) {
        return true;
      }
      initializing_ = true;
      snapshot = plugins_;
    }

    // 插件实现可能查询管理器状态（如 pluginCount()），必须在锁外调用
    try {
      for (auto& entry : snapshot) {
        if (entry.plugin == nullptr || !entry.plugin->initialize()) {
          success = false;
          failedName = entry.name;
          break;
        }
      }
    } catch (...) {
      std::lock_guard<std::mutex> lock(mutex_);
      initializing_ = false;
      throw;
    }

    {
      std::lock_guard<std::mutex> lock(mutex_);
      initializing_ = false;
      if (success) {
        initialized_ = true;
      }
    }
  }

  if (!success) {
    reportError("[PluginManager] plugin '" + failedName + "' failed to initialize");
    return false;
  }
  return true;
}

void PluginManager::destroyAll() {
  std::lock_guard<std::mutex> initLock(initMutex_);
  std::vector<PluginEntry> snapshot;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    initialized_ = false;
    initializing_ = false;
    snapshot.swap(plugins_);
    index_.clear();
  }
  // 按注册逆序先 shutdown 再释放实例（实例的删除器负责其后卸载动态库）；
  // 插件实现与实例析构均在锁外进行
  for (auto it = snapshot.rbegin(); it != snapshot.rend(); ++it) {
    if (it->plugin != nullptr) {
      it->plugin->shutdown();
    }
  }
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
