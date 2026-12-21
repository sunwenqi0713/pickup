#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "pickup/utils/platform.h"

namespace pickup {
namespace buffer {

/**
 * @brief FIFO 环形缓冲区
 *
 * 最多可存储比分配空间少 1 字节的数据，因为缓冲区满时
 * 起始和结束标记必须相隔 1 字节，否则无法区分满/空状态。
 * 本类非线程安全。
 */
class PICKUP_API CircularBuffer {
 public:
  /**
   * @brief 构造函数（不自动分配内存，需显式调用 allocate）
   */
  CircularBuffer() = default;

  /**
   * @brief 析构函数（自动释放内部存储）
   */
  ~CircularBuffer() = default;

  /** @brief 禁止拷贝（内部持有独占的缓冲区内存） */
  CircularBuffer(const CircularBuffer&) = delete;
  CircularBuffer& operator=(const CircularBuffer&) = delete;

  /** @brief 支持移动，源对象被置为未分配状态 */
  CircularBuffer(CircularBuffer&& other) noexcept = default;
  CircularBuffer& operator=(CircularBuffer&& other) noexcept = default;

  /**
   * @brief 分配环形缓冲区
   * @param buffer_size 要分配的字节数（至少为 2）
   * @return 分配失败、容量非法或已分配时返回 false
   */
  bool allocate(size_t buffer_size);

  /**
   * @brief 释放环形缓冲区并重置读写位置
   */
  void deallocate();

  /**
   * @brief 返回可写入的剩余空间
   * @return 可用字节数；未分配时返回 0
   */
  [[nodiscard]] size_t available() const;

  /**
   * @brief 返回已写入的数据量
   * @return 已使用字节数；未分配时返回 0
   */
  [[nodiscard]] size_t used() const;

  /**
   * @brief 将数据写入环形缓冲区
   * @param buf     源数据指针
   * @param buf_len 要写入的字节数
   * @return 空间足够并成功写入返回 true，否则返回 false
   */
  bool write(const uint8_t* buf, size_t buf_len);

  /**
   * @brief 从环形缓冲区读取数据
   * @param buf         目标缓冲区指针
   * @param max_buf_len 最多读取的字节数
   * @return 实际读取的字节数，缓冲区为空时返回 0
   */
  size_t read(uint8_t* buf, size_t max_buf_len);

 private:
  std::vector<uint8_t> buffer_;  ///< 缓冲区存储，size() 即分配容量
  size_t start_{0};              ///< 读位置
  size_t end_{0};                ///< 写位置
};

}  // namespace buffer
}  // namespace pickup
