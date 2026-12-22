#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace pickup {
namespace thread {

/**
 * @brief 多生产者单消费者（MPSC）有界队列
 *
 * 适用于多线程生产、单一线程消费的场景。
 * 内部使用有界环形缓冲区，生产者通过 CAS 抢占写入槽位，
 * 消费者按提交顺序读取。
 *
 * 容量在构造时固定（向上取整到 2 的幂，最小为 2），可存放的元素个数等于
 * capacity()，满时 tryPush() 返回 false，空时 tryPop() 返回 false。
 *
 * @code
 * MPSCQueue<Message> queue(1024);
 *
 * // 生产者线程（任意数量）
 * if (queue.tryPush(msg)) { // 成功
 * }
 *
 * // 消费者线程（仅一个）
 * Message msg;
 * if (queue.tryPop(msg))    { // 取到消息
 * }
 * @endcode
 *
 * 线程安全：
 *   - 多个线程可并发调用 tryPush / emplace（生产者）
 *   - 仅有唯一线程可调用 tryPop（消费者）
 *   - size() / empty() / capacity() 可从任意线程调用
 *
 * @note 本队列不提供阻塞操作。如需阻塞语义，请配合信号量或条件变量使用。
 * @note 实现基于 CAS 与槽位序列号，不保证严格无锁进度保证：高竞争下生产者
 *       可能自旋重试。容量最小为 2 是序列号算法的前提。
 *
 * @tparam T 元素类型（需满足 std::is_nothrow_move_constructible_v）
 */
template <typename T>
class MPSCQueue {
 public:
  static constexpr std::size_t CACHE_LINE_SIZE = 64;

  /**
   * @brief 构造队列
   * @param capacity 容量（至少为 2，会向上对齐到 2 的幂）
   * @throws std::length_error 容量计算溢出
   * @throws std::bad_alloc  内存分配失败
   */
  explicit MPSCQueue(std::size_t capacity)
      : capacity_(nextPowerOfTwo(capacity < 2 ? 2 : capacity)), mask_(capacity_ - 1) {
    static_assert(std::is_nothrow_move_constructible_v<T>,
                  "MPSCQueue requires nothrow move-constructible element type");
    if (capacity_ > std::numeric_limits<std::size_t>::max() / sizeof(Slot)) {
      throw std::length_error("MPSCQueue: capacity overflow");
    }
    slots_ = static_cast<Slot*>(
        ::operator new(capacity_ * sizeof(Slot), std::align_val_t{alignof(Slot)}));
    // 初始化每个槽位的序列号
    for (std::size_t i = 0; i < capacity_; ++i) {
      new (&slots_[i].sequence) std::atomic<std::size_t>(i);
    }
  }

  /** @brief 析构队列（析构残留元素、销毁槽位原子量并释放存储） */
  ~MPSCQueue() {
    std::size_t tail = tail_.load(std::memory_order_relaxed);
    std::size_t head = head_.load(std::memory_order_acquire);
    while (tail != head) {
      std::size_t idx = index(tail);
      slots_[idx].ptr()->~T();
      ++tail;
    }
    for (std::size_t i = 0; i < capacity_; ++i) {
      slots_[i].sequence.~atomic();
    }
    ::operator delete(slots_, std::align_val_t{alignof(Slot)});
  }

  MPSCQueue(const MPSCQueue&) = delete;
  MPSCQueue& operator=(const MPSCQueue&) = delete;
  MPSCQueue(MPSCQueue&&) = delete;
  MPSCQueue& operator=(MPSCQueue&&) = delete;

  /**
   * @brief 尝试以拷贝方式入队
   * @param item 要入队的元素
   * @return 成功返回 true，队列已满返回 false（不拷贝 item）
   * @note 多生产者并发安全
   */
  bool tryPush(const T& item) { return emplace(item); }

  /**
   * @brief 尝试以移动方式入队
   * @param item 要入队的元素
   * @return 成功返回 true，队列已满返回 false（不移动 item，源对象保持不变）
   * @note 多生产者并发安全；先抢占槽位（nothrow 移动构造）再移动，保证失败不消费源对象
   */
  bool tryPush(T&& item) {
    std::size_t head = head_.load(std::memory_order_relaxed);
    for (;;) {
      Slot& slot = slots_[index(head)];
      const std::size_t seq = slot.sequence.load(std::memory_order_acquire);
      const std::intptr_t diff =
          static_cast<std::intptr_t>(seq) - static_cast<std::intptr_t>(head);
      if (diff == 0) {
        if (head_.compare_exchange_weak(head, head + 1, std::memory_order_relaxed)) {
          // 抢占成功后槽位唯一归属当前生产者；T 满足 nothrow move constructible
          new (slot.ptr()) T(std::move(item));
          slot.sequence.store(head + 1, std::memory_order_release);
          return true;
        }
      } else if (diff < 0) {
        return false;  // 队列已满，未触碰 item
      } else {
        head = head_.load(std::memory_order_relaxed);
      }
    }
  }

  /**
   * @brief 尝试在队尾原地构造一个元素
   * @tparam Args 构造参数类型
   * @param args  转发给元素构造函数的参数
   * @return 成功返回 true，队列已满返回 false
   * @note 多生产者并发安全。先检查队列已满再构造局部元素，避免确定失败时消费
   *       移动参数；若构造抛异常，尚未占用任何共享状态，队列保持不变。
   *       多生产者竞争最后一个槽位时，参数可能已构造/移动但最终返回 false。
   */
  template <typename... Args>
  bool emplace(Args&&... args) {
    // 满队列时提前返回，不构造元素（不消费 std::move 传入的源对象）
    if (isFullApprox()) {
      return false;
    }

    // 先在局部完成构造：若构造函数抛异常，尚未占用任何共享状态
    T value(std::forward<Args>(args)...);

    std::size_t head = head_.load(std::memory_order_relaxed);

    for (;;) {
      Slot& slot = slots_[index(head)];
      std::size_t seq = slot.sequence.load(std::memory_order_acquire);
      std::intptr_t diff = static_cast<std::intptr_t>(seq) - static_cast<std::intptr_t>(head);

      if (diff == 0) {
        // 槽位可写，尝试抢占
        if (head_.compare_exchange_weak(head, head + 1, std::memory_order_relaxed)) {
          // 抢占成功：nothrow 移动构造并发布，不会抛异常
          new (slot.ptr()) T(std::move(value));
          slot.sequence.store(head + 1, std::memory_order_release);
          return true;
        }
        // CAS 失败，其他生产者已抢占，使用更新后的 head 重试
      } else if (diff < 0) {
        // 队列已满（head 追上 tail）
        return false;
      } else {
        // 其他生产者正在写此槽位，重新加载 head 并重试
        head = head_.load(std::memory_order_relaxed);
      }
    }
  }

  /**
   * @brief 尝试出队
   * @param item 接收出队元素的引用
   * @return 成功返回 true，队列为空返回 false
   * @note 仅允许单一消费者线程调用
   */
  bool tryPop(T& item) {
    std::size_t tail = tail_.load(std::memory_order_relaxed);
    Slot& slot = slots_[index(tail)];
    std::size_t seq = slot.sequence.load(std::memory_order_acquire);
    std::intptr_t diff = static_cast<std::intptr_t>(seq) - static_cast<std::intptr_t>(tail + 1);

    if (diff == 0) {
      // 槽位已写入完成，可读取
      item = std::move(*slot.ptr());
      slot.ptr()->~T();
      // 将序列号更新为下一圈的生产者可写位置，标记此槽位可供生产者再次使用
      slot.sequence.store(tail + capacity_, std::memory_order_release);
      tail_.store(tail + 1, std::memory_order_relaxed);
      return true;
    } else if (diff < 0) {
      // 队列为空，或生产者尚未完成写入
      return false;
    }

    // 单一消费者且容量 >= 2 时不应到达此处
    return false;
  }

  /**
   * @brief 返回队列中元素的近似数量
   * @return 元素数量（近似值，生产者可能正在并发修改；不会出现无符号下溢）
   */
  [[nodiscard]] std::size_t size() const {
    std::size_t head = head_.load(std::memory_order_acquire);
    std::size_t tail = tail_.load(std::memory_order_acquire);
    return head >= tail ? head - tail : 0;
  }

  /**
   * @brief 判断队列是否为空
   * @return 队列为空返回 true，否则返回 false
   * @note 与 size() 相同的原因，结果为近似值
   */
  [[nodiscard]] bool empty() const { return size() == 0; }

  /** @brief 返回队列容量（可存放的元素个数） */
  [[nodiscard]] std::size_t capacity() const { return capacity_; }

 private:
  struct Slot {
    std::atomic<std::size_t> sequence;
    alignas(T) unsigned char storage[sizeof(T)];

    T* ptr() { return std::launder(reinterpret_cast<T*>(storage)); }
  };

  static std::size_t nextPowerOfTwo(std::size_t n) {
    if (n <= 1) return 1;
    constexpr std::size_t kMax = std::numeric_limits<std::size_t>::max();
    if (n > (kMax >> 1) + 1) {
      throw std::length_error("MPSCQueue: capacity overflow");
    }
    --n;
    n |= n >> 1;
    n |= n >> 2;
    n |= n >> 4;
    n |= n >> 8;
    n |= n >> 16;
    if constexpr (sizeof(std::size_t) > 4) {
      n |= n >> 32;
    }
    return n + 1;
  }

  /** @brief 判断队列是否已满（调用方无需持锁；并发下为近似判断） */
  bool isFullApprox() const {
    const std::size_t head = head_.load(std::memory_order_acquire);
    const std::size_t tail = tail_.load(std::memory_order_acquire);
    return head >= tail && (head - tail) >= capacity_;
  }

  std::size_t index(std::size_t pos) const { return pos & mask_; }

  const std::size_t capacity_;
  const std::size_t mask_;
  Slot* slots_{nullptr};

  // head 与 tail 分离到不同缓存行，避免 false sharing
  alignas(CACHE_LINE_SIZE) std::atomic<std::size_t> head_{0};  ///< 由生产者写入（CAS）
  alignas(CACHE_LINE_SIZE) std::atomic<std::size_t> tail_{0};  ///< 仅由消费者写入
};

}  // namespace thread
}  // namespace pickup
