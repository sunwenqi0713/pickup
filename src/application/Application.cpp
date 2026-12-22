#include "pickup/application/Application.h"

#include <algorithm>
#include <chrono>

namespace pickup {
namespace application {

Application::Application(const std::string& name)
    : name_(name), state_(std::make_shared<ShutdownState>()),
      signalHandler_(SignalHandler::getInstance()) {
  // 回调只捕获共享退出状态，不捕获 Application 裸指针；SignalHandler 的快照分发
  // 可能在 Application 析构后才执行到已复制的回调（此时共享状态仍由快照持有）
  std::shared_ptr<ShutdownState> state = state_;
  shutdownCallbackId_ = signalHandler_.onShutdown([state]() {
    state->running.store(false);
    std::lock_guard<std::mutex> lock(state->mutex);
    state->cv.notify_all();
  });
}

Application::~Application() {
  // 先注销信号回调，避免之后析构过程中仍有通过 this 调用 quit() 的路径
  signalHandler_.removeShutdownCallback(shutdownCallbackId_);
  stop();
}

Component::Ptr Application::findComponent(const std::string& name) const {
  auto it = std::find_if(components_.begin(), components_.end(),
                         [&name](const Component::Ptr& c) { return c->name() == name; });
  return it != components_.end() ? *it : nullptr;
}

bool Application::hasComponent(const std::string& name) const {
  std::lock_guard<std::mutex> lock(mutex_);
  return findComponent(name) != nullptr;
}

size_t Application::componentCount() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return components_.size();
}

bool Application::start() {
  std::lock_guard<std::mutex> lifecycle(lifecycleMutex_);
  // compare_exchange_strong 保证并发调用原子性，防止重复启动
  bool expected = false;
  if (!started_.compare_exchange_strong(expected, true)) {
    return true;  // 已启动，幂等返回
  }

  if (!startComponents()) {
    started_ = false;
    return false;
  }

  state_->running.store(true);
  return true;
}

void Application::stop() {
  std::lock_guard<std::mutex> lifecycle(lifecycleMutex_);
  // compare_exchange_strong 保证只有一个调用者真正执行停止逻辑
  bool expected = true;
  if (!started_.compare_exchange_strong(expected, false)) {
    return;  // 未启动或已停止
  }

  state_->running.store(false);
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    state_->cv.notify_all();
  }

  stopComponents();
}

int Application::run() {
  if (!start()) {
    return 1;
  }

  waitForShutdown();
  stop();  // 统一由 run() 负责调用 stop()
  return 0;
}

void Application::quit() {
  state_->running.store(false);
  std::lock_guard<std::mutex> lock(state_->mutex);
  state_->cv.notify_all();
}

bool Application::startComponents() {
  // 仅在持锁时复制列表快照，组件 start() 在锁外调用，避免死锁
  std::vector<Component::Ptr> snapshot;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    snapshot = components_;
  }

  for (auto& component : snapshot) {
    if (!component->start()) {
      // 回滚：停止已启动组件
      for (auto& comp : snapshot) {
        if (comp->isRunning()) {
          comp->stop();
          comp->setRunning(false);
        }
      }
      return false;
    }
    component->setRunning(true);
  }

  return true;
}

void Application::stopComponents() {
  // 仅在持锁时复制列表快照，组件 stop() 在锁外调用，避免死锁
  std::vector<Component::Ptr> snapshot;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    snapshot = components_;
  }

  // 反向停止组件（后启动先停止）
  for (auto it = snapshot.rbegin(); it != snapshot.rend(); ++it) {
    auto& component = *it;
    if (component->isRunning()) {
      component->stop();
      component->setRunning(false);
    }
  }
}

void Application::waitForShutdown() {
  // 退出状态由共享 ShutdownState 维护，与回调分发解耦
  std::unique_lock<std::mutex> lock(state_->mutex);
  while (state_->running.load()) {
    if (signalHandler_.shouldShutdown()) {
      // 在释放锁后安全分发回调（回调不会访问 Application 裸指针）
      lock.unlock();
      signalHandler_.checkSignals();
      lock.lock();
      state_->running.store(false);
      break;
    }
    // 每 100ms 检查一次系统信号（如 Ctrl+C）
    state_->cv.wait_for(lock, std::chrono::milliseconds(100));
  }
  // 不在此处调用 stop()，由 run() 统一负责
}

}  // namespace application
}  // namespace pickup
