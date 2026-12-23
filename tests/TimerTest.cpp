#include <gtest/gtest.h>
#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "pickup/timer/Timer.h"

using namespace pickup::timer;

TEST(TimerTest, ScheduleAndExecute) {
  Timer timer;
  std::atomic<bool> executed{false};
  timer.schedule([&] { executed.store(true); }, std::chrono::milliseconds(5));
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  EXPECT_TRUE(executed.load());
}

TEST(TimerTest, ScheduleZeroDelay) {
  Timer timer;
  std::atomic<bool> executed{false};
  timer.schedule([&] { executed.store(true); }, std::chrono::milliseconds(0));
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  EXPECT_TRUE(executed.load());
}

TEST(TimerTest, ScheduleOrder) {
  Timer timer;
  std::vector<int> executionOrder;
  std::mutex orderMutex;
  // 延迟短的先调度，应先执行
  timer.schedule([&] {
    std::lock_guard<std::mutex> lock(orderMutex);
    executionOrder.push_back(1);
  }, std::chrono::milliseconds(20));
  timer.schedule([&] {
    std::lock_guard<std::mutex> lock(orderMutex);
    executionOrder.push_back(2);
  }, std::chrono::milliseconds(5));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  std::lock_guard<std::mutex> lock(orderMutex);
  ASSERT_EQ(executionOrder.size(), 2);
  EXPECT_EQ(executionOrder[0], 2);  // 5ms task executed first
  EXPECT_EQ(executionOrder[1], 1);  // 20ms task executed second
}

TEST(TimerTest, ScheduleMultiple) {
  Timer timer;
  std::atomic<int> counter{0};
  for (int i = 0; i < 5; ++i) {
    timer.schedule([&] { counter.fetch_add(1); }, std::chrono::milliseconds(5));
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  EXPECT_EQ(counter.load(), 5);
}

TEST(TimerTest, ScheduleRepeated) {
  Timer timer;
  std::atomic<int> counter{0};
  auto task = std::make_shared<TimerTaskAdapter>([&counter] {
    counter.fetch_add(1);
  });
  timer.scheduleRepeated(task, std::chrono::milliseconds(5));
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  EXPECT_GE(counter.load(), 2);
}

TEST(TimerTest, CancelBeforeExecution) {
  Timer timer;
  std::atomic<bool> executed{false};
  auto task = std::make_shared<TimerTaskAdapter>([&] { executed.store(true); });
  timer.schedule(task, std::chrono::milliseconds(50));
  bool cancelled = timer.cancel(task);
  EXPECT_TRUE(cancelled);
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  EXPECT_FALSE(executed.load());
}

TEST(TimerTest, CancelNonExistent) {
  Timer timer;
  auto task = std::make_shared<TimerTaskAdapter>([] {});
  bool cancelled = timer.cancel(task);
  EXPECT_FALSE(cancelled);
}

TEST(TimerTest, IsScheduled) {
  Timer timer;
  auto task = std::make_shared<TimerTaskAdapter>([] {});
  EXPECT_FALSE(timer.isScheduled(task));
  timer.schedule(task, std::chrono::milliseconds(50));
  EXPECT_TRUE(timer.isScheduled(task));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  EXPECT_FALSE(timer.isScheduled(task));
}

TEST(TimerTest, NegativeDelayThrows) {
  Timer timer;
  EXPECT_THROW(timer.schedule([] {}, std::chrono::milliseconds(-1)), std::invalid_argument);
  auto task = std::make_shared<TimerTaskAdapter>([] {});
  EXPECT_THROW(timer.schedule(task, std::chrono::milliseconds(-5)), std::invalid_argument);
  EXPECT_THROW(timer.reschedule(task, std::chrono::milliseconds(-5)), std::invalid_argument);
}

TEST(TimerTest, ZeroOrNegativePeriodThrows) {
  Timer timer;
  auto task = std::make_shared<TimerTaskAdapter>([] {});
  EXPECT_THROW(timer.scheduleRepeated(task, std::chrono::milliseconds(0)), std::invalid_argument);
  EXPECT_THROW(timer.scheduleAtFixedRate(task, std::chrono::milliseconds(0)), std::invalid_argument);
  EXPECT_THROW(timer.scheduleRepeated(task, std::chrono::milliseconds(-1)), std::invalid_argument);
  EXPECT_THROW(timer.scheduleAtFixedRate(task, std::chrono::milliseconds(-1)), std::invalid_argument);
}

TEST(TimerTest, NullTaskThrows) {
  Timer timer;
  EXPECT_THROW(timer.schedule(TimerTaskPtr{}, std::chrono::milliseconds(1)), std::invalid_argument);
  EXPECT_THROW(timer.reschedule(TimerTaskPtr{}, std::chrono::milliseconds(1)), std::invalid_argument);
  EXPECT_THROW(timer.scheduleRepeated(TimerTaskPtr{}, std::chrono::milliseconds(1)), std::invalid_argument);
  EXPECT_THROW(timer.scheduleAtFixedRate(TimerTaskPtr{}, std::chrono::milliseconds(1)), std::invalid_argument);
  EXPECT_FALSE(timer.isScheduled(nullptr));
  EXPECT_FALSE(timer.cancel(nullptr));
}

TEST(TimerTest, EmptyFunctionThrows) {
  Timer timer;
  std::function<void()> empty;
  EXPECT_THROW(timer.schedule(empty, std::chrono::milliseconds(1)), std::invalid_argument);
  EXPECT_THROW(timer.scheduleRepeated(empty, std::chrono::milliseconds(1)), std::invalid_argument);
  EXPECT_THROW(timer.scheduleAtFixedRate(empty, std::chrono::milliseconds(1)), std::invalid_argument);
}

TEST(TimerTest, DoubleScheduleThrows) {
  Timer timer;
  auto task = std::make_shared<TimerTaskAdapter>([] {});
  timer.schedule(task, std::chrono::milliseconds(50));
  EXPECT_THROW(
      timer.schedule(task, std::chrono::milliseconds(50)),
      std::invalid_argument);
}

TEST(TimerTest, Reschedule) {
  Timer timer;
  std::atomic<bool> executed{false};
  auto task = std::make_shared<TimerTaskAdapter>([&] { executed.store(true); });
  timer.schedule(task, std::chrono::milliseconds(100));
  timer.reschedule(task, std::chrono::milliseconds(5));
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  EXPECT_TRUE(executed.load());
}

TEST(TimerTest, StopTimer) {
  Timer timer;
  std::atomic<bool> executed{false};
  timer.schedule([&] { executed.store(true); }, std::chrono::milliseconds(5));
  timer.stop();
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  // stop 后剩余任务可能已执行或丢弃
  EXPECT_NO_THROW(timer.stop());
  EXPECT_THROW(timer.setExceptionHandler(nullptr), std::invalid_argument);
}

TEST(TimerTest, DestroyTimerInsideTask) {
  auto timer = std::make_unique<Timer>();
  auto finished = std::make_shared<std::promise<void>>();
  auto future = finished->get_future();
  timer->schedule([&timer, finished] {
    timer.reset();  // 在工作线程内销毁 Timer：不得死锁或触发 terminate
    finished->set_value();
  }, std::chrono::milliseconds(0));
  ASSERT_EQ(future.wait_for(std::chrono::seconds(2)), std::future_status::ready);
  EXPECT_EQ(timer, nullptr);
  // 给工作线程退出时间；若发生 terminate/崩溃测试进程会直接失败
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
}

TEST(TimerTest, DestroyTimerInsideRepeatingTask) {
  auto timer = std::make_unique<Timer>();
  auto count = std::make_shared<std::atomic<int>>(0);
  auto finished = std::make_shared<std::promise<void>>();
  auto future = finished->get_future();
  timer->scheduleRepeated([&timer, count, finished] {
    if (count->fetch_add(1) == 0) {
      timer.reset();
      finished->set_value();
    }
  }, std::chrono::milliseconds(1));
  ASSERT_EQ(future.wait_for(std::chrono::seconds(2)), std::future_status::ready);
  EXPECT_EQ(timer, nullptr);
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  EXPECT_EQ(count->load(), 1);  // 销毁后不得再续排重复任务
}

TEST(TimerTest, ExceptionHandlerReceivesError) {
  Timer timer;
  auto caught = std::make_shared<std::promise<std::string>>();
  auto caughtFuture = caught->get_future();
  timer.setExceptionHandler([caught](const TimerTaskPtr& task, std::exception_ptr error) {
    try {
      if (error) std::rethrow_exception(error);
    } catch (const std::runtime_error& e) {
      caught->set_value(std::string(task ? "has-task:" : "no-task:") + e.what());
    }
  });
  auto task = timer.schedule([] { throw std::runtime_error("boom"); }, std::chrono::milliseconds(0));
  ASSERT_EQ(caughtFuture.wait_for(std::chrono::seconds(2)), std::future_status::ready);
  EXPECT_EQ(caughtFuture.get(), "has-task:boom");

  // 异常任务不影响后续任务继续执行
  auto later = std::make_shared<std::promise<void>>();
  auto laterFuture = later->get_future();
  timer.schedule([later] { later->set_value(); }, std::chrono::milliseconds(1));
  ASSERT_EQ(laterFuture.wait_for(std::chrono::seconds(2)), std::future_status::ready);
  EXPECT_NE(task, nullptr);
  EXPECT_NO_THROW(timer.stop());
}

TEST(TimerTest, ExceptionHandlerCanBeCleared) {
  Timer timer;
  std::atomic<int> handled{0};
  timer.setExceptionHandler([&handled](const TimerTaskPtr&, std::exception_ptr) { ++handled; });
  timer.setExceptionHandler(nullptr);  // 清空后忽略异常
  auto later = std::make_shared<std::promise<void>>();
  auto laterFuture = later->get_future();
  timer.schedule([] { throw std::runtime_error("ignored"); }, std::chrono::milliseconds(0));
  timer.schedule([later] { later->set_value(); }, std::chrono::milliseconds(1));
  ASSERT_EQ(laterFuture.wait_for(std::chrono::seconds(2)), std::future_status::ready);
  EXPECT_EQ(handled.load(), 0);
}

TEST(TimerTest, StopFromTaskThrows) {
  Timer timer;
  auto result = std::make_shared<std::promise<bool>>();
  auto future = result->get_future();
  timer.schedule([&timer, result] {
    try {
      timer.stop();
      result->set_value(false);
    } catch (const std::runtime_error&) {
      result->set_value(true);
    }
  }, std::chrono::milliseconds(0));
  ASSERT_EQ(future.wait_for(std::chrono::seconds(2)), std::future_status::ready);
  EXPECT_TRUE(future.get());
  EXPECT_NO_THROW(timer.stop());
  EXPECT_NO_THROW(timer.stop());
}

TEST(TimerTest, DestructorWaitsForRunningTask) {
  std::atomic<bool> finished{false};
  auto started = std::make_shared<std::promise<void>>();
  auto startedFuture = started->get_future();
  {
    Timer timer;
    timer.schedule([started, &finished] {
      started->set_value();
      std::this_thread::sleep_for(std::chrono::milliseconds(30));
      finished.store(true);
    }, std::chrono::milliseconds(0));
    ASSERT_EQ(startedFuture.wait_for(std::chrono::seconds(2)), std::future_status::ready);
  }  // 析构必须等待正在执行的任务返回
  EXPECT_TRUE(finished.load());
}
