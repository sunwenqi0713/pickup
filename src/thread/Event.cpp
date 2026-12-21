#include "pickup/thread/Event.h"

#include <chrono>
#include <stdexcept>

namespace pickup {
namespace thread {

Event::Event(bool manualReset) noexcept : manualReset_(manualReset) {}

bool Event::wait(int64_t timeoutMs) {
  std::unique_lock<std::mutex> lock(mutex_);
  auto ready = [this] { return triggered_.load(std::memory_order_acquire); };

  if (!ready()) {
    if (timeoutMs == Event::TIMEOUT_IMMEDIATE) {
      return false;  // 立即返回，不阻塞
    }
    if (timeoutMs == Event::TIMEOUT_INFINITE) {
      cv_.wait(lock, ready);  // 无限等待直到事件被触发
    } else if (timeoutMs > 0) {
      if (!cv_.wait_for(lock, std::chrono::milliseconds(timeoutMs), ready)) {
        return false;  // 超时
      }
    } else {
      throw std::invalid_argument("Event::wait: negative timeout other than TIMEOUT_INFINITE");
    }
  }

  if (!manualReset_) {
    triggered_ = false;
  }

  return true;
}

void Event::set() {
  std::lock_guard<std::mutex> lock(mutex_);

  triggered_ = true;
  cv_.notify_all();
}

void Event::reset() {
  std::lock_guard<std::mutex> lock(mutex_);
  triggered_ = false;
}

}  // namespace thread
}  // namespace pickup
