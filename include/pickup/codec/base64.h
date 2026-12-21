#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "pickup/utils/platform.h"

namespace pickup {
namespace codec {
namespace base64 {

/** @brief URL 安全编码的严格解码与编码说明
 *
 * 解码接口分两档：
 * - decode / decodeStrict 对应不同容错级别：
 *   协议解析、配置传输等场景请使用 decodeStrict；
 *   decode 为宽松接口，仅用于展示/日志等可容忍脏输入的场景。
 */

/**
 * @brief 将原始字节串编码为 Base64 字符串
 * @param input 输入数据指针
 * @param len   输入数据的字节长度
 * @return Base64 编码字符串
 */
[[nodiscard]] PICKUP_API std::string encode(unsigned char const* input, size_t len);

/**
 * @brief 将字符串编码为 Base64 字符串
 * @param input 输入字符串
 * @return Base64 编码字符串
 */
[[nodiscard]] inline std::string encode(std::string const& input) {
  return encode(reinterpret_cast<const unsigned char*>(input.data()), input.size());
}

/**
 * @brief 将 Base64 字符串解码为原始字节串（宽松模式）
 * @param input Base64 编码的输入字符串
 * @return 解码后的原始字节串
 * @warning 宽松模式：遇到非法字符或 '=' 即停止，返回已成功解码的前缀，
 *          不校验长度/填充/规范位。协议解析等场景请使用 decodeStrict()。
 */
[[nodiscard]] PICKUP_API std::string decode(std::string const& input);

/**
 * @brief 严格解码 Base64 字符串
 * @param input Base64 输入（允许空串）
 * @return 成功返回解码结果；长度不是 4 的倍数、含非法字符、填充位置/数量
 *         非法或末尾填充位非零时返回 std::nullopt
 */
[[nodiscard]] PICKUP_API std::optional<std::string> decodeStrict(std::string_view input);

/**
 * @brief 将 URL 安全 Base64 字符串转换为标准 Base64 字符串
 * @param input URL 安全 Base64 编码字符串（使用 - 和 _ 代替 + 和 /）
 * @return 标准 Base64 编码字符串
 */
[[nodiscard]] PICKUP_API std::string fromUrlSafe(const std::string& input);

/**
 * @brief 将标准 Base64 字符串转换为 URL 安全 Base64 字符串
 * @param input 标准 Base64 编码字符串
 * @return URL 安全 Base64 编码字符串（使用 - 和 _ 代替 + 和 /）
 */
[[nodiscard]] PICKUP_API std::string toUrlSafe(const std::string& input);

}  // namespace base64
}  // namespace codec
}  // namespace pickup
