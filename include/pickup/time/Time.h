#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <utility>

#include "pickup/utils/platform.h"

#include "pickup/time/Timespan.h"
#include "pickup/time/Timestamp.h"

namespace pickup {
namespace time {

/** @brief 星期（0 = 周日，与 std::tm::tm_wday 一致） */
enum class Weekday {
  Sunday = 0,
  Monday,
  Tuesday,
  Wednesday,
  Thursday,
  Friday,
  Saturday,
};

class UtcTime;
class LocalTime;

/**
 * @brief 无时区语义的日历挂钟读数（年/月/日/时/分/秒及亚秒字段 + 星期）
 *
 * 仅表示一组挂钟字段，不绑定任何时区；与绝对时刻的换算由调用方显式选择
 * 解释方式：utcstamp() 将字段按 UTC 解释，localstamp() 将字段按本地时区解释。
 * 需要明确的 UTC 或本地时区语义时应使用独立值类型 UtcTime / LocalTime。
 *
 * 本类为普通非多态值类型（无虚函数、无虚析构），可自由拷贝/移动/赋值；
 * 比较运算逐级比较日历字段（比较挂钟读数而非绝对时刻）。
 *
 * 可表示范围：year ∈ [1678, 2262]（受 int64 纳秒 Timestamp 限制）。
 *
 * @note 非线程安全。
 */
class PICKUP_API Time {
 public:
  /** @brief 初始化为 epoch（1970-01-01T00:00:00） */
  Time() noexcept;

  /**
   * @brief 从日历字段构造
   * @param year        年（1678–2262）
   * @param month       月（1–12）
   * @param day         日（1–当月天数，按公历月份与闰年校验）
   * @param hour        时（0–23）
   * @param minute      分（0–59）
   * @param second      秒（0–59）
   * @param millisecond 毫秒（0–999）
   * @param microsecond 微秒（0–999）
   * @param nanosecond  纳秒（0–999）
   * @throws std::invalid_argument 任一字段越界
   */
  explicit Time(int year, int month, int day, int hour = 0, int minute = 0,
                int second = 0, int millisecond = 0, int microsecond = 0, int nanosecond = 0);

  /** @brief 由绝对时刻按 UTC 分解得到挂钟字段（不做时区换算） */
  explicit Time(const Timestamp& timestamp);

  /** @brief 由任意 std::chrono 时间点按 UTC 分解 */
  template <class Clock, class Duration>
  explicit Time(const std::chrono::time_point<Clock, Duration>& time_point) : Time(Timestamp(time_point)) {}

  Time(const Time&) noexcept = default;
  Time(Time&&) noexcept = default;
  ~Time() = default;

  Time& operator=(const Time&) noexcept = default;
  Time& operator=(Time&&) noexcept = default;
  Time& operator=(const Timestamp& timestamp) { return operator=(Time(timestamp)); }

  // 偏移运算经由 UTC 解释的挂钟时刻进行，结果仍为挂钟读数
  Time& operator+=(const Timespan& offset) { return operator=(Time(utcstamp() + offset)); }
  Time& operator-=(const Timespan& offset) { return operator=(Time(utcstamp() - offset)); }

  friend Time operator+(const Time& time, const Timespan& offset) { return Time(time.utcstamp() + offset); }
  friend Time operator+(const Timespan& offset, const Time& time) { return Time(time.utcstamp() + offset); }
  friend Time operator-(const Time& time, const Timespan& offset) { return Time(time.utcstamp() - offset); }
  friend Timespan operator-(const Time& time1, const Time& time2) { return time1.utcstamp() - time2.utcstamp(); }

  friend PICKUP_API bool operator==(const Time& t1, const Time& t2) noexcept;
  friend PICKUP_API bool operator!=(const Time& t1, const Time& t2) noexcept;
  friend PICKUP_API bool operator<(const Time& t1, const Time& t2) noexcept;
  friend PICKUP_API bool operator>(const Time& t1, const Time& t2) noexcept;
  friend PICKUP_API bool operator<=(const Time& t1, const Time& t2) noexcept;
  friend PICKUP_API bool operator>=(const Time& t1, const Time& t2) noexcept;

  /** @brief 将字段按 UTC 解释后转换为 std::chrono 时间点 */
  std::chrono::system_clock::time_point chrono() const { return utcstamp().chrono(); }

  int     year()        const noexcept { return year_; }         ///< 年
  int     month()       const noexcept { return month_; }        ///< 月（1–12）
  Weekday weekday()     const noexcept { return static_cast<Weekday>(weekday_); }  ///< 星期
  int     day()         const noexcept { return day_; }          ///< 日（1–31）
  int     hour()        const noexcept { return hour_; }         ///< 时（0–23）
  int     minute()      const noexcept { return minute_; }       ///< 分（0–59）
  int     second()      const noexcept { return second_; }       ///< 秒（0–59）
  int     millisecond() const noexcept { return millisecond_; }  ///< 毫秒（0–999）
  int     microsecond() const noexcept { return microsecond_; }  ///< 微秒（0–999）
  int     nanosecond()  const noexcept { return nanosecond_; }   ///< 纳秒（0–999）

  /** @brief 将字段按 UTC 解释得到的时刻
   *  @throws std::overflow_error 结果超出 int64 纳秒范围
   */
  UtcTimestamp utcstamp() const;
  /** @brief 将字段按本地时区解释得到的时刻
   *  @throws std::overflow_error 结果超出 int64 纳秒范围
   */
  LocalTimestamp localstamp() const;

  /**
   * @brief 使用 strftime 格式串格式化（依据本对象字段，不做时区换算）
   *
   * 在标准 strftime 格式符之外，扩展支持三个亚秒 token（取小数秒的前 N 位）：
   *   - %3f → 毫秒（3 位，如 "007"）
   *   - %6f → 微秒（6 位）
   *   - %9f → 纳秒（9 位）
   * 这些 token 在调用 strftime 前被替换；%% 仍表示字面量 '%'，其后的 3f/6f/9f
   * 按普通文本处理，不会被识别为 token。
   *
   * @param format 格式字符串，如 "%Y-%m-%d %H:%M:%S.%3f"
   */
  std::string formatted(const std::string& format) const;

  /**
   * @brief 序列化为 ISO-8601 字符串（本类无时区语义，固定按 UTC 标注 "Z"）
   *
   * @param includeDividers true 输出扩展格式 "2024-01-15T10:30:00.123Z"；
   *                        false 输出紧凑格式 "20240115T103000.123Z"。
   * @note 小数秒仅输出到毫秒（三位），微秒/纳秒分量不输出。
   */
  std::string toISO8601(bool includeDividers) const;

  /**
   * @brief 格式化为可读字符串
   * @param includeDate    含日期部分（"15 Jan 2024"）
   * @param includeTime    含时间部分
   * @param includeSeconds 时间部分是否含秒
   * @param use24HourClock true 为 24 小时制，false 为 12 小时制（带 am/pm）
   */
  std::string toString(bool includeDate, bool includeTime,
                       bool includeSeconds = true, bool use24HourClock = true) const;

  /** @brief 月份名。month：1–12；abbreviated=true 返回 "Jan"，否则 "January" */
  static std::string getMonthName(int month, bool abbreviated);
  /** @brief 星期名。day：0–6（0=周日）；abbreviated=true 返回 "Mon"，否则 "Monday" */
  static std::string getWeekdayName(int day, bool abbreviated);

  /**
   * @brief 解析 ISO-8601 字符串为绝对时刻（UtcTime）
   *
   * 支持扩展格式 "YYYY-MM-DDTHH:MM:SS[.fff...][Z|±HH|±HHMM|±HH:MM]" 与紧凑格式
   * "YYYYMMDDTHHMMSS[.fff...][Z|±HH|±HHMM|±HH:MM]"。缺省时区视为 UTC。
   * 小数秒支持 1–9 位，依次映射到毫秒/微秒/纳秒字段（不足 9 位右侧补 0）。
   * 日期按公历月份与闰年校验（如 2024-02-31 非法），时区偏移范围为
   * |HH| ≤ 23、MM ≤ 59，且整串必须被完整消费；任何失败均返回 epoch。
   *
   * @note 解析失败与合法 epoch 无法区分；需要区分时请使用 tryFromISO8601()。
   */
  static UtcTime fromISO8601(const std::string& iso8601);

  /**
   * @brief 严格解析 ISO-8601 字符串，失败返回 std::nullopt
   * @see fromISO8601
   */
  static std::optional<UtcTime> tryFromISO8601(const std::string& iso8601);

  /** @brief epoch 日期时间（1970-01-01T00:00:00） */
  static Time epoch() { return Time(1970, 1, 1); }

  /** @brief 交换两个实例 */
  void swap(Time& other) noexcept;

 private:
  friend class LocalTime;

  struct UncheckedTag {};
  /** @brief 已校验/系统分解字段的内部构造（供 LocalTime 由本地分解结果直接填充） */
  Time(UncheckedTag, int year, int month, int weekday, int day, int hour,
       int minute, int second, int millisecond, int microsecond, int nanosecond) noexcept
      : year_(year), month_(month), weekday_(weekday), day_(day), hour_(hour),
        minute_(minute), second_(second), millisecond_(millisecond),
        microsecond_(microsecond), nanosecond_(nanosecond) {}

  int year_;
  int month_;
  int weekday_;
  int day_;
  int hour_;
  int minute_;
  int second_;
  int millisecond_;
  int microsecond_;
  int nanosecond_;
};

/**
 * @brief UTC 日期时间（独立值类型，表示唯一绝对时刻，字段按 UTC 分解）
 *
 * 与 Time 无继承关系：可自由拷贝/移动，但不存在切片的可能。
 * - 字段构造按 UTC 日历字段解释；
 * - 由 Timestamp / chrono 时间点构造时按 UTC 分解；
 * - 与 LocalTime 之间的构造按绝对时刻换算（显式转换）；
 * - 偏移算术按绝对时刻平移，结果仍为 UtcTime；两实例相减得 Timespan。
 *
 * @note 非线程安全。
 */
class PICKUP_API UtcTime {
 public:
  /** @brief 以当前 UTC 时刻初始化 */
  UtcTime() : UtcTime(UtcTimestamp()) {}

  /**
   * @brief 从 UTC 日历字段构造
   * @throws std::invalid_argument 任一字段越界（校验规则同 Time）
   */
  explicit UtcTime(int year, int month, int day, int hour = 0, int minute = 0,
                   int second = 0, int millisecond = 0, int microsecond = 0, int nanosecond = 0)
      : time_(year, month, day, hour, minute, second, millisecond, microsecond, nanosecond) {}

  /** @brief 由绝对时刻按 UTC 分解 */
  explicit UtcTime(const Timestamp& timestamp) : time_(timestamp) {}
  /** @brief 由任意 std::chrono 时间点按 UTC 分解 */
  template <class Clock, class Duration>
  explicit UtcTime(const std::chrono::time_point<Clock, Duration>& time_point)
      : UtcTime(Timestamp(time_point)) {}
  /** @brief 由本地时间按绝对时刻换算为等价的 UTC 时间 */
  explicit UtcTime(const LocalTime& time);
  /** @brief 沿用 Time 的挂钟字段并按 UTC 解释（不做时区换算） */
  explicit UtcTime(const Time& time) noexcept : time_(time) {}

  UtcTime(const UtcTime&) noexcept = default;
  UtcTime(UtcTime&&) noexcept = default;
  ~UtcTime() = default;

  UtcTime& operator=(const UtcTime&) noexcept = default;
  UtcTime& operator=(UtcTime&&) noexcept = default;

  UtcTime& operator+=(const Timespan& offset) { return operator=(UtcTime(utcstamp() + offset)); }
  UtcTime& operator-=(const Timespan& offset) { return operator=(UtcTime(utcstamp() - offset)); }

  friend UtcTime operator+(const UtcTime& time, const Timespan& offset) { return UtcTime(time.utcstamp() + offset); }
  friend UtcTime operator+(const Timespan& offset, const UtcTime& time) { return UtcTime(time.utcstamp() + offset); }
  friend UtcTime operator-(const UtcTime& time, const Timespan& offset) { return UtcTime(time.utcstamp() - offset); }
  friend Timespan operator-(const UtcTime& time1, const UtcTime& time2) { return time1.utcstamp() - time2.utcstamp(); }

  friend PICKUP_API bool operator==(const UtcTime& t1, const UtcTime& t2) noexcept;
  friend PICKUP_API bool operator!=(const UtcTime& t1, const UtcTime& t2) noexcept;
  friend PICKUP_API bool operator<(const UtcTime& t1, const UtcTime& t2) noexcept;
  friend PICKUP_API bool operator>(const UtcTime& t1, const UtcTime& t2) noexcept;
  friend PICKUP_API bool operator<=(const UtcTime& t1, const UtcTime& t2) noexcept;
  friend PICKUP_API bool operator>=(const UtcTime& t1, const UtcTime& t2) noexcept;

  /** @brief 转换为 std::chrono::system_clock 时间点（绝对时刻） */
  std::chrono::system_clock::time_point chrono() const { return utcstamp().chrono(); }

  int     year()        const noexcept { return time_.year(); }
  int     month()       const noexcept { return time_.month(); }
  Weekday weekday()     const noexcept { return time_.weekday(); }
  int     day()         const noexcept { return time_.day(); }
  int     hour()        const noexcept { return time_.hour(); }
  int     minute()      const noexcept { return time_.minute(); }
  int     second()      const noexcept { return time_.second(); }
  int     millisecond() const noexcept { return time_.millisecond(); }
  int     microsecond() const noexcept { return time_.microsecond(); }
  int     nanosecond()  const noexcept { return time_.nanosecond(); }

  /** @brief 对象表示的绝对时刻（UTC）
   *  @throws std::overflow_error 结果超出 int64 纳秒范围
   */
  UtcTimestamp utcstamp() const { return time_.utcstamp(); }
  /** @brief 与 utcstamp() 相同的绝对时刻，返回带 LocalTimestamp 标签的副本以兼容旧接口
   *  @throws std::overflow_error 结果超出 int64 纳秒范围
   */
  LocalTimestamp localstamp() const { return LocalTimestamp(Timestamp(utcstamp().total())); }

  /** @brief 返回对象挂钟字段的无时区副本（不做时区换算） */
  Time civil() const noexcept { return time_; }

  /** @brief 按 UTC 字段和 strftime 格式串格式化（支持 %3f/%6f/%9f，见 Time::formatted） */
  std::string formatted(const std::string& format) const { return time_.formatted(format); }
  /** @brief 序列化为 ISO-8601 字符串（以 "Z" 结尾，见 Time::toISO8601） */
  std::string toISO8601(bool includeDividers) const { return time_.toISO8601(includeDividers); }
  /** @brief 格式化为可读字符串（参数同 Time::toString） */
  std::string toString(bool includeDate, bool includeTime,
                       bool includeSeconds = true, bool use24HourClock = true) const {
    return time_.toString(includeDate, includeTime, includeSeconds, use24HourClock);
  }

  /** @brief 交换两个实例 */
  void swap(UtcTime& other) noexcept { time_.swap(other.time_); }

 private:
  Time time_;
};

/**
 * @brief 本地时区日期时间（独立值类型，表示唯一绝对时刻，字段按构造时系统本地时区分解）
 *
 * 与 Time 无继承关系：可自由拷贝/移动，但不存在切片或隐式降级的可能。
 * 内部以绝对时刻 Timestamp 作为唯一事实来源，并保存构造时的本地挂钟字段与 UTC
 * 偏移快照：utcstamp()/chrono()/比较/相减均基于绝对时刻，不受之后系统时区变更影响；
 * 字段读取、格式化与 toISO8601() 使用快照（不会随时间或时区变化）。
 * - 由 Timestamp / chrono 时间点 / UtcTime 构造时按构造时系统本地时区规则分解；
 * - 字段构造（含自 Time 构造）按构造时系统本地时区解释字段（重复/跳过的本地时间
 *   遵循系统 mktime 规则）；
 * - 与 UtcTime 之间的构造按绝对时刻换算（显式转换）；
 * - 偏移算术按绝对时刻平移后按当前系统本地时区重新分解，结果仍为 LocalTime，
 *   跨夏令时切换时仍保持实际经过时长；两实例相减得实际经过的 Timespan。
 *
 * @note 非线程安全。
 */
class PICKUP_API LocalTime {
 public:
  /** @brief 以当前本地时刻初始化 */
  LocalTime() : LocalTime(UtcTimestamp()) {}

  /**
   * @brief 从本地挂钟字段构造
   * @throws std::invalid_argument 任一字段越界（校验规则同 Time）
   * @note 字段按构造时系统本地时区解释为唯一绝对时刻
   */
  explicit LocalTime(int year, int month, int day, int hour = 0, int minute = 0,
                     int second = 0, int millisecond = 0, int microsecond = 0, int nanosecond = 0);

  /** @brief 由绝对时刻按本地时区分解 */
  explicit LocalTime(const Timestamp& timestamp);
  /** @brief 由任意 std::chrono 时间点按本地时区分解 */
  template <class Clock, class Duration>
  explicit LocalTime(const std::chrono::time_point<Clock, Duration>& time_point)
      : LocalTime(Timestamp(time_point)) {}
  /** @brief 由 UTC 时间按绝对时刻换算为等价的本地时间 */
  explicit LocalTime(const UtcTime& time);
  /** @brief 沿用 Time 的挂钟字段并按构造时本地时区解释（不做时刻换算） */
  explicit LocalTime(const Time& time);

  LocalTime(const LocalTime&) noexcept = default;
  LocalTime(LocalTime&&) noexcept = default;
  ~LocalTime() = default;

  LocalTime& operator=(const LocalTime&) noexcept = default;
  LocalTime& operator=(LocalTime&&) noexcept = default;

  LocalTime& operator+=(const Timespan& offset) { return operator=(LocalTime(utcstamp() + offset)); }
  LocalTime& operator-=(const Timespan& offset) { return operator=(LocalTime(utcstamp() - offset)); }

  friend LocalTime operator+(const LocalTime& time, const Timespan& offset) { return LocalTime(time.utcstamp() + offset); }
  friend LocalTime operator+(const Timespan& offset, const LocalTime& time) { return LocalTime(time.utcstamp() + offset); }
  friend LocalTime operator-(const LocalTime& time, const Timespan& offset) { return LocalTime(time.utcstamp() - offset); }
  friend Timespan operator-(const LocalTime& time1, const LocalTime& time2) { return time1.utcstamp() - time2.utcstamp(); }

  friend PICKUP_API bool operator==(const LocalTime& t1, const LocalTime& t2) noexcept;
  friend PICKUP_API bool operator!=(const LocalTime& t1, const LocalTime& t2) noexcept;
  friend PICKUP_API bool operator<(const LocalTime& t1, const LocalTime& t2) noexcept;
  friend PICKUP_API bool operator>(const LocalTime& t1, const LocalTime& t2) noexcept;
  friend PICKUP_API bool operator<=(const LocalTime& t1, const LocalTime& t2) noexcept;
  friend PICKUP_API bool operator>=(const LocalTime& t1, const LocalTime& t2) noexcept;

  /** @brief 转换为 std::chrono::system_clock 时间点（绝对时刻） */
  std::chrono::system_clock::time_point chrono() const { return utcstamp().chrono(); }

  int     year()        const noexcept { return time_.year(); }
  int     month()       const noexcept { return time_.month(); }
  Weekday weekday()     const noexcept { return time_.weekday(); }
  int     day()         const noexcept { return time_.day(); }
  int     hour()        const noexcept { return time_.hour(); }
  int     minute()      const noexcept { return time_.minute(); }
  int     second()      const noexcept { return time_.second(); }
  int     millisecond() const noexcept { return time_.millisecond(); }
  int     microsecond() const noexcept { return time_.microsecond(); }
  int     nanosecond()  const noexcept { return time_.nanosecond(); }

  /** @brief 对象表示的绝对时刻（UTC）
   *  @throws std::overflow_error 结果超出 int64 纳秒范围
   */
  UtcTimestamp utcstamp() const;
  /** @brief 与 utcstamp() 相同的绝对时刻，返回带 LocalTimestamp 标签的副本（兼容旧接口）
   *  @throws std::overflow_error 结果超出 int64 纳秒范围
   */
  LocalTimestamp localstamp() const;
  /** @brief 构造时本挂钟读数相对 UTC 的偏移快照（东区为正），不随时区变更变化 */
  Timespan utcOffset() const;

  /** @brief 返回构造时挂钟字段的无时区快照副本 */
  Time civil() const noexcept { return time_; }

  /** @brief 按本地字段和 strftime 格式串格式化（支持 %3f/%6f/%9f，见 Time::formatted） */
  std::string formatted(const std::string& format) const { return time_.formatted(format); }
  /** @brief 序列化为 ISO-8601 字符串（带本地时区偏移；偏移为 0 时输出 "Z"） */
  std::string toISO8601(bool includeDividers) const;
  /** @brief 格式化为可读字符串（参数同 Time::toString） */
  std::string toString(bool includeDate, bool includeTime,
                       bool includeSeconds = true, bool use24HourClock = true) const {
    return time_.toString(includeDate, includeTime, includeSeconds, use24HourClock);
  }

  /** @brief 交换两个实例 */
  void swap(LocalTime& other) noexcept {
    std::swap(timestamp_, other.timestamp_);
    time_.swap(other.time_);
    offset_.swap(other.offset_);
  }

 private:
  void initializeFromLocalFields(const Time& fields);
  void updateLocalView();

  Timestamp timestamp_;  ///< 唯一绝对时刻
  Time time_;            ///< 构造时的本地挂钟字段快照
  Timespan offset_;      ///< 构造时本地相对 UTC 的偏移快照
};

inline void swap(Time& t1, Time& t2) noexcept { t1.swap(t2); }
inline void swap(UtcTime& t1, UtcTime& t2) noexcept { t1.swap(t2); }
inline void swap(LocalTime& t1, LocalTime& t2) noexcept { t1.swap(t2); }

}  // namespace time
}  // namespace pickup
