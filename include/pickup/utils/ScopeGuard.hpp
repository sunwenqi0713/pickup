#pragma once

#include <utility>

namespace pickup {
namespace utils {

/**
 * @brief RAII 作用域守卫，离开作用域时自动执行清理函数
 * @tparam F 清理函数类型
 *
 * @code
 * void foo() {
 *   int* p = new int(42);
 *   auto guard = makeGuard([&]() { delete p; });
 *   // ... 使用 p ...
 * }  // 自动调用 delete p
 * @endcode
 */
template <typename F>
class ScopeGuard final {
 public:
  explicit ScopeGuard(F&& exitFunc) : exitFunc_(std::forward<F>(exitFunc)) {}

  ScopeGuard(ScopeGuard&& other) noexcept
      : exitFunc_(std::move(other.exitFunc_)), execute_(std::exchange(other.execute_, false)) {}

  ~ScopeGuard() {
    if (execute_) {
      exitFunc_();
    }
  }

  /** @brief 释放守卫，不再执行清理函数 */
  void release() noexcept { execute_ = false; }

  ScopeGuard(const ScopeGuard&) = delete;
  ScopeGuard& operator=(const ScopeGuard&) = delete;
  ScopeGuard& operator=(ScopeGuard&&) = delete;

 private:
  F exitFunc_;
  bool execute_{true};
};

/**
 * @brief 创建作用域守卫
 * @param f 清理函数（通常是 lambda）
 * @return ScopeGuard 对象
 */
template <typename F>
[[nodiscard]] ScopeGuard<F> makeGuard(F&& f) {
  return ScopeGuard<F>(std::forward<F>(f));
}

}  // namespace utils
}  // namespace pickup

/** @brief 便利宏（统一使用 PICKUP_ 前缀避免污染全局宏命名空间） */
#define PICKUP_CONCAT_IMPL(a, b) a##b
#define PICKUP_CONCAT(a, b) PICKUP_CONCAT_IMPL(a, b)

/**
 * @brief 创建作用域保护对象，自动执行清理函数
 * @param cleanup_expr 清理表达式（lambda 或函数）
 *
 * 示例：
 *   PICKUP_SCOPE_GUARD([&]() { delete ptr; });
 *   PICKUP_SCOPE_GUARD([&]() { fclose(file); });
 */
#define PICKUP_SCOPE_GUARD(cleanup_expr) \
  auto PICKUP_CONCAT(pickup_scope_guard_, __LINE__) = pickup::utils::makeGuard(cleanup_expr)

/**
 * @brief 创建具名作用域保护对象，可通过名称释放
 * @param name 保护对象名称
 * @param cleanup_expr 清理表达式
 *
 * 示例：
 *   PICKUP_NAMED_SCOPE_GUARD(guard, [&]() { resource.release(); });
 *   // ... 某些条件下提前释放
 *   guard.release();
 */
#define PICKUP_NAMED_SCOPE_GUARD(name, cleanup_expr) auto name = pickup::utils::makeGuard(cleanup_expr)

/** @deprecated 兼容旧名称，请改用 PICKUP_ 前缀版本（后续版本移除） */
#define CONCAT_IMPL(a, b) PICKUP_CONCAT_IMPL(a, b)
#define CONCAT(a, b) PICKUP_CONCAT(a, b)
/** @deprecated 兼容旧名称，请改用 PICKUP_SCOPE_GUARD */
#define SCOPE_GUARD(cleanup_expr) PICKUP_SCOPE_GUARD(cleanup_expr)
/** @deprecated 兼容旧名称，请改用 PICKUP_NAMED_SCOPE_GUARD */
#define NAMED_SCOPE_GUARD(name, cleanup_expr) PICKUP_NAMED_SCOPE_GUARD(name, cleanup_expr)
