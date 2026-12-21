#pragma once

#include <bitset>
#include <type_traits>
#include <utility>

namespace pickup {
namespace utils {

/** @brief Enum-based flags false checker */
template <typename TEnum>
struct IsEnumFlags : public std::false_type {};

/** @brief Register a new enum-based flags macro
    @details Should be used to get access to AND/OR/XOR logical operators with a given enum values.

    Example:
    @code{.cpp}
    enum class MyFlags
    {
        None  = 0x0,
        One   = 0x1,
        Two   = 0x2,
        Three = 0x4,
        Four  = 0x8
    };

    ENUM_FLAGS(MyFlags)

    int main()
    {
        auto mask = MyFlags::One | MyFlags::Two;
        if (mask & MyFlags::Two)
        {
            ...
        }
    }
    @endcode
*/
#define ENUM_FLAGS(type)                        \
  using pickup::utils::operator&;               \
  using pickup::utils::operator|;               \
  using pickup::utils::operator^;               \
  namespace pickup::utils {                     \
  template <>                                   \
  struct IsEnumFlags<type> : std::true_type {}; \
  }

/** @brief Enum-based flags
    @details Helper class for enum based flags which wraps particular enum as a template parameter
    and provides flags manipulation operators and methods.
    @note Not thread-safe.
*/
template <typename TEnum>
class Flags {
  /** @brief Enum underlying type */
  typedef typename std::make_unsigned<typename std::underlying_type<TEnum>::type>::type type;

 public:
  constexpr Flags() noexcept : value_(0) {}
  constexpr Flags(type value) noexcept : value_(value) {}
  constexpr Flags(TEnum value) noexcept : value_(static_cast<type>(value)) {}
  constexpr Flags(const Flags&) noexcept = default;
  constexpr Flags(Flags&&) noexcept = default;
  constexpr ~Flags() noexcept = default;

  constexpr Flags& operator=(type value) noexcept {
    value_ = value;
    return *this;
  }
  constexpr Flags& operator=(TEnum value) noexcept {
    value_ = static_cast<type>(value);
    return *this;
  }
  constexpr Flags& operator=(const Flags&) noexcept = default;
  constexpr Flags& operator=(Flags&&) noexcept = default;

  /** @brief Is any flag set? */
  [[nodiscard]] constexpr explicit operator bool() const noexcept { return isset(); }

  /** @brief Is no flag set? */
  [[nodiscard]] constexpr bool operator!() const noexcept { return !isset(); }

  /** @brief Reverse all flags */
  [[nodiscard]] constexpr Flags operator~() const noexcept { return Flags(static_cast<type>(~value_)); }

  /** @brief Flags logical assign operators */
  constexpr Flags& operator&=(const Flags& flags) noexcept {
    value_ &= flags.value_;
    return *this;
  }
  constexpr Flags& operator|=(const Flags& flags) noexcept {
    value_ |= flags.value_;
    return *this;
  }
  constexpr Flags& operator^=(const Flags& flags) noexcept {
    value_ ^= flags.value_;
    return *this;
  }

  /** @brief Flags logical friend operators */
  [[nodiscard]] friend constexpr Flags operator&(const Flags& flags1, const Flags& flags2) noexcept {
    return Flags(static_cast<type>(flags1.value_ & flags2.value_));
  }
  [[nodiscard]] friend constexpr Flags operator|(const Flags& flags1, const Flags& flags2) noexcept {
    return Flags(static_cast<type>(flags1.value_ | flags2.value_));
  }
  [[nodiscard]] friend constexpr Flags operator^(const Flags& flags1, const Flags& flags2) noexcept {
    return Flags(static_cast<type>(flags1.value_ ^ flags2.value_));
  }

  /** @brief Flags comparison */
  [[nodiscard]] friend constexpr bool operator==(const Flags& flags1, const Flags& flags2) noexcept {
    return flags1.value_ == flags2.value_;
  }
  [[nodiscard]] friend constexpr bool operator!=(const Flags& flags1, const Flags& flags2) noexcept {
    return flags1.value_ != flags2.value_;
  }

  /** @brief Convert to the enum value */
  [[nodiscard]] constexpr operator TEnum() const noexcept { return static_cast<TEnum>(value_); }

  /** @brief Is any flag set? */
  [[nodiscard]] constexpr bool isset() const noexcept { return (value_ != 0); }
  /** @brief Is the given flag set? */
  [[nodiscard]] constexpr bool isset(type value) const noexcept { return (value_ & value) != 0; }
  /** @brief Is the given flag set? */
  [[nodiscard]] constexpr bool isset(TEnum value) const noexcept { return (value_ & static_cast<type>(value)) != 0; }

  /** @brief Get the enum value */
  [[nodiscard]] constexpr TEnum value() const noexcept { return static_cast<TEnum>(value_); }
  /** @brief Get the underlying enum value */
  [[nodiscard]] constexpr type underlying() const noexcept { return value_; }
  /** @brief Get the bitset value */
  [[nodiscard]] std::bitset<sizeof(type) * 8> bitset() const noexcept { return {value_}; }

  /** @brief Swap two instances */
  void swap(Flags& flags) noexcept {
    using std::swap;
    swap(value_, flags.value_);
  }

 private:
  type value_;
};

/** @brief Swap two flags */
template <typename TEnum>
inline void swap(Flags<TEnum>& flags1, Flags<TEnum>& flags2) noexcept {
  flags1.swap(flags2);
}

/** @brief Logical operators for enum-based flags */
template <typename TEnum>
[[nodiscard]] constexpr auto operator&(TEnum value1, TEnum value2) noexcept ->
    typename std::enable_if<IsEnumFlags<TEnum>::value, Flags<TEnum>>::type {
  return Flags<TEnum>(value1) & Flags<TEnum>(value2);
}

template <typename TEnum>
[[nodiscard]] constexpr auto operator|(TEnum value1, TEnum value2) noexcept ->
    typename std::enable_if<IsEnumFlags<TEnum>::value, Flags<TEnum>>::type {
  return Flags<TEnum>(value1) | Flags<TEnum>(value2);
}

template <typename TEnum>
[[nodiscard]] constexpr auto operator^(TEnum value1, TEnum value2) noexcept ->
    typename std::enable_if<IsEnumFlags<TEnum>::value, Flags<TEnum>>::type {
  return Flags<TEnum>(value1) ^ Flags<TEnum>(value2);
}

}  // namespace utils
}  // namespace pickup
