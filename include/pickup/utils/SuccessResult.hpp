#pragma once

#include <optional>
#include <utility>

namespace pickup {
namespace utils {

/**
 * @brief 只表达成功/失败并携带成功值的结果类型
 *
 * 与通用 Result<Status, Value> 不同，本类不依赖状态码约定：
 * - 成功：内部持有值（std::optional engaged）
 * - 失败：内部不持有值
 *
 * @tparam Value 与成功结果关联的值的类型。
 */
template <typename Value>
class SuccessResult {
 public:
  /**
   * @brief 创建成功结果并关联一个值。
   * @param value 要与结果关联的值。
   * @return 包含值的成功结果。
   */
  [[nodiscard]] static SuccessResult success(Value value) {
    return SuccessResult(std::move(value));
  }

  /**
   * @brief 创建失败结果。
   * @return 失败结果（无关联值）。
   */
  [[nodiscard]] static SuccessResult failure() { return SuccessResult(); }

  /**
   * @brief 从成功状态与值构造（兼容旧接口）
   * @param succeeded true 表示成功并持有 value；false 表示失败
   * @param value     关联值（仅 succeeded 为 true 时保存）
   */
  SuccessResult(bool succeeded, Value value)
      : value_(succeeded ? std::optional<Value>(std::move(value)) : std::nullopt) {}

  SuccessResult(const SuccessResult&) = default;
  SuccessResult(SuccessResult&&) noexcept = default;
  SuccessResult& operator=(const SuccessResult&) = default;
  SuccessResult& operator=(SuccessResult&&) noexcept = default;

  /**
   * @brief 检查结果状态是否为成功。
   * @return 成功（持有关联值）返回 true，否则返回 false。
   */
  [[nodiscard]] bool isSuccess() const noexcept { return value_.has_value(); }

  /** @brief 返回关联值（仅在成功时安全调用） */
  [[nodiscard]] Value& value() { return *value_; }

  /** @brief 返回关联值的常量引用（仅在成功时安全调用） */
  [[nodiscard]] const Value& value() const { return *value_; }

  /**
   * @brief 安全获取关联值，失败时返回默认值
   * @param defaultValue 失败时返回的默认值
   * @return 成功时返回关联值，失败时返回 defaultValue
   */
  template <typename DefaultType>
  [[nodiscard]] Value valueOr(DefaultType&& defaultValue) const {
    return value_.has_value() ? *value_ : static_cast<Value>(std::forward<DefaultType>(defaultValue));
  }

 private:
  explicit SuccessResult(Value value) : value_(std::move(value)) {}
  SuccessResult() = default;

  std::optional<Value> value_;
};

}  // namespace utils
}  // namespace pickup
