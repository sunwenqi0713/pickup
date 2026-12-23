#include "pickup/time/Time.h"

#include <cstdint>
#include <cstdio>
#include <ctime>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>

namespace pickup {
namespace time {

namespace {

// 允许的年份范围（受 int64 纳秒 Timestamp 表示范围限制）
constexpr int kMinYear = 1678;
constexpr int kMaxYear = 2262;

constexpr const char* kMonthShort[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                       "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
constexpr const char* kMonthLong[] = {"January", "February", "March",     "April",
                                      "May",     "June",     "July",      "August",
                                      "September", "October", "November", "December"};
constexpr const char* kWeekdayShort[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
constexpr const char* kWeekdayLong[] = {"Sunday",   "Monday", "Tuesday", "Wednesday",
                                        "Thursday", "Friday", "Saturday"};

bool isLeapYear(int year) noexcept {
  return (year % 400 == 0) || ((year % 100 != 0) && (year % 4 == 0));
}

int daysInMonth(int year, int month) noexcept {
  static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month < 1 || month > 12) return 0;
  if (month == 2 && isLeapYear(year)) return 29;
  return kDays[month - 1];
}

// 将秒与亚秒分量合成为纳秒时间戳，越界抛出 overflow_error
int64_t checkedTimestampNs(int64_t seconds, int millisecond, int microsecond, int nanosecond) {
  constexpr int64_t kNsPerSecond = 1000000000LL;
  constexpr int64_t kMax = std::numeric_limits<int64_t>::max();
  constexpr int64_t kMin = std::numeric_limits<int64_t>::min();
  // 截断除法得到可表示的整秒范围；负数方向需额外允许再前一秒，用亚秒分量补足到 kMin
  constexpr int64_t kMaxSecond = kMax / kNsPerSecond;  // 9223372036
  constexpr int64_t kMinSecond = kMin / kNsPerSecond;  // -9223372036
  // sec == kMinSecond - 1 时 base 会下溢 int64，所需最小亚秒值
  constexpr int64_t kMinCarry = kNsPerSecond + (kMin % kNsPerSecond);  // 145224192

  const int64_t sub = static_cast<int64_t>(millisecond) * 1000000LL +
                      static_cast<int64_t>(microsecond) * 1000LL + nanosecond;
  if (seconds > kMaxSecond || seconds < kMinSecond - 1) {
    throw std::overflow_error("Time: timestamp out of int64 nanosecond range");
  }
  if (seconds == kMinSecond - 1) {
    if (sub < kMinCarry) {
      throw std::overflow_error("Time: timestamp out of int64 nanosecond range");
    }
    return kMin + (sub - kMinCarry);
  }

  const int64_t base = seconds * kNsPerSecond;  // 此时 base 一定落在 int64 范围内
  if (base > kMax - sub) {
    throw std::overflow_error("Time: timestamp out of int64 nanosecond range");
  }
  return base + sub;
}

// Sakamoto 算法，返回 0–6（0 = 周日）
int weekdayOf(int year, int month, int day) noexcept {
  static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  int y = year;
  if (month < 3) --y;
  return (y + y / 4 - y / 100 + y / 400 + t[month - 1] + day) % 7;
}

int dayOfYear(int year, int month, int day) noexcept {
  static const int cum[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
  int doy = cum[month - 1] + day - 1;
  if (month > 2 && isLeapYear(year)) ++doy;
  return doy;
}

// 安全拆分时间戳为整秒与正亚秒（[0, 1e9)），避免 floor 除法后再乘 1e9 时溢出 int64_t
struct SplitTimestamp {
  int64_t seconds;
  int64_t sub;
};

SplitTimestamp splitTimestamp(int64_t total) noexcept {
  int64_t seconds = total / 1000000000ll;
  int64_t sub = total % 1000000000ll;
  if (sub < 0) {
    sub += 1000000000ll;
    --seconds;
  }
  return {seconds, sub};
}

// 公历日期到 Unix 纪元天数的换算（Howard Hinnant days_from_civil），
// 不依赖 mktime/timegm 对 1970 年之前或平台范围外日期的支持差异。
int64_t daysFromCivil(int year, unsigned month, unsigned day) noexcept {
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned doy =
      (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
}

// 将挂钟字段按 UTC 解释为自 Unix 纪元起的秒数（全平台一致，不依赖 CRT 范围）
int64_t wallClockSeconds(int year, int month, int day, int hour, int minute, int second) noexcept {
  const int64_t days = daysFromCivil(year, static_cast<unsigned>(month),
                                     static_cast<unsigned>(day));
  return days * 86400LL + static_cast<int64_t>(hour) * 3600LL +
         static_cast<int64_t>(minute) * 60LL + static_cast<int64_t>(second);
}

// Unix 纪元天数到公历日期的换算（Howard Hinnant civil_from_days 的逆运算）
struct CivilDate {
  int year;
  unsigned month;
  unsigned day;
};

CivilDate civilFromDays(int64_t z) noexcept {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int y = static_cast<int>(yoe) + static_cast<int>(era) * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  const unsigned d = doy - (153 * mp + 2) / 5 + 1;
  const unsigned m = mp + (mp < 10 ? 3 : -9);
  return {y + (m <= 2), m, d};
}

std::tm toTm(int year, int month, int day, int hour, int minute, int second) noexcept {
  std::tm t{};
  t.tm_year = year - 1900;
  t.tm_mon = month - 1;
  t.tm_mday = day;
  t.tm_hour = hour;
  t.tm_min = minute;
  t.tm_sec = second;
  t.tm_isdst = -1;
  return t;
}

std::tm localtimeOf(time_t seconds) noexcept {
  std::tm r{};
#if defined(_WIN32) || defined(_WIN64)
  localtime_s(&r, &seconds);
#else
  localtime_r(&seconds, &r);
#endif
  return r;
}

// 格式化 UTC 偏移，如 "+08:00" / "-0500" / "Z"
std::string formatOffset(int offsetSeconds, bool includeDivider) {
  if (offsetSeconds == 0) return "Z";
  const char sign = (offsetSeconds < 0) ? '-' : '+';
  int absMinutes = (offsetSeconds < 0 ? -offsetSeconds : offsetSeconds) / 60;
  char buffer[8];
  if (includeDivider)
    std::snprintf(buffer, sizeof(buffer), "%c%02d:%02d", sign, absMinutes / 60, absMinutes % 60);
  else
    std::snprintf(buffer, sizeof(buffer), "%c%02d%02d", sign, absMinutes / 60, absMinutes % 60);
  return buffer;
}

std::string formatISOBody(const Time& time, int offsetSeconds, bool includeDividers) {
  char buffer[64];
  if (includeDividers) {
    std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02dT%02d:%02d:%02d.%03d",
                  time.year(), time.month(), time.day(), time.hour(), time.minute(),
                  time.second(), time.millisecond());
  } else {
    std::snprintf(buffer, sizeof(buffer), "%04d%02d%02dT%02d%02d%02d.%03d",
                  time.year(), time.month(), time.day(), time.hour(), time.minute(),
                  time.second(), time.millisecond());
  }
  return std::string(buffer) + formatOffset(offsetSeconds, includeDividers);
}

// 预替换亚秒扩展 token（%3f/%6f/%9f）为小数秒的前 N 位数字，其余格式符原样
// 留给 strftime。%% 视为 strftime 的字面量转义，其后的字符不参与 token 识别。
std::string expandSubsecond(const std::string& format, int millisecond,
                            int microsecond, int nanosecond) {
  const long long subNs =
      millisecond * 1000000LL + microsecond * 1000LL + nanosecond;

  std::string out;
  out.reserve(format.size() + 16);
  for (size_t i = 0; i < format.size(); ++i) {
    if (format[i] != '%') {
      out += format[i];
      continue;
    }
    const char next = (i + 1 < format.size()) ? format[i + 1] : '\0';
    if (next == '%') {  // %% 转义整体保留，跳过其后字符的 token 识别
      out += "%%";
      ++i;
      continue;
    }
    if ((next == '3' || next == '6' || next == '9') && (i + 2 < format.size()) &&
        format[i + 2] == 'f') {
      const int digits = next - '0';
      const long long value = subNs / (digits == 3 ? 1000000 : digits == 6 ? 1000 : 1);
      char buf[16];
      std::snprintf(buf, sizeof(buf), "%0*lld", digits, value);
      out += buf;
      i += 2;
      continue;
    }
    out += '%';  // 其它格式符：保留 '%'，后续字符照常交给 strftime
  }
  return out;
}

void validateComponent(bool ok, const char* message) {
  if (!ok) throw std::invalid_argument(message);
}

}  // namespace

// ============================================================
// Time：无时区语义的挂钟字段值类型
// ============================================================

Time::Time() noexcept
    : year_(1970), month_(1), weekday_(weekdayOf(1970, 1, 1)), day_(1),
      hour_(0), minute_(0), second_(0), millisecond_(0), microsecond_(0), nanosecond_(0) {}

Time::Time(int year, int month, int day, int hour, int minute, int second,
           int millisecond, int microsecond, int nanosecond) {
  validateComponent(year >= kMinYear && year <= kMaxYear, "Year is out of representable range [1678, 2262]!");
  validateComponent(month >= 1 && month <= 12, "Month value is limited in range from 1 to 12!");
  validateComponent(day >= 1 && day <= daysInMonth(year, month), "Day is out of range for the given month!");
  validateComponent(hour >= 0 && hour <= 23, "Hour value is limited in range from 0 to 23!");
  validateComponent(minute >= 0 && minute <= 59, "Minute value is limited in range from 0 to 59!");
  validateComponent(second >= 0 && second <= 59, "Second value is limited in range from 0 to 59!");
  validateComponent(millisecond >= 0 && millisecond <= 999, "Millisecond value is limited in range from 0 to 999!");
  validateComponent(microsecond >= 0 && microsecond <= 999, "Microsecond value is limited in range from 0 to 999!");
  validateComponent(nanosecond >= 0 && nanosecond <= 999, "Nanosecond value is limited in range from 0 to 999!");

  year_ = year;
  month_ = month;
  weekday_ = weekdayOf(year, month, day);
  day_ = day;
  hour_ = hour;
  minute_ = minute;
  second_ = second;
  millisecond_ = millisecond;
  microsecond_ = microsecond;
  nanosecond_ = nanosecond;
}

Time::Time(const Timestamp& timestamp) {
  const SplitTimestamp split = splitTimestamp(timestamp.total());
  const int64_t sub = split.sub;

  // 纯公历换算，不依赖 CRT gmtime 对 1970 年前或极端时间的支持
  int64_t days = split.seconds / 86400LL;
  int64_t secondOfDay = split.seconds % 86400LL;
  if (secondOfDay < 0) {
    secondOfDay += 86400LL;
    --days;
  }
  const CivilDate date = civilFromDays(days);
  year_ = date.year;
  month_ = static_cast<int>(date.month);
  weekday_ = static_cast<int>(((days + 4) % 7 + 7) % 7);
  day_ = static_cast<int>(date.day);
  hour_ = static_cast<int>(secondOfDay / 3600LL);
  minute_ = static_cast<int>((secondOfDay % 3600LL) / 60LL);
  second_ = static_cast<int>(secondOfDay % 60LL);
  millisecond_ = static_cast<int>(sub / 1000000);
  microsecond_ = static_cast<int>((sub / 1000) % 1000);
  nanosecond_ = static_cast<int>(sub % 1000);
}

UtcTimestamp Time::utcstamp() const {
  // 字段按 UTC 解释（纯公历日期换算，不依赖 CRT 的 timegm/_mkgmtime 范围）
  const int64_t seconds = wallClockSeconds(year_, month_, day_, hour_, minute_, second_);
  const int64_t ns = checkedTimestampNs(seconds, millisecond_, microsecond_, nanosecond_);
  return UtcTimestamp(Timestamp(ns));
}

LocalTimestamp Time::localstamp() const {
  std::tm t = toTm(year_, month_, day_, hour_, minute_, second_);
  const time_t seconds = std::mktime(&t);
  const int64_t ns = checkedTimestampNs(seconds, millisecond_, microsecond_, nanosecond_);
  return LocalTimestamp(Timestamp(ns));
}

std::string Time::formatted(const std::string& format) const {
  const std::string expanded = expandSubsecond(format, millisecond_, microsecond_, nanosecond_);
  std::tm t = toTm(year_, month_, day_, hour_, minute_, second_);
  t.tm_wday = weekday_;
  t.tm_yday = dayOfYear(year_, month_, day_);
  char buffer[256];
  const size_t n = std::strftime(buffer, sizeof(buffer), expanded.c_str(), &t);
  return (n > 0) ? std::string(buffer, n) : std::string{};
}

std::string Time::toISO8601(bool includeDividers) const {
  return formatISOBody(*this, 0, includeDividers);
}

std::string Time::toString(bool includeDate, bool includeTime,
                           bool includeSeconds, bool use24HourClock) const {
  char buf[64] = {};
  char* p = buf;
  const char* const end = buf + sizeof(buf);

  if (includeDate) {
    p += std::snprintf(p, static_cast<size_t>(end - p), "%d %s %d",
                       day_, kMonthShort[month_ - 1], year_);
    if (includeTime) *p++ = ' ';
  }

  if (includeTime) {
    const int h = use24HourClock ? hour_ : (hour_ % 12 == 0 ? 12 : hour_ % 12);
    p += std::snprintf(p, static_cast<size_t>(end - p), "%02d:%02d", h, minute_);
    if (includeSeconds)
      p += std::snprintf(p, static_cast<size_t>(end - p), ":%02d", second_);
    if (!use24HourClock)
      p += std::snprintf(p, static_cast<size_t>(end - p), "%s", hour_ >= 12 ? "pm" : "am");
  }

  return buf;
}

std::string Time::getMonthName(int month, bool abbreviated) {
  const int index = ((month - 1) % 12 + 12) % 12;
  return abbreviated ? kMonthShort[index] : kMonthLong[index];
}

std::string Time::getWeekdayName(int day, bool abbreviated) {
  const int index = (day % 7 + 7) % 7;
  return abbreviated ? kWeekdayShort[index] : kWeekdayLong[index];
}

std::optional<UtcTime> Time::tryFromISO8601(const std::string& iso) {
  const std::string_view s(iso);
  size_t pos = 0;

  auto parseDigits = [&s](size_t& p, size_t count, int& out) -> bool {
    if (p + count > s.size()) return false;
    int value = 0;
    for (size_t i = 0; i < count; ++i) {
      const char c = s[p + i];
      if (c < '0' || c > '9') return false;
      value = value * 10 + (c - '0');
    }
    p += count;
    out = value;
    return true;
  };
  auto expectChar = [&s](size_t& p, char expected) -> bool {
    if (p >= s.size() || s[p] != expected) return false;
    ++p;
    return true;
  };
  const auto inRange = [](int v, int lo, int hi) { return v >= lo && v <= hi; };

  int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;

  // 扩展格式 YYYY-MM-DDTHH:MM:SS 或紧凑格式 YYYYMMDDTHHMMSS
  const bool extended = (s.size() >= 5 && s[4] == '-');
  if (!parseDigits(pos, 4, year)) return std::nullopt;
  if (extended) {
    if (!expectChar(pos, '-')) return std::nullopt;
    if (!parseDigits(pos, 2, month)) return std::nullopt;
    if (!expectChar(pos, '-')) return std::nullopt;
    if (!parseDigits(pos, 2, day)) return std::nullopt;
    if (!expectChar(pos, 'T')) return std::nullopt;
    if (!parseDigits(pos, 2, hour)) return std::nullopt;
    if (!expectChar(pos, ':')) return std::nullopt;
    if (!parseDigits(pos, 2, minute)) return std::nullopt;
    if (!expectChar(pos, ':')) return std::nullopt;
    if (!parseDigits(pos, 2, second)) return std::nullopt;
  } else {
    if (!parseDigits(pos, 2, month)) return std::nullopt;
    if (!parseDigits(pos, 2, day)) return std::nullopt;
    if (!expectChar(pos, 'T')) return std::nullopt;
    if (!parseDigits(pos, 2, hour)) return std::nullopt;
    if (!parseDigits(pos, 2, minute)) return std::nullopt;
    if (!parseDigits(pos, 2, second)) return std::nullopt;
  }

  // 小数秒：.1 ~ .9 位，右侧补 0 到 9 位后映射到 ms/us/ns
  int millisecond = 0, microsecond = 0, nanosecond = 0;
  if (pos < s.size() && s[pos] == '.') {
    ++pos;
    const size_t start = pos;
    while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') ++pos;
    const size_t digits = pos - start;
    if (digits == 0 || digits > 9) return std::nullopt;
    int frac = 0;
    for (size_t i = 0; i < 9; ++i) {
      const int digit = (i < digits) ? (s[start + i] - '0') : 0;
      frac = frac * 10 + digit;
    }
    millisecond = frac / 1000000;
    microsecond = (frac / 1000) % 1000;
    nanosecond = frac % 1000;
  }

  // 时区：Z、±HH、±HHMM、±HH:MM；缺省视为 UTC
  int offsetMinutes = 0;
  if (pos < s.size()) {
    const char c = s[pos++];
    if (c == 'Z') {
      if (pos != s.size()) return std::nullopt;
    } else if (c == '+' || c == '-') {
      const int sign = (c == '+') ? 1 : -1;
      int offsetHour = 0, offsetMinute = 0;
      if (!parseDigits(pos, 2, offsetHour)) return std::nullopt;
      if (pos < s.size()) {
        if (s[pos] == ':') {
          ++pos;
          if (!parseDigits(pos, 2, offsetMinute)) return std::nullopt;
        } else {
          if (!parseDigits(pos, 2, offsetMinute)) return std::nullopt;
        }
      }
      if (pos != s.size()) return std::nullopt;
      if (offsetHour > 23 || offsetMinute > 59) return std::nullopt;
      offsetMinutes = sign * (offsetHour * 60 + offsetMinute);
    } else {
      return std::nullopt;
    }
  }

  // 字段范围与公历日期合法性校验
  if (!inRange(year, kMinYear, kMaxYear) || !inRange(month, 1, 12) ||
      !inRange(day, 1, daysInMonth(year, month)) || !inRange(hour, 0, 23) ||
      !inRange(minute, 0, 59) || !inRange(second, 0, 59)) {
    return std::nullopt;
  }

  int64_t localNs = 0;
  try {
    localNs = UtcTime(year, month, day, hour, minute, second, millisecond, microsecond, nanosecond)
                  .utcstamp()
                  .total();
  } catch (const std::exception&) {
    return std::nullopt;
  }

  // 本地时间减去时区偏移得到 UTC
  const int64_t offsetNs = static_cast<int64_t>(offsetMinutes) * 60LL * 1000000000LL;
  constexpr int64_t kMax = std::numeric_limits<int64_t>::max();
  constexpr int64_t kMin = std::numeric_limits<int64_t>::min();
  if (offsetNs > 0 && localNs < kMin + offsetNs) return std::nullopt;
  if (offsetNs < 0 && localNs > kMax + offsetNs) return std::nullopt;
  const int64_t utcNs = localNs - offsetNs;

  UtcTime result{Timestamp(utcNs)};
  if (result.year() < kMinYear || result.year() > kMaxYear) return std::nullopt;
  return result;
}

UtcTime Time::fromISO8601(const std::string& iso) {
  auto parsed = tryFromISO8601(iso);
  if (!parsed.has_value()) {
    return UtcTime(Timestamp(Timestamp::epoch()));
  }
  return *parsed;
}

void Time::swap(Time& other) noexcept {
  using std::swap;
  swap(year_, other.year_);
  swap(month_, other.month_);
  swap(weekday_, other.weekday_);
  swap(day_, other.day_);
  swap(hour_, other.hour_);
  swap(minute_, other.minute_);
  swap(second_, other.second_);
  swap(millisecond_, other.millisecond_);
  swap(microsecond_, other.microsecond_);
  swap(nanosecond_, other.nanosecond_);
}

// ============================================================
// UtcTime：独立值类型，字段按 UTC 分解
// ============================================================

UtcTime::UtcTime(const LocalTime& time) : UtcTime(time.utcstamp()) {}

// ============================================================
// LocalTime：独立值类型，字段按本地时区分解
// ============================================================

LocalTime::LocalTime(const Timestamp& timestamp) : timestamp_(timestamp) {
  updateLocalView();
}

LocalTime::LocalTime(const UtcTime& time) : LocalTime(time.utcstamp()) {}

LocalTime::LocalTime(int year, int month, int day, int hour, int minute, int second,
                     int millisecond, int microsecond, int nanosecond) {
  const Time fields(year, month, day, hour, minute, second, millisecond, microsecond,
                    nanosecond);
  initializeFromLocalFields(fields);
}

LocalTime::LocalTime(const Time& time) { initializeFromLocalFields(time); }

void LocalTime::initializeFromLocalFields(const Time& fields) {
  std::tm t = toTm(fields.year(), fields.month(), fields.day(), fields.hour(),
                   fields.minute(), fields.second());
  const time_t seconds = std::mktime(&t);
  const int64_t ns = checkedTimestampNs(seconds, fields.millisecond(), fields.microsecond(),
                                        fields.nanosecond());
  timestamp_ = Timestamp(ns);
  updateLocalView();
}

void LocalTime::updateLocalView() {
  const SplitTimestamp split = splitTimestamp(timestamp_.total());
  const std::tm r = localtimeOf(static_cast<time_t>(split.seconds));
  time_ = Time(Time::UncheckedTag{}, r.tm_year + 1900, r.tm_mon + 1, r.tm_wday, r.tm_mday,
               r.tm_hour, r.tm_min, r.tm_sec, static_cast<int>(split.sub / 1000000),
               static_cast<int>((split.sub / 1000) % 1000), static_cast<int>(split.sub % 1000));

  // 偏移 = 挂钟字段按 UTC 解释的秒数 - 实际绝对时刻秒数（含夏令时，随构造时刻确定）
  const int64_t wallSeconds = wallClockSeconds(time_.year(), time_.month(), time_.day(),
                                               time_.hour(), time_.minute(), time_.second());
  const int64_t offsetSeconds = wallSeconds - split.seconds;
  // 合理时区偏移在 ±24h 内；若 CRT 因时间超出其支持范围导致分解失败（字段异常），
  // 回退为 0 偏移而不是做可能溢出的纳秒乘法
  if (offsetSeconds < -86400LL || offsetSeconds > 86400LL) {
    offset_ = Timespan::zero();
  } else {
    offset_ = Timespan(offsetSeconds * 1000000000LL);
  }
}

UtcTimestamp LocalTime::utcstamp() const { return UtcTimestamp(timestamp_); }

LocalTimestamp LocalTime::localstamp() const { return LocalTimestamp(timestamp_); }

Timespan LocalTime::utcOffset() const { return offset_; }

std::string LocalTime::toISO8601(bool includeDividers) const {
  const int offsetSeconds = static_cast<int>(offset_.total() / 1000000000LL);
  return formatISOBody(time_, offsetSeconds, includeDividers);
}

// ============================================================
// 比较运算（逐级比较挂钟字段）
// ============================================================

namespace {

template <typename T>
std::tuple<int, int, int, int, int, int, int, int, int> fieldsOf(const T& t) {
  return std::make_tuple(t.year(), t.month(), t.day(), t.hour(), t.minute(),
                         t.second(), t.millisecond(), t.microsecond(), t.nanosecond());
}

}  // namespace

#define PICKUP_DEFINE_TIME_COMPARISONS(Type)                                                 \
  bool operator==(const Type& t1, const Type& t2) noexcept { return fieldsOf(t1) == fieldsOf(t2); } \
  bool operator!=(const Type& t1, const Type& t2) noexcept { return fieldsOf(t1) != fieldsOf(t2); } \
  bool operator<(const Type& t1, const Type& t2) noexcept { return fieldsOf(t1) < fieldsOf(t2); }   \
  bool operator>(const Type& t1, const Type& t2) noexcept { return fieldsOf(t1) > fieldsOf(t2); }   \
  bool operator<=(const Type& t1, const Type& t2) noexcept { return fieldsOf(t1) <= fieldsOf(t2); } \
  bool operator>=(const Type& t1, const Type& t2) noexcept { return fieldsOf(t1) >= fieldsOf(t2); }

PICKUP_DEFINE_TIME_COMPARISONS(Time)
PICKUP_DEFINE_TIME_COMPARISONS(UtcTime)

#undef PICKUP_DEFINE_TIME_COMPARISONS

// LocalTime 表示唯一绝对时刻（夏令时回拨时相同挂钟字段对应不同时刻），按绝对时刻比较
bool operator==(const LocalTime& t1, const LocalTime& t2) noexcept {
  return t1.timestamp_.total() == t2.timestamp_.total();
}
bool operator!=(const LocalTime& t1, const LocalTime& t2) noexcept {
  return t1.timestamp_.total() != t2.timestamp_.total();
}
bool operator<(const LocalTime& t1, const LocalTime& t2) noexcept {
  return t1.timestamp_.total() < t2.timestamp_.total();
}
bool operator>(const LocalTime& t1, const LocalTime& t2) noexcept {
  return t1.timestamp_.total() > t2.timestamp_.total();
}
bool operator<=(const LocalTime& t1, const LocalTime& t2) noexcept {
  return t1.timestamp_.total() <= t2.timestamp_.total();
}
bool operator>=(const LocalTime& t1, const LocalTime& t2) noexcept {
  return t1.timestamp_.total() >= t2.timestamp_.total();
}

}  // namespace time
}  // namespace pickup
