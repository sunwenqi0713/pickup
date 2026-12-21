#pragma once

#include <cctype>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace pickup {
namespace utils {

namespace detail {

inline bool iequals(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

// 解析规则（整数/浮点统一）：
// - 必须完整消费整个输入，不允许前后空白、尾随字符
// - 空串返回 nullopt
// - 浮点拒绝 nan/inf，避免产生非有限值
template <typename T>
std::optional<T> parseInteger(std::string_view sv) {
  static_assert(std::is_integral_v<T> && !std::is_same_v<T, bool>);
  if (sv.empty()) return std::nullopt;
  T value{};
  auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), value);
  if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
    return std::nullopt;
  }
  return value;
}

inline std::optional<float> parseFloat(std::string_view sv) {
  if (sv.empty() || std::isspace(static_cast<unsigned char>(sv.front()))) {
    return std::nullopt;
  }
  // strtof 要求 NUL 结尾；先拷贝再解析，避免越界读取 string_view 之后的字节
  const std::string buf(sv);
  char* end = nullptr;
  errno = 0;
  const float v = std::strtof(buf.c_str(), &end);
  if (errno != 0 || end != buf.c_str() + buf.size() || !std::isfinite(v)) {
    return std::nullopt;
  }
  return v;
}

inline std::optional<double> parseDouble(std::string_view sv) {
  if (sv.empty() || std::isspace(static_cast<unsigned char>(sv.front()))) {
    return std::nullopt;
  }
  const std::string buf(sv);
  char* end = nullptr;
  errno = 0;
  const double v = std::strtod(buf.c_str(), &end);
  if (errno != 0 || end != buf.c_str() + buf.size() || !std::isfinite(v)) {
    return std::nullopt;
  }
  return v;
}

inline std::optional<bool> parseBool(std::string_view sv) {
  if (iequals(sv, "true")) return true;
  if (iequals(sv, "false")) return false;
  return std::nullopt;
}

template <typename From>
constexpr bool isStringSource = std::is_same_v<std::decay_t<From>, std::string> ||
                                std::is_same_v<std::decay_t<From>, std::string_view> ||
                                std::is_same_v<std::decay_t<From>, const char*> ||
                                std::is_same_v<std::decay_t<From>, char*>;

}  // namespace detail

/**
 * @brief 类型安全的字面量转换
 *
 * 支持：字符串 ↔ 整数/浮点/bool，相同类型直接返回，算术类型 → 字符串。
 * 字符串源包括 std::string、std::string_view、const char* 与字符串字面量。
 * 转换失败返回 std::nullopt，不抛异常。
 *
 * 解析约束：必须完整消费输入，不接受前后空白、部分解析；浮点拒绝 nan/inf。
 *
 * @tparam To   目标类型
 * @tparam From 源类型
 * @param from  源值
 * @return      转换结果，失败时为 std::nullopt
 */
template <typename To, typename From>
[[nodiscard]] std::optional<To> lexicalCast(const From& from) {
  using DecayedFrom = std::decay_t<From>;

  /** @brief 相同类型直接返回 */
  if constexpr (std::is_same_v<To, DecayedFrom>) {
    return from;
  }

  /** @brief 字符串源 → 各目标类型 */
  else if constexpr (detail::isStringSource<From>) {
    std::string_view sv;
    if constexpr (std::is_same_v<DecayedFrom, const char*> || std::is_same_v<DecayedFrom, char*>) {
      if (from == nullptr) return std::nullopt;
      sv = std::string_view(from);
    } else if constexpr (std::is_same_v<DecayedFrom, std::string>) {
      sv = std::string_view(from);
    } else {
      sv = from;
    }

    if constexpr (std::is_same_v<To, std::string>) {
      return std::string(sv);
    } else if constexpr (std::is_same_v<To, bool>) {
      return detail::parseBool(sv);
    } else if constexpr (std::is_integral_v<To>) {
      return detail::parseInteger<To>(sv);
    } else if constexpr (std::is_same_v<To, float>) {
      return detail::parseFloat(sv);
    } else if constexpr (std::is_same_v<To, double>) {
      return detail::parseDouble(sv);
    } else {
      static_assert(!sizeof(To), "Unsupported lexicalCast target type");
    }
  }

  /** @brief 算术类型 → 字符串 */
  else if constexpr (std::is_same_v<To, std::string> && std::is_arithmetic_v<DecayedFrom>) {
    return std::to_string(from);
  }

  /** @brief 整数 → bool */
  else if constexpr (std::is_same_v<To, bool> && std::is_integral_v<DecayedFrom>) {
    return from != 0;
  }

  else {
    static_assert(!sizeof(To), "Unsupported lexicalCast conversion");
  }
}

}  // namespace utils
}  // namespace pickup
