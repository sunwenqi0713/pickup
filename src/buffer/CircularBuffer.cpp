#include "pickup/buffer/CircularBuffer.h"

#include <algorithm>
#include <cstring>
#include <new>

namespace pickup {
namespace buffer {

bool CircularBuffer::allocate(size_t buffer_size) {
  if (buffer_size < 2 || !buffer_.empty()) {
    return false;
  }
  try {
    buffer_.assign(buffer_size, 0);
  } catch (...) {
    buffer_.clear();
    return false;
  }
  start_ = 0;
  end_ = 0;
  return true;
}

void CircularBuffer::deallocate() {
  std::vector<uint8_t>().swap(buffer_);
  start_ = 0;
  end_ = 0;
}

size_t CircularBuffer::available() const {
  if (buffer_.empty()) {
    return 0;
  }
  return buffer_.size() - 1 - used();
}

size_t CircularBuffer::used() const {
  if (buffer_.empty()) {
    return 0;
  }
  if (start_ <= end_) {
    return end_ - start_;
  }
  // 回绕：数据分布在 [start_, size) 与 [0, end_) 两段
  return buffer_.size() - start_ + end_;
}

bool CircularBuffer::write(const uint8_t* buf, size_t buf_len) {
  if (buf == nullptr || buf_len == 0 || buffer_.empty()) {
    return false;
  }

  const size_t capacity = buffer_.size();
  if (buf_len > available()) {
    return false;
  }

  const size_t first = std::min(buf_len, capacity - end_);
  std::memcpy(buffer_.data() + end_, buf, first);
  if (buf_len > first) {
    std::memcpy(buffer_.data(), buf + first, buf_len - first);
  }
  end_ = (end_ + buf_len) % capacity;
  return true;
}

size_t CircularBuffer::read(uint8_t* buf, size_t max_buf_len) {
  if (buf == nullptr || max_buf_len == 0 || buffer_.empty()) {
    return 0;
  }

  const size_t total = used();
  const size_t to_read = std::min(total, max_buf_len);
  if (to_read == 0) {
    return 0;
  }

  const size_t capacity = buffer_.size();
  const size_t first = std::min(to_read, capacity - start_);
  std::memcpy(buf, buffer_.data() + start_, first);
  if (to_read > first) {
    std::memcpy(buf + first, buffer_.data(), to_read - first);
  }
  start_ = (start_ + to_read) % capacity;
  return to_read;
}

}  // namespace buffer
}  // namespace pickup
