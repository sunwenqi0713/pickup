#pragma once

#include <chrono>
#include <cstdint>
#include <limits>
#include <ratio>
#include <type_traits>

namespace pickup {
namespace time {
namespace detail {

namespace duration_cast_detail {

/**
 * @brief 将受支持的标准时长单位换算为相对纳秒的整数倍率
 *
 * 仅接受 nano / micro / milli / seconds / minutes / hours；其余 Period 返回 0，
 * 由调用方的 static_assert 报告编译期错误。
 */
template <class Period>
constexpr std::int64_t nanosecondFactor() noexcept {
  using Ratio = std::ratio_divide<Period, std::nano>;
  if constexpr (Ratio::den != 1) {
    return 0;
  } else if constexpr (Ratio::num == 1) {
    return 1;  // std::nano
  } else if constexpr (Ratio::num == 1000) {
    return 1000;  // std::micro
  } else if constexpr (Ratio::num == 1000000) {
    return 1000000;  // std::milli
  } else if constexpr (Ratio::num == 1000000000) {
    return 1000000000;  // std::seconds
  } else if constexpr (Ratio::num == 60000000000LL) {
    return 60000000000LL;  // std::minutes
  } else if constexpr (Ratio::num == 3600000000000LL) {
    return 3600000000000LL;  // std::hours
  } else {
    return 0;
  }
}

}  // namespace duration_cast_detail

/**
 * @brief 将标准时长单位安全转换为纳秒（精确整数倍，无中间溢出）
 *
 * 仅接受：
 * - Rep：非 bool、宽度不超过 64 位的整型；
 * - Period：std::nano / std::micro / std::milli / std::seconds / std::minutes /
 *   std::hours 之一。
 * 其他类型或单位在编译期由 static_assert 拒绝。
 *
 * 结果超出 int64 纳秒范围时返回 false 且不修改 out；不执行向零截断（倍率均为整数）。
 * 供库内部 Timer 等组件统一复用。
 */
template <class Rep, class Period>
bool tryToNanoseconds(const std::chrono::duration<Rep, Period>& duration,
                      std::chrono::nanoseconds& out) noexcept {
  static_assert(std::is_integral_v<Rep> && !std::is_same_v<Rep, bool>,
                "Timer duration Rep must be an integral type (bool excluded)");
  static_assert(sizeof(Rep) <= sizeof(std::int64_t),
                "Timer duration Rep must be at most 64-bit");
  constexpr std::int64_t kRawFactor = duration_cast_detail::nanosecondFactor<Period>();
  static_assert(kRawFactor > 0,
                "Timer duration period must be one of std::nano/micro/milli/seconds/"
                "minutes/hours");
  // 不支持的单位仅用于触发 static_assert 报错，用 1 避免后续常量除法产生级联诊断
  constexpr std::int64_t factor = kRawFactor > 0 ? kRawFactor : 1;

  const Rep raw = duration.count();
  bool negative = false;
  std::uint64_t magnitude = 0;

  if constexpr (std::is_signed_v<Rep>) {
    if (raw < 0) {
      negative = true;
      // 避免对最小负数直接取负溢出
      magnitude = static_cast<std::uint64_t>(-(raw + 1));
      ++magnitude;
    } else {
      magnitude = static_cast<std::uint64_t>(raw);
    }
  } else {
    magnitude = static_cast<std::uint64_t>(raw);
  }

  constexpr std::uint64_t kMaxPositive =
      static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
  constexpr std::uint64_t kMinMagnitude = kMaxPositive + 1ULL;
  constexpr std::uint64_t kUnit = static_cast<std::uint64_t>(factor);
  constexpr std::uint64_t kPositiveLimit = kMaxPositive / kUnit;
  constexpr std::uint64_t kNegativeLimit = kMinMagnitude / kUnit;

  if (magnitude > (negative ? kNegativeLimit : kPositiveLimit)) {
    return false;
  }

  const std::uint64_t scaled = magnitude * kUnit;
  if (!negative) {
    out = std::chrono::nanoseconds(static_cast<std::chrono::nanoseconds::rep>(scaled));
    return true;
  }
  if (scaled == kMinMagnitude) {
    out = std::chrono::nanoseconds(std::numeric_limits<std::int64_t>::min());
    return true;
  }
  out = std::chrono::nanoseconds(
      -static_cast<std::chrono::nanoseconds::rep>(static_cast<std::int64_t>(scaled)));
  return true;
}

}  // namespace detail
}  // namespace time
}  // namespace pickup
