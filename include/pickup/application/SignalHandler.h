#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <unordered_map>

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#endif

#include "pickup/utils/platform.h"

namespace pickup {
namespace application {

/**
 * @brief 信号处理器，处理系统退出信号（Ctrl+C、SIGTERM 等），支持优雅关闭。
 *
 * 仅作为可选扩展层：构造时安装进程级信号处理器，析构时恢复安装前的处理器
 * （Windows 下移除本处理器）。信号处理函数本身只设置原子标志；回调在普通线程
 * 调用 checkSignals() 时执行，不得从信号处理函数调用 checkSignals()。
 *
 * 多个使用方可通过 onShutdown() 注册各自回调并获得令牌，析构时用令牌注销，
 * 互不覆盖；回调存储受互斥量保护。
 */
class PICKUP_API SignalHandler {
 public:
  using CallbackId = uint64_t;

  static SignalHandler& getInstance() {
    static SignalHandler instance;
    return instance;
  }

  SignalHandler(const SignalHandler&) = delete;
  SignalHandler& operator=(const SignalHandler&) = delete;

  /**
   * @brief 是否收到关机信号
   */
  bool shouldShutdown() const { return shutdown_.load(); }

  /**
   * @brief 注册优雅关机回调
   * @param callback 收到信号后由 checkSignals() 在普通线程上调用
   * @return 注册令牌；callback 为空时返回 0
   */
  CallbackId onShutdown(std::function<void()> callback);

  /**
   * @brief 注销 onShutdown() 注册的回调
   * @param id onShutdown() 返回的令牌
   */
  void removeShutdownCallback(CallbackId id);

  /**
   * @brief 检查并分发关机信号：清除标志并调用所有已注册回调
   * @warning 仅可在普通线程/主循环中调用，不得在信号处理函数中调用。
   */
  void checkSignals();

 private:
  SignalHandler();
  ~SignalHandler();

  void initialize();

#ifdef _WIN32
  static BOOL WINAPI consoleHandler(DWORD signal);
  bool handlerInstalled_{false};
#else
  static void signalHandler(int signo);
  struct sigaction oldInt_ {};
  struct sigaction oldTerm_ {};
  struct sigaction oldQuit_ {};
  bool savedInt_{false};
  bool savedTerm_{false};
  bool savedQuit_{false};
#endif

 private:
  std::atomic<bool> shutdown_{false};
  mutable std::mutex callbackMutex_;
  std::unordered_map<CallbackId, std::function<void()>> callbacks_;
  CallbackId nextId_{1};
};

}  // namespace application
}  // namespace pickup
