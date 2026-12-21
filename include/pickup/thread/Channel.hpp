#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <queue>
#include <utility>

namespace pickup {
namespace thread {

/**
 * @brief 线程安全通道类，用于线程间传递数据
 *
 * 基于互斥量与条件变量的阻塞式通道（非无锁实现）：发送/接收在队列满或为空时
 * 通过条件变量休眠等待，不忙等。
 *
 * 设计特点：
 * - 单向通信模式，双向通信需要创建两个通道
 * - 严格遵循 FIFO（先进先出）顺序
 * - 默认构造为无界通道；Channel(capacity) 构造有界通道，容量满时 send 阻塞等待
 * - 关闭语义：close() 后禁止继续发送；队列中剩余数据仍可被 receive/tryReceive 取出，
 *   排空后接收操作返回 false
 *
 * @tparam T 传输数据类型
 */
template <typename T>
class Channel {
 public:
  /** @brief 默认构造函数：创建无界通道 */
  Channel() = default;

  /**
   * @brief 创建有界通道
   * @param capacity 队列最大容量；0 表示无界
   */
  explicit Channel(size_t capacity) : capacity_(capacity) {}

  Channel(const Channel&) = delete;
  Channel& operator=(const Channel&) = delete;

  /**
   * @brief 阻塞发送数据（拷贝）
   * @param value 要发送的数据
   * @return true 发送成功 | false 通道已关闭
   * @note 有界通道队列已满时阻塞，直到有空位或通道关闭
   */
  bool send(const T& value) {
    std::unique_lock<std::mutex> lock(mutex_);
    notFull_.wait(lock, [this]() { return closed_ || !isFullLocked(); });
    if (closed_) return false;
    queue_.push(value);
    cv_.notify_one();
    return true;
  }

  /**
   * @brief 阻塞发送数据（移动）
   * @param value 要发送的数据（移动后原对象失效）
   * @return true 发送成功 | false 通道已关闭
   */
  bool send(T&& value) {
    std::unique_lock<std::mutex> lock(mutex_);
    notFull_.wait(lock, [this]() { return closed_ || !isFullLocked(); });
    if (closed_) return false;
    queue_.push(std::move(value));
    cv_.notify_one();
    return true;
  }

  /**
   * @brief 带超时的阻塞发送（拷贝）
   * @param value     要发送的数据
   * @param timeoutMs 最大等待时间（毫秒）
   * @return true 发送成功 | false 超时或通道已关闭
   */
  bool send(const T& value, int64_t timeoutMs) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!waitForSpace(lock, timeoutMs)) return false;
    queue_.push(value);
    cv_.notify_one();
    return true;
  }

  /**
   * @brief 带超时的阻塞发送（移动）
   * @param value     要发送的数据
   * @param timeoutMs 最大等待时间（毫秒）
   * @return true 发送成功 | false 超时或通道已关闭
   */
  bool send(T&& value, int64_t timeoutMs) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!waitForSpace(lock, timeoutMs)) return false;
    queue_.push(std::move(value));
    cv_.notify_one();
    return true;
  }

  /**
   * @brief 非阻塞发送（拷贝）
   * @param value 要发送的数据
   * @return true 发送成功 | false 队列已满或通道已关闭
   */
  bool trySend(const T& value) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (closed_ || isFullLocked()) return false;
    queue_.push(value);
    cv_.notify_one();
    return true;
  }

  /**
   * @brief 非阻塞发送（移动）
   * @param value 要发送的数据
   * @return true 发送成功 | false 队列已满或通道已关闭
   */
  bool trySend(T&& value) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (closed_ || isFullLocked()) return false;
    queue_.push(std::move(value));
    cv_.notify_one();
    return true;
  }

  /**
   * @brief 阻塞接收数据
   * @param sentValue 接收数据的引用（通过 swap 修改目标对象）
   * @return true 接收成功 | false 通道已关闭且队列已排空
   * @note 通道关闭后若队列仍有数据，仍会依次取出直到排空
   */
  bool receive(T& sentValue) {
    std::unique_lock<std::mutex> lock(mutex_);
    cv_.wait(lock, [this]() { return !queue_.empty() || closed_; });
    if (queue_.empty()) return false;
    std::swap(sentValue, queue_.front());
    queue_.pop();
    notFull_.notify_one();
    return true;
  }

  /**
   * @brief 非阻塞接收
   * @param sentValue 接收数据的引用
   * @return true 接收成功 | false 无数据
   * @note 关闭后只要队列中仍有数据仍可成功取出
   */
  bool tryReceive(T& sentValue) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (queue_.empty()) return false;
    std::swap(sentValue, queue_.front());
    queue_.pop();
    notFull_.notify_one();
    return true;
  }

  /**
   * @brief 限时阻塞接收
   * @param sentValue 接收数据的引用
   * @param timeoutMs 最大等待时间（毫秒）
   * @return true 接收成功 | false 超时或通道已关闭且无剩余数据
   */
  bool tryReceive(T& sentValue, int64_t timeoutMs) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (queue_.empty() && !closed_) {
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
      while (queue_.empty() && !closed_) {
        if (cv_.wait_until(lock, deadline) == std::cv_status::timeout) break;
      }
    }
    if (queue_.empty()) return false;
    std::swap(sentValue, queue_.front());
    queue_.pop();
    notFull_.notify_one();
    return true;
  }

  /**
   * @brief 关闭通道
   *
   * 关闭后：
   * - 禁止继续发送（send/trySend 返回 false）
   * - 唤醒所有等待的发送/接收线程
   * - 队列中剩余数据仍可被接收，排空后接收操作返回 false
   */
  void close() {
    std::unique_lock<std::mutex> lock(mutex_);
    closed_ = true;
    cv_.notify_all();
    notFull_.notify_all();
  }

  /**
   * @brief 清空队列
   * @note 线程安全；会释放容量并唤醒等待发送的线程
   */
  void clear() {
    std::unique_lock<std::mutex> lock(mutex_);
    queue_ = {};
    notFull_.notify_all();
  }

  /**
   * @brief 检查队列是否为空
   * @return 队列为空返回 true，否则返回 false
   * @note 返回值可能瞬时失效（多线程环境）
   */
  bool empty() const {
    std::unique_lock<std::mutex> lock(mutex_);
    return queue_.empty();
  }

  /**
   * @brief 获取队列大小
   * @return 队列中的元素数量
   * @note 返回值可能瞬时失效（多线程环境）
   */
  size_t size() const {
    std::unique_lock<std::mutex> lock(mutex_);
    return queue_.size();
  }

 private:
  bool isFullLocked() const { return capacity_ != 0 && queue_.size() >= capacity_; }

  // 等待可发送状态：返回 true 表示已就绪且通道未关闭
  bool waitForSpace(std::unique_lock<std::mutex>& lock, int64_t timeoutMs) {
    if (closed_) return false;
    if (!isFullLocked()) return true;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (!closed_ && isFullLocked()) {
      if (notFull_.wait_until(lock, deadline) == std::cv_status::timeout) break;
    }
    return !closed_ && !isFullLocked();
  }

 private:
  std::queue<T> queue_;         ///< 数据存储队列
  mutable std::mutex mutex_;    ///< 保护队列、容量与关闭状态
  std::condition_variable cv_;  ///< 非空/关闭通知接收方
  std::condition_variable notFull_;  ///< 有空位/关闭通知发送方
  bool closed_{false};          ///< 通道关闭状态标志
  size_t capacity_{0};          ///< 最大容量（0 表示无界）
};

}  // namespace thread
}  // namespace pickup
