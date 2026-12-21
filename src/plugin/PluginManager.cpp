#include "pickup/plugin/PluginManager.h"

#include <filesystem>
#include <iostream>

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

bool PluginManager::loadPlugin(const std::string& path) {
  using CreateFunc = Plugin* (*)();
  using DestroyFunc = void (*)(Plugin*);

  auto library = std::make_unique<utils::DynamicLibrary>();
  if (!library->load(path)) {
    std::cerr << "[PluginManager] failed to load '" << path << "': "
              << library->lastError() << "\n";
    return false;
  }

  auto createFn = reinterpret_cast<CreateFunc>(library->getSymbol("createPlugin"));
  if (!createFn) {
    std::cerr << "[PluginManager] symbol 'createPlugin' not found in '" << path << "'\n";
    return false;
  }

  auto destroyFn = reinterpret_cast<DestroyFunc>(library->getSymbol("destroyPlugin"));
  if (!destroyFn) {
    std::cerr << "[PluginManager] symbol 'destroyPlugin' not found in '" << path << "'\n";
    return false;
  }

  Plugin* instance = createFn();
  if (!instance) {
    std::cerr << "[PluginManager] createPlugin() returned nullptr for '" << path << "'\n";
    return false;
  }

  std::string name = instance->name();

  std::lock_guard<std::mutex> lock(mutex_);
  if (index_.find(name) != index_.end()) {
    std::cerr << "[PluginManager] plugin '" << name << "' is already loaded\n";
    destroyFn(instance);
    return false;
  }

  // 动态库生命周期绑定到插件删除器：删除器先销毁插件实例，随后释放 lib（触发 dlclose）。
  // 这样即使外部 shared_ptr 比管理器存活更久，也不会在已卸载的动态库上调用析构函数。
  auto lib = std::shared_ptr<utils::DynamicLibrary>(std::move(library));
  std::shared_ptr<Plugin> plugin(instance, [destroyFn, lib](Plugin* p) { destroyFn(p); });

  auto [it, inserted] = index_.emplace(name, std::move(plugin));
  if (!inserted) {
    std::cerr << "[PluginManager] plugin '" << name << "' is already loaded\n";
    return false;
  }
  // name 最后再移动，避免上面索引查询时使用已移空的字符串
  plugins_.push_back({std::move(name), it->second});
  return true;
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
  std::lock_guard<std::mutex> lock(mutex_);
  if (initialized_) {
    return true;
  }

  for (auto& entry : plugins_) {
    if (entry.plugin == nullptr || !entry.plugin->initialize()) {
      std::cerr << "[PluginManager] plugin '" << entry.name << "' failed to initialize\n";
      return false;
    }
  }

  initialized_ = true;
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
