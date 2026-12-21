#pragma once

#include <condition_variable>
#include <mutex>

namespace pickup {
namespace thread {
/**
 * 一个类似于 std::latch 的实用工具类，但允许增加计数。
 * 当需要进入某代码块的线程数可能动态变化时，这个类很有用。
 * 它可用于同步两个代码块：第一个块可以被 'n' 个线程同时执行，
 * 而第二个块需要等待所有线程退出第一个块。
 *
 * 语义：
 * - 计数降到 0（或对初始计数为 0 的门闩调用 wait()）后进入“完成”状态；
 * - 完成状态下所有 wait() 调用（包括并发等待的多个线程）都会立即返回；
 * - 完成状态下 countUp() 返回 false，countDown() 无效果；
 * - wait() 不会修改计数，也不会抛异常。
 *
 * 示例代码：
 * function1()
 * {
 *    if(latch.countUp())
 *    {
 *       // 在此执行关键操作
 *       latch.countDown();
 *    }
 * }
 * function2()
 * {
 *    latch.wait(); // 此调用会阻塞线程，直到所有执行过 function1 的线程都已完成
 *    // 在此执行后续操作
 * }
 */
class CounterLatch final {
 public:
  CounterLatch() = default;
  CounterLatch(CounterLatch const&) = delete;
  CounterLatch(CounterLatch&&) = delete;
  CounterLatch& operator=(CounterLatch const&) = delete;
  CounterLatch& operator=(CounterLatch&&) = delete;
  ~CounterLatch() = default;

  /**
   * @brief 增加门闩的计数
   * @return 计数成功增加返回 true；门闩已完成时返回 false
   */
  bool countUp() {
    std::lock_guard<std::mutex> lock{mtx_};
    if (closed_) {
      return false;
    }
    ++count_;
    return true;
  }

  /**
   * @brief 减少门闩计数，降到 0 时进入完成状态并唤醒所有等待线程
   * @details
   * - 若当前计数大于 0，则递减
   * - 若递减后为 0，则标记完成并通知所有等待线程
   * - 若当前计数已为 0 或门闩已完成，则不执行操作
   */
  void countDown() {
    std::lock_guard<std::mutex> lock{mtx_};
    if (closed_ || count_ <= 0) {
      return;
    }
    if (--count_ == 0) {
      closed_ = true;
      /** @brief 通知所有等待的线程 */
      cond_.notify_all();
    }
  }

  /**
   * @brief 等待计数器降到 0（或门闩已处于完成状态）
   * @details 可被多个线程同时调用；所有等待者在门闩完成后都会返回。
   *          计数不会因等待而被修改。
   */
  void wait() {
    std::unique_lock<std::mutex> lock{mtx_};
    if (closed_) {
      return;
    }
    if (count_ == 0) {
      // 初始计数即为 0：本次等待视为完成，并使后续 countUp 失效
      closed_ = true;
      return;
    }
    cond_.wait(lock, [this]() { return closed_; });
  }

  /**
   * @brief 返回门闩的当前计数
   */
  long getCount() const {
    std::lock_guard<std::mutex> lock{mtx_};
    return count_;
  }

 private:
  mutable std::mutex mtx_;        ///< 互斥锁，用于保护对计数器的访问
  std::condition_variable cond_;  ///< 用于通知等待的线程
  long count_{0};                 ///< 门闩计数器
  bool closed_{false};            ///< 是否已进入完成状态
};

}  // namespace thread
}  // namespace pickup
