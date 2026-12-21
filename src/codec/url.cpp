#include "pickup/codec/url.h"

#include <cctype>

namespace pickup {
namespace codec {
namespace url {

namespace {

// 将十六进制字符转换为数值，非法字符返回 -1
int hexToValue(unsigned char x) {
  if (x >= '0' && x <= '9') return x - '0';
  if (x >= 'A' && x <= 'F') return x - 'A' + 10;
  if (x >= 'a' && x <= 'f') return x - 'a' + 10;
  return -1;
}

bool isUnreserved(unsigned char ch) {
  return std::isalnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '~';
}

// 通用解码：strict=true 时非法/不完整转义返回 nullopt；否则按字面保留
std::optional<std::string> decodeImpl(std::string_view input, bool strict, bool plusAsSpace) {
  std::string result;
  result.reserve(input.size());

  for (size_t i = 0; i < input.size(); ++i) {
    const unsigned char ch = static_cast<unsigned char>(input[i]);
    if (ch == '%') {
      if (i + 2 >= input.size()) {
        if (strict) return std::nullopt;
        result.push_back('%');
        continue;
      }
      const int hi = hexToValue(static_cast<unsigned char>(input[i + 1]));
      const int lo = hexToValue(static_cast<unsigned char>(input[i + 2]));
      if (hi < 0 || lo < 0) {
        if (strict) return std::nullopt;
        result.push_back('%');
        continue;
      }
      result.push_back(static_cast<char>((hi << 4) + lo));
      i += 2;
    } else if (plusAsSpace && ch == '+') {
      result.push_back(' ');
    } else {
      result.push_back(static_cast<char>(ch));
    }
  }
  return result;
}

}  // namespace

std::string encode(const std::string& input) {
  std::string result;
  result.reserve(input.length() * 3);

  static const char kHexTable[] = "0123456789ABCDEF";
  for (unsigned char ch : input) {
    if (isUnreserved(ch)) {
      result += static_cast<char>(ch);
    } else {
      result += '%';
      result += kHexTable[(ch >> 4) & 0x0F];
      result += kHexTable[ch & 0x0F];
    }
  }
  return result;
}

std::string decode(std::string_view input) {
  return decodeImpl(input, false, false).value();
}

std::optional<std::string> decodeStrict(std::string_view input) {
  return decodeImpl(input, true, false);
}

std::string formEncode(const std::string& input) {
  std::string result;
  result.reserve(input.length() * 3);

  static const char kHexTable[] = "0123456789ABCDEF";
  for (unsigned char ch : input) {
    if (isUnreserved(ch)) {
      result += static_cast<char>(ch);
    } else if (ch == ' ') {
      result += '+';
    } else {
      result += '%';
      result += kHexTable[(ch >> 4) & 0x0F];
      result += kHexTable[ch & 0x0F];
    }
  }
  return result;
}

std::optional<std::string> formDecode(std::string_view input) {
  return decodeImpl(input, true, true);
}

}  // namespace url
}  // namespace codec
}  // namespace pickup
