#include "pickup/buffer/ByteBuffer.h"

#include <cmath>
#include <limits>
#include <new>
#include <stdexcept>

namespace pickup {
namespace buffer {

constexpr size_t kMinAllocationSize = sizeof(size_t);

static void deallocateBuffer(ByteBuffer::Byte* buffer) {
  free(buffer);  // NOLINT(cppcoreguidelines-no-malloc)
}

static ByteBuffer::Byte* allocateBuffer(size_t size) {
  if (size == 0) {
    return nullptr;
  }

  return reinterpret_cast<ByteBuffer::Byte*>(
      malloc(sizeof(ByteBuffer::Byte) * size));  // NOLINT(cppcoreguidelines-no-malloc)
}

// 计算下一个 2 的幂；超出可分配上限时抛出 std::length_error
static size_t nextPowerOfTwo(size_t v) {
  if (v <= 1) return 1;
  constexpr size_t kMax = static_cast<size_t>(-1);
  if (v > (kMax >> 1) + 1) {
    throw std::length_error("ByteBuffer: capacity overflow");
  }
  v--;
  v |= v >> 1;
  v |= v >> 2;
  v |= v >> 4;
  v |= v >> 8;
  v |= v >> 16;
  if constexpr (sizeof(size_t) > 4) {
    v |= v >> 32;
  }
  return v + 1;
}

// 根据所需大小计算增长后的容量：
//   小 buffer（< 4 MB）：取 2 的幂，减少频繁重分配；
//   大 buffer（>= 4 MB）：取 1.5 倍，避免翻倍导致的过度分配。
static size_t growCapacity(size_t needed) {
  constexpr size_t kLargeBufferThreshold = 4u * 1024u * 1024u;
  constexpr size_t kMax = static_cast<size_t>(-1);
  if (needed < kLargeBufferThreshold) {
    return std::max(nextPowerOfTwo(needed), kMinAllocationSize);
  }
  if (needed > kMax - needed / 2u) {
    throw std::length_error("ByteBuffer: capacity overflow");
  }
  return std::max(needed + needed / 2u, kMinAllocationSize);
}

ByteBuffer::ByteBuffer() = default;

ByteBuffer::ByteBuffer(ByteBuffer&& other) noexcept
    : size_(other.size_), capacity_(other.capacity_), data_(other.data_) {
  other.size_ = 0;
  other.capacity_ = 0;
  other.data_ = nullptr;
}

ByteBuffer::ByteBuffer(const ByteBuffer& other) {
  if (other.size() != 0) {
    reallocate(other.size());
    std::memcpy(data_, other.data(), other.size());
    size_ = other.size();
  }
}

ByteBuffer::ByteBuffer(const std::string& stringBufferToCopy) : ByteBuffer(std::string_view(stringBufferToCopy)) {}

ByteBuffer::ByteBuffer(std::string_view stringBufferToCopy)
    : ByteBuffer(reinterpret_cast<const Byte*>(stringBufferToCopy.data()),
                 reinterpret_cast<const Byte*>(stringBufferToCopy.data() + stringBufferToCopy.length())) {}

ByteBuffer::ByteBuffer(const char* nullTerminatedString) : ByteBuffer(std::string_view(nullTerminatedString)) {}

ByteBuffer::ByteBuffer(const Byte* begin, const Byte* end) { set(begin, end); }

ByteBuffer::~ByteBuffer() { deallocateBuffer(data_); }

ByteBuffer& ByteBuffer::operator=(ByteBuffer&& other) noexcept {
  if (&other != this) {
    deallocateBuffer(data_);

    size_ = other.size_;
    capacity_ = other.capacity_;
    data_ = other.data_;

    other.size_ = 0;
    other.capacity_ = 0;
    other.data_ = nullptr;
  }
  return *this;
}

ByteBuffer& ByteBuffer::operator=(const ByteBuffer& other) {
  if (&other != this) {
    if (other.size() == 0) {
      deallocateBuffer(data_);
      size_ = 0;
      capacity_ = 0;
      data_ = nullptr;
    } else {
      // 先分配并拷贝再释放旧内存，保证异常安全（bad_alloc 时对象保持不变）
      ByteBuffer copy(other);
      *this = std::move(copy);
    }
  }
  return *this;
}

bool ByteBuffer::operator==(const ByteBuffer& other) const {
  if (size_ != other.size_) {
    return false;
  }
  if (size_ == 0) {
    return true;
  }
  return std::memcmp(data_, other.data_, size_) == 0;
}

bool ByteBuffer::operator!=(const ByteBuffer& other) const { return !(*this == other); }

void ByteBuffer::clear() { size_ = 0; }

void ByteBuffer::reserve(size_t capacity) {
  if (capacity > capacity_) {
    reallocate(capacity);
  }
}

ByteBuffer::Byte* ByteBuffer::appendWritable(size_t size) {
  if (size == 0) {
    return data_;
  }
  if (size > maxSize() - size_) {
    throw std::length_error("ByteBuffer::appendWritable: size overflow");
  }

  auto nextSize = size_ + size;
  if (nextSize > capacity_) {
    reallocate(growCapacity(nextSize));
  }

  auto* ptr = data_ + size_;
  size_ = nextSize;
  return ptr;
}

void ByteBuffer::append(const Byte* begin, const Byte* end) {
  if (begin == nullptr || end == nullptr || end <= begin) {
    return;
  }
  auto size = static_cast<size_t>(end - begin);

  // 源区间可能指向本对象内部（如自追加），扩容/重分配会使原指针悬空，
  // 因此先记录偏移，重分配后按偏移重新定位源数据。
  bool aliased = data_ != nullptr && begin >= data_ && begin < data_ + size_ && end <= data_ + size_;
  const size_t offset = aliased ? static_cast<size_t>(begin - data_) : 0;

  auto* bytes = appendWritable(size);
  const Byte* src = aliased ? (data_ + offset) : begin;
  std::memmove(bytes, src, size);
}

void ByteBuffer::append(const char* begin, const char* end) {
  append(reinterpret_cast<const Byte*>(begin), reinterpret_cast<const Byte*>(end));
}

void ByteBuffer::append(std::string_view stringRegion) {
  append(reinterpret_cast<const Byte*>(stringRegion.data()),
         reinterpret_cast<const Byte*>(stringRegion.data() + stringRegion.length()));
}

void ByteBuffer::append(char c) { append(static_cast<Byte>(c)); }

void ByteBuffer::append(Byte c) { *appendWritable(1) = c; }

void ByteBuffer::set(const Byte* begin, const Byte* end) {
  if (begin == nullptr || end == nullptr || end <= begin) {
    clear();
    return;
  }
  auto size = static_cast<size_t>(end - begin);

  // 源区间可能位于本对象内部，先记录偏移，必要时扩容保留旧数据后再拷贝
  bool aliased = data_ != nullptr && begin >= data_ && begin < data_ + size_ && end <= data_ + size_;
  const size_t offset = aliased ? static_cast<size_t>(begin - data_) : 0;

  if (size > capacity_) {
    reallocate(size);
  }
  const Byte* src = aliased ? (data_ + offset) : begin;
  std::memmove(data_, src, size);
  size_ = size;
}

void ByteBuffer::resize(size_t size) {
  auto oldSize = size_;
  if (size > capacity_) {
    reallocate(size);
  }
  if (size > oldSize) {
    std::memset(data_ + oldSize, 0, size - oldSize);
  }
  size_ = size;
}

void ByteBuffer::shift(size_t size) {
  if (size >= size_) {
    size_ = 0;
    return;
  }

  auto newSize = size_ - size;
  std::memmove(data_, data_ + size, newSize);
  size_ = newSize;
}

void ByteBuffer::reallocate(size_t capacity) {
  auto* newData = allocateBuffer(capacity);

  if (newData == nullptr && capacity != 0) {
    // 分配失败：保持现有缓冲区不变
    throw std::bad_alloc();
  }

  if (newData != nullptr && data_ != nullptr && size_ != 0) {
    std::memcpy(newData, data_, std::min(size_, capacity));
  }

  deallocateBuffer(data_);
  data_ = newData;
  capacity_ = (newData != nullptr) ? capacity : 0;

  if (size_ > capacity_) {
    size_ = capacity_;
  }
}

void ByteBuffer::shrinkToFit() {
  if (capacity_ == size_) {
    return;
  }
  if (size_ == 0) {
    deallocateBuffer(data_);
    data_ = nullptr;
    capacity_ = 0;
    return;
  }
  reallocate(size_);
}

std::vector<uint8_t> ByteBuffer::toBytesVec() const {
  std::vector<uint8_t> out;
  if (size_ == 0) {
    return out;
  }
  out.reserve(size_);
  out.insert(out.end(), data_, data_ + size_);
  return out;
}

std::string_view ByteBuffer::toStringView() const {
  if (size_ == 0) {
    return std::string_view{};
  }
  return std::string_view(reinterpret_cast<const char*>(data_), size_);
}

}  // namespace buffer
}  // namespace pickup
