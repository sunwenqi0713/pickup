#include <iostream>

#include "pickup/buffer/ByteBuffer.h"
#include "pickup/codec/base64.h"
#include "pickup/time/Time.h"
#include "pickup/utils/StringUtils.h"

int main() {
  using namespace pickup;

  if (utils::toUpper("pickup") != "PICKUP") {
    return 1;
  }

  buffer::ByteBuffer buffer("ab");
  buffer.append("cd");
  if (buffer.toStringView() != "abcd") {
    return 2;
  }

  const auto time = time::Time::tryFromISO8601("2024-01-15T10:30:00Z");
  if (!time || time->year() != 2024 || time->hour() != 10) {
    return 3;
  }

  const auto decoded = codec::base64::decodeStrict("cGlja3Vw");
  if (!decoded || *decoded != "pickup") {
    return 4;
  }

  std::cout << "pickup consumer ok\n";
  return 0;
}
