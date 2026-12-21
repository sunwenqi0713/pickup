#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "pickup/utils/platform.h"

namespace pickup {
namespace codec {
namespace url {

/** @brief URL 编解码接口说明
 *
 * - encode/decode 遵循 RFC 3986：仅保留 unreserved 字符（字母、数字、-_.~），
 *   其余字节编码为 %XX（大写十六进制）；空格编码为 %20；'+' 按普通字符处理，
 *   decode() 不把 '+' 当作空格。
 * - decodeStrict() 要求每个 '%' 后跟两位十六进制字符，否则返回 std::nullopt。
 * - decode() 为宽松接口：非法或不完整的 '%' 序列按字面保留，仅用于展示/日志；
 *   协议解析请使用 decodeStrict()。
 * - formEncode()/formDecode() 提供 application/x-www-form-urlencoded 语义：
 *   空格 ↔ '+'，'+' 编码为 %2B。
 */

/**
 * @brief 将字符串按 RFC 3986 进行百分号编码
 * @param input 输入字符串
 * @return 编码后的字符串
 */
[[nodiscard]] PICKUP_API std::string encode(const std::string& input);

/**
 * @brief 解码百分号编码字符串（宽松模式，'+' 保持为 '+'）
 * @param input 输入字符串
 * @return 解码后的字符串；非法 '%' 序列原样保留
 */
[[nodiscard]] PICKUP_API std::string decode(std::string_view input);

/**
 * @brief 严格解码百分号编码字符串（'+' 保持为 '+'）
 * @param input 输入字符串
 * @return 解码结果；存在非法或不完整的 '%' 转义时返回 std::nullopt
 */
[[nodiscard]] PICKUP_API std::optional<std::string> decodeStrict(std::string_view input);

/**
 * @brief 表单编码（空格编码为 '+'，'+' 编码为 %2B）
 */
[[nodiscard]] PICKUP_API std::string formEncode(const std::string& input);

/**
 * @brief 严格表单解码（'+' 解码为空格，% 转义必须完整合法）
 */
[[nodiscard]] PICKUP_API std::optional<std::string> formDecode(std::string_view input);

}  // namespace url
}  // namespace codec
}  // namespace pickup
