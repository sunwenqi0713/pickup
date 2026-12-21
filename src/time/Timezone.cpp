#include "pickup/time/Timezone.h"

#include <cstdint>
#include <ctime>
#include <string>
#include <utility>

#if defined(_WIN32) || defined(_WIN64)
#include <windows.h>
#endif

namespace pickup {
namespace time {

namespace {

#if defined(_WIN32) || defined(_WIN64)

struct LocalZoneInfo {
  std::string name;
  int64_t standardOffsetSeconds = 0;
  int64_t totalOffsetSeconds = 0;
};

std::string wideToUtf8(const wchar_t* wname) {
  if (wname == nullptr || wname[0] == L'\0') return {};
  const int len = WideCharToMultiByte(CP_UTF8, 0, wname, -1, nullptr, 0, nullptr, nullptr);
  if (len <= 1) return {};
  std::string out(static_cast<size_t>(len - 1), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wname, -1, out.data(), len, nullptr, nullptr);
  return out;
}

// 从系统读取本地时区名称与标准/当前偏移（单位：秒，东区为正）
LocalZoneInfo queryLocalZone() {
  LocalZoneInfo info;
  TIME_ZONE_INFORMATION tzi{};
  const DWORD res = GetTimeZoneInformation(&tzi);
  const bool isDst = (res == TIME_ZONE_ID_DAYLIGHT);

  const int64_t bias = static_cast<int64_t>(tzi.Bias);
  const int64_t standardBias = bias + static_cast<int64_t>(tzi.StandardBias);
  const int64_t activeBias = bias + static_cast<int64_t>(isDst ? tzi.DaylightBias : tzi.StandardBias);

  // Windows: UTC = 本地时间 + bias(分钟)，因此本地相对 UTC 的偏移取负
  info.standardOffsetSeconds = -standardBias * 60;
  info.totalOffsetSeconds = -activeBias * 60;

  const wchar_t* wname = isDst ? tzi.DaylightName : tzi.StandardName;
  info.name = wideToUtf8(wname);
  if (info.name.empty()) info.name = "Local";
  return info;
}

#else

struct LocalZoneInfo {
  std::string name;
  bool dstActive = false;
};

std::string posixZoneName(const std::tm& tm) {
#if defined(__linux__) || defined(__APPLE__) || defined(__FreeBSD__) || defined(__NetBSD__) || \
    defined(__OpenBSD__)
  if (tm.tm_zone != nullptr && tm.tm_zone[0] != '\0') return tm.tm_zone;
#endif
  const char* fallback = tzname[tm.tm_isdst > 0 ? 1 : 0];
  return (fallback != nullptr) ? std::string(fallback) : std::string{};
}

LocalZoneInfo queryLocalZone() {
  LocalZoneInfo info;
  const std::time_t now = std::time(nullptr);
  std::tm tmBuf{};
  if (localtime_r(&now, &tmBuf) == nullptr) return info;
  info.name = posixZoneName(tmBuf);
  info.dstActive = tmBuf.tm_isdst > 0;
  return info;
}

#endif

}  // namespace

Timezone::Timezone() {
#if defined(_WIN32) || defined(_WIN64)
  const LocalZoneInfo info = queryLocalZone();
  name_ = info.name;
  offset_ = Timespan(info.standardOffsetSeconds * 1000000000LL);
  dstoffset_ = Timespan((info.totalOffsetSeconds - info.standardOffsetSeconds) * 1000000000LL);
#else
  const Timestamp now(Timestamp::utc());
  const LocalTime lt(now);
  // 将本地挂钟字段按 UTC 解释即得到 now + 本地总偏移，两者之差为当前总偏移
  const int64_t totalNs = lt.utcstamp().total() - now.total();

  const LocalZoneInfo info = queryLocalZone();
  name_ = info.name.empty() ? std::string("Local") : info.name;

  // POSIX 没有跨平台的标准偏移查询接口：当前处于夏令时时按常见 1 小时修正拆分
  // 基准偏移与夏令时附加偏移（offset_ + dstoffset_ 始终等于当前真实总偏移）。
  const int64_t dstNs = info.dstActive ? 3600LL * 1000000000LL : 0;
  offset_ = Timespan(totalNs - dstNs);
  dstoffset_ = Timespan(dstNs);
#endif
}

void Timezone::swap(Timezone& other) noexcept {
  using std::swap;
  swap(name_, other.name_);
  offset_.swap(other.offset_);
  dstoffset_.swap(other.dstoffset_);
}

}  // namespace time
}  // namespace pickup
