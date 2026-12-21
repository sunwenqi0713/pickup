#include "pickup/application/SignalHandler.h"

#include <vector>

#ifndef _WIN32
#include <csignal>
#include <cstring>
#endif

namespace pickup {
namespace application {

SignalHandler::SignalHandler() { initialize(); }

SignalHandler::~SignalHandler() {
#ifdef _WIN32
  if (handlerInstalled_) {
    SetConsoleCtrlHandler(consoleHandler, FALSE);
  }
#else
  if (savedInt_) sigaction(SIGINT, &oldInt_, nullptr);
  if (savedTerm_) sigaction(SIGTERM, &oldTerm_, nullptr);
  if (savedQuit_) sigaction(SIGQUIT, &oldQuit_, nullptr);
#endif
}

void SignalHandler::initialize() {
#ifdef _WIN32
  handlerInstalled_ = SetConsoleCtrlHandler(consoleHandler, TRUE) != 0;
#else
  struct sigaction action;
  std::memset(&action, 0, sizeof(action));
  action.sa_handler = signalHandler;
  sigemptyset(&action.sa_mask);

  if (sigaction(SIGINT, &action, &oldInt_) == 0) savedInt_ = true;
  if (sigaction(SIGTERM, &action, &oldTerm_) == 0) savedTerm_ = true;
  if (sigaction(SIGQUIT, &action, &oldQuit_) == 0) savedQuit_ = true;
#endif
}

SignalHandler::CallbackId SignalHandler::onShutdown(std::function<void()> callback) {
  if (!callback) return 0;
  std::lock_guard<std::mutex> lock(callbackMutex_);
  const CallbackId id = nextId_++;
  callbacks_.emplace(id, std::move(callback));
  return id;
}

void SignalHandler::removeShutdownCallback(CallbackId id) {
  if (id == 0) return;
  std::lock_guard<std::mutex> lock(callbackMutex_);
  callbacks_.erase(id);
}

void SignalHandler::checkSignals() {
  if (!shutdown_.exchange(false)) {
    return;
  }

  std::vector<std::function<void()>> callbacks;
  {
    std::lock_guard<std::mutex> lock(callbackMutex_);
    callbacks.reserve(callbacks_.size());
    for (const auto& kv : callbacks_) {
      if (kv.second) callbacks.push_back(kv.second);
    }
  }

  // 锁外调用回调；单个回调异常不影响其余回调
  for (auto& cb : callbacks) {
    try {
      cb();
    } catch (...) {
    }
  }
}

#ifdef _WIN32
BOOL WINAPI SignalHandler::consoleHandler(DWORD signal) {
  switch (signal) {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
    case CTRL_CLOSE_EVENT:
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT:
      getInstance().shutdown_.store(true);
      return TRUE;
    default:
      return FALSE;
  }
}
#else
void SignalHandler::signalHandler(int signo) {
  (void)signo;
  // 仅设置原子标志，保证异步信号安全
  getInstance().shutdown_.store(true);
}
#endif

}  // namespace application
}  // namespace pickup
