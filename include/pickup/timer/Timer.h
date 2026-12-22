#pragma once

#include <chrono>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>

#include "pickup/time/DurationCast.h"
#include "pickup/utils/platform.h"
#include "pickup/timer/TimerTask.h"

namespace pickup {
namespace timer {

/**
 * @brief 将 std::function 适配为 TimerTask 的适配器
 */
class TimerTaskAdapter final : public TimerTask {
 public:
  explicit TimerTaskAdapter(std::function<void()> func) : func_(std::move(func)) {}
  void run() final { func_(); }

 private:
  std::function<void()> func_;
};

/**
 * @brief 定时器，支持一次性 / 重复执行的任务调度
 *
 * 内部维护一个专用工作线程，顺序执行到期的任务。
 *
 * 线程与重入：所有任务在同一工作线程上【顺序】执行，单个慢任务会延后其它到期任务。
 * 可在任务内部安全调用 schedule/reschedule/scheduleRepeated/scheduleAtFixedRate/
 * cancel（这些接口在任务执行期间不持锁）；也可在任务内销毁 Timer 对象（例如任务
 * 捕获了 Timer 的拥有者并重置它）——工作线程只持有内部共享状态（Impl），不再访问
 * Timer 对象；销毁后不再触发新任务，正在执行的任务返回后工作线程自行退出。
 * 但【不可】在任务内调用 stop()（会等待自身退出，故抛出 std::runtime_error）。
 *
 * @note 调度接口的时长参数仅接受非 bool、宽度不超过 64 位的整型 Rep 与标准时长
 *       单位（nano/micro/milli/seconds/minutes/hours）；浮点 Rep 或自定义 Period
 *       在编译期由 static_assert 拒绝。
 * @note 所有调度接口的 delay/period 必须非负（重复任务的 period 必须大于 0），
 *       且不得使时间点溢出；违反时抛出 std::invalid_argument。task 为空指针或
 *       函数对象为空同样抛出 std::invalid_argument。
 *       "定时器已销毁""任务已重复调度"也以异常报告。
 * @note Timer 不可拷贝（工作线程与内部状态唯一归属一个 Timer 实例）；非多态类，
 *       需自定义任务行为请通过 TimerTask 实现，异常处理通过 setExceptionHandler 设置。
 */
class PICKUP_API Timer {
 public:
  /**
   * @brief 任务异常处理器
   * @param task  抛出异常的任务
   * @param error 捕获到的异常（可 std::rethrow_exception 后 catch 以获取详情）
   * @note 在工作线程、锁外调用；不得抛出异常（否则 std::terminate）。默认未设置，
   *       即吞掉任务异常，保证定时线程不因单个任务失败而中断。库本身不向任何流
   *       输出，输出通道由使用方决定。
   */
  using ExceptionHandler = std::function<void(const TimerTaskPtr& task, std::exception_ptr error)>;

  Timer();
  ~Timer();

  Timer(const Timer&) = delete;
  Timer& operator=(const Timer&) = delete;

  /**
   * @brief 设置任务异常处理器（线程安全；传入空处理器即恢复为忽略异常）
   * @param handler 异常处理器；在工作线程、锁外被调用
   * @note 定时器已停止/销毁后调用抛出 std::invalid_argument。
   *       已注册的处理器不会被 stop() 清空，以便处理停止期间正在执行的任务异常；
   *       析构时释放。
   */
  void setExceptionHandler(ExceptionHandler handler);

  /**
   * @brief 停止定时器并等待工作线程退出
   * @note 不可在定时任务内部调用，否则抛出 std::runtime_error。
   * @note 阻塞直至【正在执行】的任务返回（join 语义），长任务会相应延长本调用。
   */
  void stop();

  /**
   * @brief 在指定延迟后执行一个函数
   * @tparam Rep 延迟时间计数类型（非 bool 整型，宽度 ≤ 64 位）
   * @tparam Period 延迟时间单位（nano/micro/milli/seconds/minutes/hours）
   * @param func  要执行的函数
   * @param delay 延迟时间
   * @return 内部创建的任务句柄，可用于 cancel()（在其触发前）
   */
  template <class Rep, class Period>
  TimerTaskPtr schedule(std::function<void()> func, const std::chrono::duration<Rep, Period>& delay) {
    if (!func) throw std::invalid_argument("Timer: task function must not be empty");
    auto task = std::make_shared<TimerTaskAdapter>(std::move(func));
    schedule(task, delay);
    return task;
  }

  /**
   * @brief 在指定延迟后执行一个定时任务
   * @tparam Rep 延迟时间计数类型（非 bool 整型，宽度 ≤ 64 位）
   * @tparam Period 延迟时间单位（nano/micro/milli/seconds/minutes/hours）
   * @param task  定时任务
   * @param delay 延迟时间
   */
  template <class Rep, class Period>
  void schedule(const TimerTaskPtr& task, const std::chrono::duration<Rep, Period>& delay) {
    addTask(task, toTimingNanoseconds(delay), std::nullopt, false, false);
  }

  /**
   * @brief 重新调度一个任务：取消其现有排期（若有），改为在 delay 后【一次性】执行
   * @tparam Rep 延迟时间计数类型（非 bool 整型，宽度 ≤ 64 位）
   * @tparam Period 延迟时间单位（nano/micro/milli/seconds/minutes/hours）
   * @param task  要重新调度的任务
   * @param delay 新的延迟时间
   * @note 即使 task 之前未调度，也会将其加入调度。
   * @note 无论此前是否为重复任务，重排后一律变为一次性；如需改变重复任务的周期，
   *       请先 cancel() 再 scheduleRepeated() / scheduleAtFixedRate()。
   */
  template <class Rep, class Period>
  void reschedule(const TimerTaskPtr& task, const std::chrono::duration<Rep, Period>& delay) {
    addTask(task, toTimingNanoseconds(delay), std::nullopt, true, false);
  }

  /**
   * @brief 以固定延迟重复执行任务（fixed-delay）
   * @tparam Rep 延迟时间计数类型（非 bool 整型，宽度 ≤ 64 位）
   * @tparam Period 延迟时间单位（nano/micro/milli/seconds/minutes/hours）
   * @param task  要重复执行的任务
   * @param delay 首次延迟，以及每次执行【完成后】到下次执行的间隔
   * @note 下次执行以上次【完成时刻】为基准，故实际周期会累积任务执行耗时的漂移。
   *       需要稳定平均频率请用 scheduleAtFixedRate()。
   */
  template <class Rep, class Period>
  void scheduleRepeated(const TimerTaskPtr& task, const std::chrono::duration<Rep, Period>& delay) {
    const auto period = toTimingNanoseconds(delay);
    addTask(task, period, period, false, false);
  }

  /**
   * @brief 以固定延迟重复执行一个函数（fixed-delay）
   * @return 内部创建的任务句柄，用于 cancel()（重复任务通常需保留以便取消）
   * @see scheduleRepeated(const TimerTaskPtr&, const std::chrono::duration&)
   */
  template <class Rep, class Period>
  TimerTaskPtr scheduleRepeated(std::function<void()> func, const std::chrono::duration<Rep, Period>& delay) {
    if (!func) throw std::invalid_argument("Timer: task function must not be empty");
    auto task = std::make_shared<TimerTaskAdapter>(std::move(func));
    scheduleRepeated(task, delay);
    return task;
  }

  /**
   * @brief 以固定频率重复执行任务（fixed-rate）
   * @tparam Rep 周期时间计数类型（非 bool 整型，宽度 ≤ 64 位）
   * @tparam Period 周期时间单位（nano/micro/milli/seconds/minutes/hours）
   * @param task   要重复执行的任务
   * @param period 首次延迟，以及相邻两次【计划执行时刻】之间的间隔
   * @note 下次执行以上次【计划时刻】+ period 为基准，不受本次执行耗时影响，长期
   *       平均频率稳定。若某次执行超时导致落后，后续会连续补触发以追赶进度。
   * @warning 单工作线程：若任务单次执行经常超过 period，追赶式的连续补触发会持续
   *          占用工作线程，饿死其它任务。此类负载应改用 scheduleRepeated 或缩短任务。
   */
  template <class Rep, class Period>
  void scheduleAtFixedRate(const TimerTaskPtr& task, const std::chrono::duration<Rep, Period>& period) {
    const auto p = toTimingNanoseconds(period);
    addTask(task, p, p, false, true);
  }

  /**
   * @brief 以固定频率重复执行一个函数（fixed-rate）
   * @return 内部创建的任务句柄，用于 cancel()（重复任务通常需保留以便取消）
   * @see scheduleAtFixedRate(const TimerTaskPtr&, const std::chrono::duration&)
   */
  template <class Rep, class Period>
  TimerTaskPtr scheduleAtFixedRate(std::function<void()> func, const std::chrono::duration<Rep, Period>& period) {
    if (!func) throw std::invalid_argument("Timer: task function must not be empty");
    auto task = std::make_shared<TimerTaskAdapter>(std::move(func));
    scheduleAtFixedRate(task, period);
    return task;
  }

  /**
   * @brief 取消一个任务
   * @param task 要取消的任务
   * @return 成功取消返回 true；任务尚未执行、已取消或从未调度返回 false
   */
  bool cancel(const TimerTaskPtr& task) noexcept;

  /** @brief 检查任务是否已调度 */
  bool isScheduled(const TimerTaskPtr& task) const;

 private:
  // 将任意 chrono duration 安全转为纳秒（不触发有符号整数溢出）；不可表示时抛 invalid_argument
  template <class Rep, class Period>
  static std::chrono::nanoseconds toTimingNanoseconds(
      const std::chrono::duration<Rep, Period>& duration) {
    std::chrono::nanoseconds ns{};
    if (!time::detail::tryToNanoseconds(duration, ns)) {
      throw std::invalid_argument("Timer: duration is out of representable nanosecond range");
    }
    return ns;
  }

  // schedule/reschedule/scheduleRepeated/scheduleAtFixedRate 的公共实现：加锁校验、
  // 登记并按需唤醒。repeat 非空表示重复任务；reschedule 为 true 时先移除旧的同一
  // 任务；fixedRate 区分重复任务的重排基准。
  void addTask(const TimerTaskPtr& task, std::chrono::nanoseconds delay,
               std::optional<std::chrono::nanoseconds> repeat, bool reschedule, bool fixedRate);

  struct Impl;
  std::shared_ptr<Impl> impl_;
};

}  // namespace timer
}  // namespace pickup
