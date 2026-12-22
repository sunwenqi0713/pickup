#include "pickup/timer/Timer.h"

#include <condition_variable>
#include <exception>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>

namespace pickup {
namespace timer {

TimerTask::~TimerTask() = default;

/**
 * @brief Timer 的工作线程与调度状态
 *
 * 由 Timer 与工作线程共同持有（std::shared_ptr）。工作线程只访问 Impl，不捕获
 * Timer 对象指针，因此 Timer 可以在任务内安全销毁：Timer 析构时请求停止并释放自己
 * 的引用，工作线程在剩余任务（含当前正在执行的任务）返回后退出并释放最后一个引用。
 */
struct Timer::Impl {
  struct Token {
    std::chrono::steady_clock::time_point scheduledTime;
    std::optional<std::chrono::nanoseconds> delay;
    TimerTaskPtr task;
    bool fixedRate = false;  ///< true=固定频率(基于计划时刻)，false=固定延迟(基于完成时刻)

    // 排序仅依据 (scheduledTime, task)，delay/fixedRate 不参与比较——cancelNoSync
    // 据此可用默认的 delay/fixedRate 重建键来定位并删除条目。
    bool operator<(const Token& other) const {
      if (scheduledTime < other.scheduledTime) return true;
      if (scheduledTime > other.scheduledTime) return false;
      return task < other.task;
    }
  };

  Impl() = default;
  ~Impl();

  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;

  /** @brief 启动工作线程（lambda 持有 Impl 的 shared_ptr，避免依赖 Timer 对象） */
  void start(const std::shared_ptr<Impl>& self);

  /** @brief 请求停止并等待工作线程退出；禁止在工作线程内调用 */
  void stop();
  /** @brief 设置停止标志并唤醒工作线程，可在工作线程内调用，不等待退出 */
  void requestStop() noexcept;
  /** @brief 等待工作线程退出；若当前就在工作线程内则分离自身 */
  void joinWorker() noexcept;
  /** @brief 当前线程是否为本定时器的工作线程 */
  [[nodiscard]] bool isWorkerThread() const;

  void addTask(const TimerTaskPtr& task, std::chrono::nanoseconds delay,
               std::optional<std::chrono::nanoseconds> repeat, bool reschedule, bool fixedRate);
  void setExceptionHandler(ExceptionHandler handler);
  bool cancel(const TimerTaskPtr& task) noexcept;
  [[nodiscard]] bool isScheduled(const TimerTaskPtr& task) const;

  void runLoop();
  void handleException(const TimerTaskPtr& task, std::exception_ptr error) noexcept;
  bool cancelNoSync(const TimerTaskPtr& task) noexcept;

  mutable std::mutex mutex_;
  std::condition_variable condition_;
  std::set<Token> tokens_;
  std::map<TimerTaskPtr, std::chrono::steady_clock::time_point> tasks_;
  bool destroyed_{false};
  std::chrono::steady_clock::time_point wakeUpTime_{};
  ExceptionHandler exceptionHandler_;
  std::thread worker_;
  std::thread::id workerId_{};     ///< 工作线程 id，受 mutex_ 保护
  std::mutex joinMutex_;           ///< 串行化 join/detach，避免并发等待
};

Timer::Impl::~Impl() {
  requestStop();
  joinWorker();
}

void Timer::Impl::start(const std::shared_ptr<Impl>& self) {
  worker_ = std::thread([self] { self->runLoop(); });
}

bool Timer::Impl::isWorkerThread() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return workerId_ != std::thread::id{} && workerId_ == std::this_thread::get_id();
}

void Timer::Impl::stop() {
  if (isWorkerThread()) {
    throw std::runtime_error("a timer task cannot stop the timer");
  }
  requestStop();
  joinWorker();
}

void Timer::Impl::requestStop() noexcept {
  std::set<Token> tokens;
  std::map<TimerTaskPtr, std::chrono::steady_clock::time_point> tasks;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (destroyed_) {
      return;
    }
    destroyed_ = true;
    tokens.swap(tokens_);
    tasks.swap(tasks);
    condition_.notify_all();
  }
  // 锁外析构被丢弃的任务，避免用户任务析构函数在持锁时回调定时器或阻塞工作线程
}

void Timer::Impl::joinWorker() noexcept {
  std::lock_guard<std::mutex> lock(joinMutex_);
  if (!worker_.joinable()) {
    return;
  }
  if (worker_.get_id() == std::this_thread::get_id()) {
    // 从工作线程内销毁 Timer（或显式析构最后一个引用）：此时不能自 join。
    // 当前任务返回后 runLoop 会看到 destroyed_ 并退出，分离即可。
    worker_.detach();
  } else {
    worker_.join();
  }
}

void Timer::Impl::setExceptionHandler(ExceptionHandler handler) {
  ExceptionHandler oldHandler;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (destroyed_) {
      throw std::invalid_argument("timer destroyed");
    }
    // 旧处理器可能持有用户对象；其析构（捕获对象释放）放在锁外，避免回调重入死锁
    oldHandler = std::move(exceptionHandler_);
    exceptionHandler_ = std::move(handler);
  }
}

bool Timer::Impl::cancel(const TimerTaskPtr& task) noexcept {
  std::lock_guard<std::mutex> lock(mutex_);
  return cancelNoSync(task);
}

bool Timer::Impl::isScheduled(const TimerTaskPtr& task) const {
  std::lock_guard<std::mutex> lock(mutex_);
  if (destroyed_ || !task) {
    return false;
  }
  return tasks_.find(task) != tasks_.end();
}

void Timer::Impl::addTask(const TimerTaskPtr& task, std::chrono::nanoseconds delay,
                          std::optional<std::chrono::nanoseconds> repeat, bool reschedule,
                          bool fixedRate) {
  // 参数校验：非法输入统一抛出 std::invalid_argument（Debug/Release 行为一致）
  if (!task) {
    throw std::invalid_argument("Timer: task must not be null");
  }
  if (delay < std::chrono::nanoseconds::zero()) {
    throw std::invalid_argument("Timer: delay must be non-negative");
  }
  if (repeat && *repeat <= std::chrono::nanoseconds::zero()) {
    throw std::invalid_argument("Timer: repeat period must be greater than zero");
  }

  std::lock_guard<std::mutex> lock(mutex_);
  if (destroyed_) {
    throw std::invalid_argument("timer destroyed");
  }

  const auto now = std::chrono::steady_clock::now();
  const auto maxTime = std::chrono::steady_clock::time_point::max();
  if (delay > maxTime - now) {
    throw std::invalid_argument("Timer: delay too large, causes time_point overflow");
  }
  const auto time = now + delay;

  // reschedule 允许重排已有任务，因此先移除旧条目再插入（插入必然成功）；
  // 其余情形下重复调度同一任务视为错误。
  if (reschedule) {
    cancelNoSync(task);
  }
  auto [it, inserted] = tasks_.insert({task, time});
  if (!inserted) {
    throw std::invalid_argument("task is already scheduled");
  }
  // 若 token 插入失败（如 bad_alloc），回滚 tasks_ 条目，保证两索引一致
  try {
    tokens_.insert({time, repeat, task, fixedRate});
  } catch (...) {
    tasks_.erase(it);
    throw;
  }

  // 仅当新任务比当前等待目标更早（或工作线程正空等）时才唤醒，避免无谓唤醒
  if (wakeUpTime_ == std::chrono::steady_clock::time_point{} || time < wakeUpTime_) {
    condition_.notify_one();
  }
}

void Timer::Impl::handleException(const TimerTaskPtr& task, std::exception_ptr error) noexcept {
  ExceptionHandler handler;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    handler = exceptionHandler_;
  }
  if (!handler) {
    return;
  }
  try {
    handler(task, error);
  } catch (...) {
    // 钩子自身抛出异常不可恢复（与标准库线程入口吞掉一切不同，明确暴露编程错误）
    std::terminate();
  }
}

void Timer::Impl::runLoop() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    workerId_ = std::this_thread::get_id();
  }

  Token token{std::chrono::steady_clock::time_point{}, std::nullopt, nullptr};
  while (true) {
    // 保存本轮不再需要保留引用的任务，离开锁后再释放（其析构可能回调 Timer）
    Token finished;
    {
      std::unique_lock<std::mutex> lock(mutex_);

      if (!destroyed_) {
        // 如果刚执行完的是重复任务，重新加入调度。执行期间锁已释放，其间可能有并发
        // 的 cancel/reschedule 改动该任务，故仅当 map 中的排期仍是本次执行所依据的
        // 那一次（p->second 未变）时才自动续排；否则以并发改动为准，避免残留重复
        // token、破坏重排语义。
        if (token.delay) {
          auto p = tasks_.find(token.task);
          if (p != tasks_.end() && p->second == token.scheduledTime) {
            // fixed-rate 以上次计划时刻为基准（不受执行耗时影响，落后时靠后续补触发
            // 追赶）；fixed-delay 以完成时刻为基准。极端大周期可能导致时间点溢出，
            // 此时钳制到 steady_clock 的最大时间点，避免未定义行为。
            const auto maxTime = std::chrono::steady_clock::time_point::max();
            const auto delay = token.delay.value();
            if (token.fixedRate) {
              token.scheduledTime = (delay > maxTime - token.scheduledTime)
                                        ? maxTime
                                        : token.scheduledTime + delay;
            } else {
              const auto base = std::chrono::steady_clock::now();
              token.scheduledTime = (delay > maxTime - base) ? maxTime : base + delay;
            }
            p->second = token.scheduledTime;
            tokens_.insert(token);
          }
        }
        // 取出任务引用后在锁外释放：周期任务若已被取消/重排，或调用方已释放其句柄，
        // 直接在本锁内赋值 token 可能触发任务析构并重入 Timer（如 isScheduled）导致死锁
        finished.task = std::move(token.task);
        token = {std::chrono::steady_clock::time_point{}, std::nullopt, nullptr};

        if (tokens_.empty()) {
          wakeUpTime_ = std::chrono::steady_clock::time_point{};
          if (finished.task) {
            // 空闲等待可能持续到下次调度或 stop；先在锁外释放上一轮任务句柄，
            // 避免用户任务析构被无限期推迟（及析构回调重入死锁）
            lock.unlock();
            finished.task.reset();
            lock.lock();
          }
          condition_.wait(lock, [this] { return destroyed_ || !tokens_.empty(); });
        }
      }

      if (destroyed_) {
        break;
      }

      while (!tokens_.empty() && !destroyed_) {
        const auto now = std::chrono::steady_clock::now();
        const Token& first = *(tokens_.begin());
        if (first.scheduledTime <= now) {
          token = first;
          tokens_.erase(tokens_.begin());
          if (!token.delay) {
            tasks_.erase(token.task);
          }
          break;
        }

        // wait_until 会释放互斥锁；跨越等待边界前必须复制时间值，不能继续引用
        // 可能被其他线程 cancel()/stop() 删除的 tokens_ 节点
        const auto deadline = first.scheduledTime;
        wakeUpTime_ = deadline;
        condition_.wait_until(lock, deadline);
      }

      if (destroyed_) {
        break;
      }
    }

    // 锁外释放上一轮任务的句柄
    finished.task.reset();

    if (token.task) {
      // 异常在锁外交给可设置的处理器处理，避免单个任务失败中断定时线程
      try {
        token.task->run();
      } catch (...) {
        handleException(token.task, std::current_exception());
      }

      if (!token.delay) {
        // 对于一次性任务，清除 task 引用以避免死锁（task 的析构可能触发用户代码）
        token.task = nullptr;
      }
    }
  }
}

bool Timer::Impl::cancelNoSync(const TimerTaskPtr& task) noexcept {
  if (destroyed_ || !task) {
    return false;
  }

  auto p = tasks_.find(task);
  if (p == tasks_.end()) {
    return false;
  }

  tokens_.erase(Token{p->second, std::nullopt, p->first});
  tasks_.erase(p);

  return true;
}

Timer::Timer() : impl_(std::make_shared<Impl>()) {
  impl_->start(impl_);
}

Timer::~Timer() {
  if (!impl_) {
    return;
  }
  // 请求停止并等待工作线程：若析构发生在工作线程内（任务里销毁 Timer），
  // joinWorker 会分离当前线程而不是自 join，任务返回后工作线程自行退出。
  impl_->requestStop();
  impl_->joinWorker();
}

void Timer::setExceptionHandler(ExceptionHandler handler) {
  impl_->setExceptionHandler(std::move(handler));
}

void Timer::stop() {
  impl_->stop();
}

bool Timer::cancel(const TimerTaskPtr& task) noexcept {
  return impl_->cancel(task);
}

bool Timer::isScheduled(const TimerTaskPtr& task) const {
  return impl_->isScheduled(task);
}

void Timer::addTask(const TimerTaskPtr& task, std::chrono::nanoseconds delay,
                    std::optional<std::chrono::nanoseconds> repeat, bool reschedule,
                    bool fixedRate) {
  impl_->addTask(task, delay, repeat, reschedule, fixedRate);
}

}  // namespace timer
}  // namespace pickup
