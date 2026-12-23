// Review F01-F08 回归测试：覆盖 Timer / LocalTime / 溢出保护 / Application /
// ThreadPool / PluginManager / MPSCQueue 的问题修复。
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <future>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "pickup/application/Application.h"
#include "pickup/application/Component.h"
#include "pickup/application/SignalHandler.h"
#include "pickup/plugin/Plugin.h"
#include "pickup/plugin/PluginManager.h"
#include "pickup/thread/MPSCQueue.h"
#include "pickup/thread/ThreadPool.h"
#include "pickup/time/DurationCast.h"
#include "pickup/time/Time.h"
#include "pickup/timer/Timer.h"

namespace {

using namespace std::chrono_literals;

template <typename Pred>
bool waitUntil(Pred pred, std::chrono::milliseconds timeout = 2000ms) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (std::chrono::steady_clock::now() < deadline) {
    if (pred()) return true;
    std::this_thread::sleep_for(1ms);
  }
  return pred();
}

// F02：周期任务自取消且外部句柄已释放，析构时重入 Timer 查询状态
class SelfCancellingTask : public pickup::timer::TimerTask,
                           public std::enable_shared_from_this<SelfCancellingTask> {
 public:
  SelfCancellingTask(pickup::timer::Timer* timer,
                     std::shared_ptr<std::promise<void>> destroyed,
                     std::shared_ptr<std::promise<void>> ran)
      : timer_(timer), destroyed_(std::move(destroyed)), ran_(std::move(ran)) {}

  ~SelfCancellingTask() override {
    // 若在 Timer 持锁路径上析构，这里会自锁死（F02）
    (void)timer_->isScheduled(nullptr);
    destroyed_->set_value();
  }

  void run() override {
    (void)timer_->cancel(shared_from_this());
    ran_->set_value();
  }

 private:
  pickup::timer::Timer* timer_;
  std::shared_ptr<std::promise<void>> destroyed_;
  std::shared_ptr<std::promise<void>> ran_;
};

// F02：替换异常处理器时旧捕获对象析构重入 Timer
class HandlerCaptureGuard {
 public:
  HandlerCaptureGuard(pickup::timer::Timer* timer,
                      std::shared_ptr<std::promise<void>> destroyed)
      : timer_(timer), destroyed_(std::move(destroyed)) {}

  ~HandlerCaptureGuard() {
    (void)timer_->isScheduled(nullptr);
    destroyed_->set_value();
  }

 private:
  pickup::timer::Timer* timer_;
  std::shared_ptr<std::promise<void>> destroyed_;
};

// F05：注销信号回调时捕获对象析构重入 SignalHandler
class CallbackCaptureGuard {
 public:
  CallbackCaptureGuard(pickup::application::SignalHandler* handler,
                       std::shared_ptr<std::promise<void>> released)
      : handler_(handler), released_(std::move(released)) {}

  ~CallbackCaptureGuard() {
    // 若在持有 callbackMutex_ 时析构，这里会自锁死
    (void)handler_->onShutdown([] {});
    released_->set_value();
  }

 private:
  pickup::application::SignalHandler* handler_;
  std::shared_ptr<std::promise<void>> released_;
};

class BlockingComponent : public pickup::application::Component {
 public:
  using Component::Component;

  bool start() override {
    started_.store(true);
    while (!allowStart_.load()) std::this_thread::yield();
    return true;
  }

  bool stop() override {
    stopped_.store(true);
    return true;
  }

  std::atomic<bool> started_{false};
  std::atomic<bool> allowStart_{false};
  std::atomic<bool> stopped_{false};
};

class ScopedTz {
 public:
  explicit ScopedTz(const char* tz) {
#if defined(_WIN32)
    const char* old = std::getenv("TZ");
    hadOld_ = old != nullptr;
    if (hadOld_) old_ = old;
    _putenv_s("TZ", tz);
    _tzset();
#else
    const char* old = std::getenv("TZ");
    hadOld_ = old != nullptr;
    if (hadOld_) old_ = old;
    setenv("TZ", tz, 1);
    tzset();
#endif
  }

  ~ScopedTz() {
#if defined(_WIN32)
    _putenv_s("TZ", hadOld_ ? old_.c_str() : "");
    _tzset();
#else
    if (hadOld_) {
      setenv("TZ", old_.c_str(), 1);
    } else {
      unsetenv("TZ");
    }
    tzset();
#endif
  }

  ScopedTz(const ScopedTz&) = delete;
  ScopedTz& operator=(const ScopedTz&) = delete;

 private:
  bool hadOld_{false};
  std::string old_;
};

class ReviewPlugin : public pickup::plugin::Plugin {
 public:
  explicit ReviewPlugin(std::string name)
      : Plugin(std::move(name), "1.0") {}

  bool initialize() override {
    ++initCount;
    return !failInit;
  }

  void shutdown() override { ++shutdownCount; }

  int initCount{0};
  int shutdownCount{0};
  bool failInit{false};
};

class QueryingPlugin : public pickup::plugin::Plugin {
 public:
  QueryingPlugin(std::string name, pickup::plugin::PluginManager* manager)
      : Plugin(std::move(name), "1.0"), manager_(manager) {}

  bool initialize() override {
    // 若 PluginManager 持 mutex_ 调用 initialize()，这里会自锁死（F07）
    observedCount = manager_->pluginCount();
    observedSelf = manager_->getPlugin(name()) != nullptr;
    return true;
  }

  void shutdown() override { shutdownCount = 1; }

  size_t observedCount{0};
  bool observedSelf{false};
  int shutdownCount{0};

 private:
  pickup::plugin::PluginManager* manager_;
};

class TaskWithDestructorProbe {
 public:
  TaskWithDestructorProbe(pickup::thread::ThreadPool* pool,
                          std::shared_ptr<std::promise<void>> released)
      : pool_(pool), released_(std::move(released)) {}

  ~TaskWithDestructorProbe() {
    // 若 stop() 持锁清空队列，这里会自锁死（F06）
    (void)pool_->isRunning();
    released_->set_value();
  }

 private:
  pickup::thread::ThreadPool* pool_;
  std::shared_ptr<std::promise<void>> released_;
};

}  // namespace

// ---------------------------------------------------------------------------
// F01：工作线程等待期间取消/调度任务，不得引用已被删除的调度节点
// ---------------------------------------------------------------------------
TEST(ReviewFixTest, F01TimerCancelWhileWaiting) {
  using namespace pickup::timer;
  Timer timer;

  auto producer = [&timer](int base) {
    for (int i = 0; i < 800; ++i) {
      auto task = std::make_shared<TimerTaskAdapter>([] {});
      if (i % 2 == 0) {
        timer.schedule(task, std::chrono::microseconds(100 + (i % 10) * 40));
      } else {
        timer.scheduleRepeated(task, std::chrono::milliseconds(1 + (i % 3)));
      }
      if (base == 0 && (i % 3) == 0) {
        std::this_thread::sleep_for(std::chrono::microseconds(60));
      }
      (void)timer.cancel(task);
    }
  };

  std::thread t1(producer, 0);
  std::thread t2(producer, 1);
  t1.join();
  t2.join();
  timer.stop();
  SUCCEED();
}

// ---------------------------------------------------------------------------
// F02：Timer 周期任务自取消后析构不死锁；替换异常处理器析构不死锁
// ---------------------------------------------------------------------------
TEST(ReviewFixTest, F02SelfCancellingTaskDestructorNoDeadlock) {
  using namespace pickup::timer;
  Timer* timer = new Timer();
  auto destroyed = std::make_shared<std::promise<void>>();
  auto destroyedFuture = destroyed->get_future();
  auto ran = std::make_shared<std::promise<void>>();
  auto ranFuture = ran->get_future();

  std::thread worker([timer, destroyed, ran, ranFuture = std::move(ranFuture)] {
    auto task = std::make_shared<SelfCancellingTask>(timer, destroyed, ran);
    timer->scheduleRepeated(task, 1ms);
    task.reset();  // 外部句柄释放，仅 Timer 保留引用
    if (ranFuture.wait_for(3s) != std::future_status::ready) return;
    std::this_thread::sleep_for(30ms);  // 留出析构与下一轮循环执行时间
    timer->stop();
  });

  const auto status = destroyedFuture.wait_for(3s);
  if (status == std::future_status::ready) {
    worker.join();
    delete timer;
  } else {
    worker.detach();  // 避免失败路径上析构死锁阻塞测试进程退出
  }
  EXPECT_EQ(status, std::future_status::ready);
}

TEST(ReviewFixTest, F02SetExceptionHandlerReleasesOldCaptureOutsideLock) {
  using namespace pickup::timer;
  Timer* timer = new Timer();
  auto destroyed = std::make_shared<std::promise<void>>();
  auto destroyedFuture = destroyed->get_future();

  auto guard = std::make_shared<HandlerCaptureGuard>(timer, destroyed);
  timer->setExceptionHandler(
      [guard](const TimerTaskPtr&, std::exception_ptr) { (void)guard; });
  guard.reset();

  std::thread setter([timer] { timer->setExceptionHandler(nullptr); });
  const auto status = destroyedFuture.wait_for(3s);
  if (status == std::future_status::ready) {
    setter.join();
    delete timer;
  } else {
    setter.detach();
  }
  EXPECT_EQ(status, std::future_status::ready);
}

// ---------------------------------------------------------------------------
// F03：LocalTime 以绝对时刻为准，区分夏令时回拨的两个相同时刻，且不受时区变更影响
// ---------------------------------------------------------------------------
TEST(ReviewFixTest, F03LocalTimeDistinguishesDstFallBackAndKeepsInstant) {
  using namespace pickup::time;
#if defined(_WIN32)
  const char* kNewYorkTz = "EST5EDT,M3.2.0/2,M11.1.0/2";
  const char* kUtcTz = "UTC0";
#else
  const char* kNewYorkTz = "America/New_York";
  const char* kUtcTz = "UTC";
#endif
  ScopedTz ny(kNewYorkTz);

  const UtcTime u1(2024, 11, 3, 5, 30, 0);  // 01:30 EDT (-04:00)
  const UtcTime u2(2024, 11, 3, 6, 30, 0);  // 01:30 EST (-05:00)
  const LocalTime l1(u1);
  const LocalTime l2(u2);

  EXPECT_EQ(l1.hour(), 1);
  EXPECT_EQ(l1.minute(), 30);
  EXPECT_EQ(l2.hour(), 1);
  EXPECT_EQ(l2.minute(), 30);
  EXPECT_EQ(l1.utcOffset().total(), -4LL * 3600 * 1000000000LL);
  EXPECT_EQ(l2.utcOffset().total(), -5LL * 3600 * 1000000000LL);
  EXPECT_NE(l1, l2);
  EXPECT_LT(l1, l2);
  EXPECT_EQ((l2 - l1).total(), 3600LL * 1000000000LL);
  EXPECT_EQ(l1.utcstamp().total(), u1.utcstamp().total());
  EXPECT_EQ(l2.utcstamp().total(), u2.utcstamp().total());

  {
    ScopedTz utc(kUtcTz);
    // 修改系统时区后，已构造对象仍表示原绝对时刻与构造时快照
    EXPECT_EQ(l1.utcstamp().total(), u1.utcstamp().total());
    EXPECT_EQ(l2.utcstamp().total(), u2.utcstamp().total());
    EXPECT_EQ(l1.hour(), 1);
    EXPECT_EQ(l1.utcOffset().total(), -4LL * 3600 * 1000000000LL);
    EXPECT_EQ(l2.utcOffset().total(), -5LL * 3600 * 1000000000LL);
  }
}

// ---------------------------------------------------------------------------
// F04：极端时间戳转换与超范围 duration 不发生有符号整数溢出
// ---------------------------------------------------------------------------
TEST(ReviewFixTest, F04ExtremeTimestampAndDurationOverflowGuards) {
  using namespace pickup::time;
  constexpr int64_t kMin = (std::numeric_limits<int64_t>::min)();
  constexpr int64_t kMax = (std::numeric_limits<int64_t>::max)();

  EXPECT_NO_THROW({
    UtcTime utc{Timestamp(kMin)};
    EXPECT_EQ(utc.utcstamp().total(), kMin);
  });
  EXPECT_NO_THROW({
    Time t{Timestamp(kMin)};
    (void)t.year();
  });
  EXPECT_NO_THROW({
    LocalTime local{Timestamp(kMin)};
    (void)local.utcOffset();
    (void)local.utcstamp();
  });
  EXPECT_NO_THROW({
    UtcTime utc{Timestamp(kMax)};
    EXPECT_EQ(utc.utcstamp().total(), kMax);
  });

  // 安全 duration -> 纳秒转换
  std::chrono::nanoseconds ns{};
  EXPECT_TRUE(detail::tryToNanoseconds(std::chrono::hours(1), ns));
  EXPECT_EQ(ns.count(), 3600LL * 1000000000LL);
  EXPECT_TRUE(detail::tryToNanoseconds(std::chrono::nanoseconds(kMin), ns));
  EXPECT_EQ(ns.count(), kMin);
  using Hours64 = std::chrono::duration<int64_t, std::ratio<3600>>;
  const Hours64 maxHours(kMax);
  EXPECT_EQ(maxHours.count(), kMax);
  EXPECT_FALSE(detail::tryToNanoseconds(maxHours, ns));
  EXPECT_FALSE(detail::tryToNanoseconds(std::chrono::duration<int64_t>(kMax), ns));

  // Timer 头文件内的转换必须在参数校验前拦截溢出
  pickup::timer::Timer timer;
  EXPECT_THROW(timer.schedule([] {}, maxHours), std::invalid_argument);
  auto task = std::make_shared<pickup::timer::TimerTaskAdapter>([] {});
  EXPECT_THROW(timer.scheduleRepeated(task, maxHours), std::invalid_argument);
  EXPECT_THROW(timer.scheduleAtFixedRate(task, maxHours), std::invalid_argument);
  EXPECT_THROW(timer.schedule(task, std::chrono::duration<int64_t>(kMin)), std::invalid_argument);
}

// C2：仅整型 Rep + 标准时长单位的精确转换与溢出边界
TEST(ReviewFixTest, DurationConversionStandardUnitsAndBounds) {
  using namespace pickup::time;
  constexpr int64_t kMin = (std::numeric_limits<int64_t>::min)();
  constexpr int64_t kMax = (std::numeric_limits<int64_t>::max)();
  constexpr int64_t kNanosPerHour = 3600LL * 1000000000LL;

  std::chrono::nanoseconds ns{};
  auto expectNanos = [&ns](const auto& duration, int64_t expected) -> void {
    EXPECT_TRUE(detail::tryToNanoseconds(duration, ns));
    EXPECT_EQ(ns.count(), expected);
  };

  // 六种标准时长单位正/负值精确换算
  expectNanos(std::chrono::nanoseconds(1000000007LL), 1000000007LL);
  expectNanos(std::chrono::microseconds(1500000LL), 1500000000LL);
  expectNanos(std::chrono::milliseconds(1234LL), 1234000000LL);
  expectNanos(std::chrono::seconds(-90LL), -90000000000LL);
  expectNanos(std::chrono::minutes(3LL), 180000000000LL);
  expectNanos(std::chrono::hours(-1LL), -kNanosPerHour);
  expectNanos(std::chrono::nanoseconds(kMin), kMin);
  expectNanos(std::chrono::nanoseconds(kMax), kMax);

  // 小时/秒的刚好可表示与刚好溢出边界
  using Hours64 = std::chrono::duration<int64_t, std::ratio<3600>>;
  constexpr int64_t kMaxHours = kMax / kNanosPerHour;
  expectNanos(Hours64(kMaxHours), kMaxHours * kNanosPerHour);
  expectNanos(Hours64(-kMaxHours), -kMaxHours * kNanosPerHour);
  EXPECT_FALSE(detail::tryToNanoseconds(Hours64(kMaxHours + 1), ns));
  EXPECT_FALSE(detail::tryToNanoseconds(Hours64(-kMaxHours - 1), ns));
  constexpr int64_t kMaxSeconds = kMax / 1000000000LL;
  expectNanos(std::chrono::seconds(kMaxSeconds), kMaxSeconds * 1000000000LL);
  EXPECT_FALSE(detail::tryToNanoseconds(std::chrono::seconds(kMaxSeconds + 1), ns));
  EXPECT_FALSE(detail::tryToNanoseconds(std::chrono::seconds(kMin), ns));
  EXPECT_FALSE(detail::tryToNanoseconds(std::chrono::milliseconds(kMin), ns));

  // 转换失败不修改 out
  ns = std::chrono::nanoseconds(42);
  EXPECT_FALSE(detail::tryToNanoseconds(Hours64(kMaxHours + 1), ns));
  EXPECT_EQ(ns.count(), 42);

  // 无符号与窄位宽整型 Rep
  using MilliU64 = std::chrono::duration<uint64_t, std::milli>;
  constexpr uint64_t kMaxMilliU64 = static_cast<uint64_t>(kMax) / 1000000ULL;
  expectNanos(MilliU64(kMaxMilliU64), static_cast<int64_t>(kMaxMilliU64 * 1000000ULL));
  EXPECT_FALSE(detail::tryToNanoseconds(MilliU64(kMaxMilliU64 + 1), ns));
  EXPECT_FALSE(detail::tryToNanoseconds(
      MilliU64((std::numeric_limits<uint64_t>::max)()), ns));
  using MilliU16 = std::chrono::duration<uint16_t, std::milli>;
  expectNanos(MilliU16(65535), 65535000000LL);
  using MilliI16 = std::chrono::duration<int16_t, std::milli>;
  expectNanos(MilliI16(-32768), -32768000000LL);
  using SecondsI = std::chrono::duration<int, std::ratio<1>>;
  expectNanos(SecondsI(-3), -3000000000LL);
}

// ---------------------------------------------------------------------------
// F05：Application 并发启停状态一致；运行退出；SignalHandler 回调注销不持锁析构
// ---------------------------------------------------------------------------
TEST(ReviewFixTest, F05ApplicationConcurrentStartStopStaysConsistent) {
  using namespace pickup::application;
  Application app("review-start-stop");
  auto comp = app.addComponent<BlockingComponent>("blocking");
  ASSERT_NE(comp, nullptr);

  bool startResult = false;
  std::thread starter([&] { startResult = app.start(); });
  ASSERT_TRUE(waitUntil([&] { return comp->started_.load(); }));

  std::atomic<bool> stopReturned{false};
  std::thread stopper([&] {
    app.stop();
    stopReturned.store(true);
  });
  std::this_thread::sleep_for(30ms);
  comp->allowStart_.store(true);

  starter.join();
  stopper.join();

  EXPECT_TRUE(startResult);
  EXPECT_TRUE(stopReturned.load());
  EXPECT_FALSE(app.isRunning());
  EXPECT_TRUE(comp->stopped_.load());
  EXPECT_FALSE(comp->isRunning());
}

TEST(ReviewFixTest, F05ApplicationQuitWakesRunAndStops) {
  using namespace pickup::application;
  Application app("review-run");
  auto result = std::make_shared<std::promise<int>>();
  auto future = result->get_future();
  std::thread runner([&] { result->set_value(app.run()); });

  ASSERT_TRUE(waitUntil([&] { return app.isRunning(); }));
  app.quit();

  ASSERT_EQ(future.wait_for(3s), std::future_status::ready);
  EXPECT_EQ(future.get(), 0);
  runner.join();
  EXPECT_FALSE(app.isRunning());
}

TEST(ReviewFixTest, F05RemoveCallbackReleasesCaptureOutsideLock) {
  using namespace pickup::application;
  SignalHandler& handler = SignalHandler::getInstance();
  auto released = std::make_shared<std::promise<void>>();
  auto releasedFuture = released->get_future();

  auto guard = std::make_shared<CallbackCaptureGuard>(&handler, released);
  const auto id = handler.onShutdown([guard] { (void)guard; });
  guard.reset();

  std::thread remover([&handler, id] { handler.removeShutdownCallback(id); });
  const auto status = releasedFuture.wait_for(3s);
  if (status == std::future_status::ready) {
    remover.join();
  } else {
    remover.detach();
  }
  EXPECT_EQ(status, std::future_status::ready);
}

// ---------------------------------------------------------------------------
// F06：ThreadPool 队列容量唤醒、并发 stop、工作线程限制、丢弃任务锁外析构
// ---------------------------------------------------------------------------
TEST(ReviewFixTest, F06SetMaxQueueSizeWakesBlockedSubmitter) {
  using namespace pickup::thread;
  ThreadPool pool("review-resize");
  pool.setMaxQueueSize(1);
  pool.start(1);

  std::atomic<bool> firstStarted{false};
  std::atomic<bool> gate{false};
  pool.addTask([&] {
    firstStarted.store(true);
    while (!gate.load()) std::this_thread::sleep_for(1ms);
  });
  ASSERT_TRUE(waitUntil([&] { return firstStarted.load(); }));

  pool.addTask([] {});  // 填满 maxQueueSize=1
  ASSERT_EQ(pool.queueSize(), 1u);

  std::thread producer([&] { pool.addTask([] {}); });
  std::this_thread::sleep_for(20ms);

  pool.setMaxQueueSize(4);  // 必须唤醒被队满阻塞的提交线程
  const bool woke = waitUntil([&] { return pool.queueSize() == 2u; });
  EXPECT_TRUE(woke);

  gate.store(true);
  producer.join();
  pool.waitForAllDone();
  pool.stop();
}

TEST(ReviewFixTest, F06ConcurrentStopWaitsForStoppingToFinish) {
  using namespace pickup::thread;
  ThreadPool pool("review-cstop");
  pool.start(1);

  std::atomic<bool> started{false};
  std::atomic<bool> gate{false};
  pool.addTask([&] {
    started.store(true);
    while (!gate.load()) std::this_thread::sleep_for(1ms);
  });
  ASSERT_TRUE(waitUntil([&] { return started.load(); }));

  std::atomic<bool> firstReturned{false};
  std::atomic<bool> secondReturned{false};
  std::thread t1([&] {
    pool.stop();
    firstReturned.store(true);
  });
  std::this_thread::sleep_for(20ms);
  std::thread t2([&] {
    pool.stop();
    secondReturned.store(true);
  });
  std::this_thread::sleep_for(50ms);

  // 工作线程仍阻塞在任务中：两个 stop() 都不应提前返回
  EXPECT_FALSE(firstReturned.load());
  EXPECT_FALSE(secondReturned.load());

  gate.store(true);
  t1.join();
  t2.join();
  EXPECT_TRUE(secondReturned.load());
  EXPECT_FALSE(pool.isRunning());
}

TEST(ReviewFixTest, F06WaitForAllDoneFromWorkerThrows) {
  using namespace pickup::thread;
  ThreadPool* pool = new ThreadPool("review-worker-wait");
  pool->start(1);
  auto result = std::make_shared<std::promise<bool>>();
  auto future = result->get_future();
  pool->addTask([pool, result] {
    try {
      pool->waitForAllDone();
      result->set_value(false);
    } catch (const std::logic_error&) {
      result->set_value(true);
    }
  });
  const auto status = future.wait_for(3s);
  if (status == std::future_status::ready) {
    EXPECT_TRUE(future.get());
    delete pool;
  } else {
    EXPECT_EQ(status, std::future_status::ready);
    // 失败时不析构挂起的线程池，避免测试进程卡在 join 上
  }
}

TEST(ReviewFixTest, F06StopDestroysDiscardedTasksOutsideLock) {
  using namespace pickup::thread;
  ThreadPool* pool = new ThreadPool("review-discard");
  pool->start(1);

  std::atomic<bool> started{false};
  std::atomic<bool> gate{false};
  pool->addTask([&] {
    started.store(true);
    while (!gate.load()) std::this_thread::sleep_for(1ms);
  });
  ASSERT_TRUE(waitUntil([&] { return started.load(); }));

  auto released = std::make_shared<std::promise<void>>();
  auto releasedFuture = released->get_future();
  {
    auto probe = std::make_shared<TaskWithDestructorProbe>(pool, released);
    pool->addTask([probe] { (void)probe; });
    probe.reset();  // 仅队列中的任务持有 probe
  }

  std::thread stopper([pool] { pool->stop(); });
  std::this_thread::sleep_for(20ms);
  gate.store(true);

  const auto status = releasedFuture.wait_for(3s);
  if (status == std::future_status::ready) {
    stopper.join();
    delete pool;
  } else {
    stopper.detach();
  }
  EXPECT_EQ(status, std::future_status::ready);
}

// ---------------------------------------------------------------------------
// F07：PluginManager 插件实现锁外调用；初始化后禁止注册并诊断
// ---------------------------------------------------------------------------
TEST(ReviewFixTest, F07PluginInitializeCanQueryManagerWithoutDeadlock) {
  using namespace pickup::plugin;
  PluginManager* manager = new PluginManager();
  auto plugin = std::make_shared<QueryingPlugin>("query", manager);
  manager->addPlugin("query", plugin);

  auto result = std::make_shared<std::promise<bool>>();
  auto future = result->get_future();
  std::thread worker([manager, result] { result->set_value(manager->initializePlugins()); });

  const auto status = future.wait_for(3s);
  if (status == std::future_status::ready) {
    worker.join();
    EXPECT_TRUE(future.get());
    EXPECT_EQ(plugin->observedCount, 1u);
    EXPECT_TRUE(plugin->observedSelf);
    delete manager;
  } else {
    EXPECT_EQ(status, std::future_status::ready);
    worker.detach();
    // 失败路径不销毁持锁卡死的 manager
  }
}

TEST(ReviewFixTest, F07AddPluginRejectedAfterInitialization) {
  using namespace pickup::plugin;
  PluginManager manager;
  std::vector<std::string> errors;
  manager.setErrorCallback([&](std::string_view message) {
    // 回调应无锁执行，可查询管理器状态
    (void)manager.pluginCount();
    errors.emplace_back(message);
  });

  auto a = std::make_shared<ReviewPlugin>("a");
  manager.addPlugin("a", a);
  ASSERT_TRUE(manager.initializePlugins());
  EXPECT_EQ(a->initCount, 1);

  auto b = std::make_shared<ReviewPlugin>("b");
  manager.addPlugin("b", b);
  EXPECT_EQ(manager.pluginCount(), 1u);
  EXPECT_EQ(b->initCount, 0);
  EXPECT_FALSE(errors.empty());
  EXPECT_TRUE(manager.initializePlugins());  // 幂等，不会补初始化被拒绝的插件
  EXPECT_EQ(b->initCount, 0);

  manager.destroyAll();
  EXPECT_EQ(manager.pluginCount(), 0u);
  EXPECT_EQ(a->shutdownCount, 1);

  // destroyAll 后恢复注册阶段
  auto c = std::make_shared<ReviewPlugin>("c");
  manager.addPlugin("c", c);
  EXPECT_EQ(manager.pluginCount(), 1u);
  EXPECT_TRUE(manager.initializePlugins());
  EXPECT_EQ(c->initCount, 1);
}

// ---------------------------------------------------------------------------
// F08：MPSCQueue 队满入队失败不消费调用方对象
// ---------------------------------------------------------------------------
TEST(ReviewFixTest, F08FullQueuePushFailureKeepsSourceObject) {
  using pickup::thread::MPSCQueue;

  MPSCQueue<std::unique_ptr<int>> queue(2);
  auto p1 = std::make_unique<int>(1);
  auto p2 = std::make_unique<int>(2);
  auto p3 = std::make_unique<int>(3);
  EXPECT_TRUE(queue.tryPush(std::move(p1)));
  EXPECT_EQ(p1, nullptr);
  EXPECT_TRUE(queue.tryPush(std::move(p2)));

  EXPECT_FALSE(queue.tryPush(std::move(p3)));
  ASSERT_NE(p3, nullptr);
  EXPECT_EQ(*p3, 3);

  auto p4 = std::make_unique<int>(4);
  EXPECT_FALSE(queue.emplace(std::move(p4)));
  ASSERT_NE(p4, nullptr);
  EXPECT_EQ(*p4, 4);

  std::unique_ptr<int> out;
  ASSERT_TRUE(queue.tryPop(out));
  EXPECT_EQ(*out, 1);
  EXPECT_TRUE(queue.tryPush(std::move(p3)));  // 腾出槽位后可重试成功
  EXPECT_EQ(p3, nullptr);
  ASSERT_TRUE(queue.tryPop(out));
  EXPECT_EQ(*out, 2);
  ASSERT_TRUE(queue.tryPop(out));
  EXPECT_EQ(*out, 3);

  MPSCQueue<int> intQueue(2);
  EXPECT_TRUE(intQueue.tryPush(10));
  EXPECT_TRUE(intQueue.tryPush(20));
  int value = 99;
  EXPECT_FALSE(intQueue.tryPush(std::move(value)));
  EXPECT_EQ(value, 99);
}
