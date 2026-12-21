#include "pickup/utils/FileUtils.h"

#include <cstdio>
#include <fstream>

namespace pickup {
namespace utils {

bool fileExists(const std::string& filePath) {
  std::ifstream is(filePath);
  return is.good();
}

bool removeFile(const std::string& filePath) {
  if (!fileExists(filePath)) {
    return false;
  }

  return std::remove(filePath.c_str()) == 0;
}

}  // namespace utils
}  // namespace pickup
