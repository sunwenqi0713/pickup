#include "pickup/thread/ThreadPool.h"

#include <algorithm>
#include <stdexcept>

#include "pickup/thread/Thread.h"

namespace pickup {
namespace thread {

namespace {
// 默认线程数 = CPU 核心数（至少 1）
const size_t kDefaultThreadNum =
    std::max(static_cast<size_t>(std::thread::hardware_concurrency()), size_t{1});
// 最大线程数 = max(核心数 × 2, 16)，防止过度创建线程
const size_t kMaxThreadNum =
    std::max(kDefaultThreadNum * 2, size_t{16});
}  // namespace

ThreadPool::ThreadPool(const std::string& name) : name_(name) {}

ThreadPool::~ThreadPool() {
  stop();
}

void ThreadPool::setMaxQueueSize(size_t maxSize) {
  std::lock_guard<std::mutex> lock(mutex_);
  maxQueueSize_ = maxSize;
}

void ThreadPool::start(size_t numThreads) {
  std::unique_lock<std::mutex> lock(mutex_);
  if (state_ != State::Stopped) {
    return;  // 已启动或正在停止，幂等返回
  }

  if (numThreads == 0) numThreads = kDefaultThreadNum;
  if (numThreads > kMaxThreadNum) numThreads = kMaxThreadNum;

  state_ = State::Running;
  threads_.clear();
  threads_.reserve(numThreads);
  try {
    for (size_t i = 0; i < numThreads; ++i) {
      threads_.emplace_back([this, id = i]() { threadFunc(id); });
    }
  } catch (...) {
    // 部分线程创建失败：通知已创建线程退出并 join 后恢复 Stopped
    state_ = State::Stopping;
    notEmpty_.notify_all();
    notFull_.notify_all();
    std::vector<std::thread> created;
    created.swap(threads_);
    lock.unlock();
    for (auto& t : created) {
      if (t.joinable()) t.join();
    }
    lock.lock();
    workerIds_.clear();
    state_ = State::Stopped;
    drainCv_.notify_all();
    notFull_.notify_all();
    throw;
  }
}

void ThreadPool::stop() {
  std::vector<std::thread> threads;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != State::Running) {
      return;  // 未启动或已停止，幂等返回
    }
    if (workerIds_.count(std::this_thread::get_id()) != 0) {
      throw std::logic_error("ThreadPool::stop() cannot be called from a worker thread");
    }
    state_ = State::Stopping;
    notEmpty_.notify_all();
    notFull_.notify_all();
    threads.swap(threads_);
  }

  // 锁外 join，避免工作线程退出时还需获取 mutex_ 造成死锁
  for (auto& t : threads) {
    if (t.joinable()) t.join();
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    queue_.clear();  // 丢弃尚未执行的任务
    pendingCount_ = 0;
    workerIds_.clear();
    state_ = State::Stopped;
    drainCv_.notify_all();
    notFull_.notify_all();
  }
}

bool ThreadPool::isRunning() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return state_ == State::Running;
}

size_t ThreadPool::queueSize() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return queue_.size();
}

void ThreadPool::addTask(Task task) {
  std::unique_lock<std::mutex> lock(mutex_);
  if (state_ != State::Running) return;

  // 队列满时阻塞等待，直到有空位或线程池停止
  notFull_.wait(lock, [this] { return state_ != State::Running || !isFull(); });
  if (state_ != State::Running) return;

  // 先入队后计数：push_back 抛异常时 pendingCount_ 保持不变
  queue_.push_back(std::move(task));
  ++pendingCount_;
  notEmpty_.notify_one();
}

bool ThreadPool::tryAddTask(Task task) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (state_ != State::Running || isFull()) return false;

  queue_.push_back(std::move(task));
  ++pendingCount_;
  notEmpty_.notify_one();
  return true;
}

bool ThreadPool::tryAddTask(Task task, std::chrono::milliseconds timeout) {
  std::unique_lock<std::mutex> lock(mutex_);
  if (state_ != State::Running) return false;

  if (!notFull_.wait_for(lock, timeout,
                         [this] { return state_ != State::Running || !isFull(); })) {
    return false;  // 超时
  }
  if (state_ != State::Running) return false;

  queue_.push_back(std::move(task));
  ++pendingCount_;
  notEmpty_.notify_one();
  return true;
}

void ThreadPool::waitForAllDone() {
  // 与任务执行完成通知使用同一把 mutex_，避免丢失唤醒
  std::unique_lock<std::mutex> lock(mutex_);
  drainCv_.wait(lock, [this] { return pendingCount_ == 0 || state_ == State::Stopped; });
}

void ThreadPool::threadFunc(size_t id) {
  this_thread::setName(name_ + std::to_string(id));
  {
    std::lock_guard<std::mutex> lock(mutex_);
    workerIds_.insert(std::this_thread::get_id());
  }

  for (;;) {
    Task task;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      notEmpty_.wait(lock, [this] { return state_ != State::Running || !queue_.empty(); });
      if (state_ != State::Running) {
        break;  // 已停止：直接退出，不再执行队列中残留任务
      }
      task = std::move(queue_.front());
      queue_.pop_front();
      if (maxQueueSize_ > 0) {
        notFull_.notify_one();
      }
    }

    try {
      task();
    } catch (...) {
      // 任务异常不得终止工作线程或进程
    }

    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (pendingCount_ > 0 && --pendingCount_ == 0) {
        drainCv_.notify_all();
      }
    }
  }

  std::lock_guard<std::mutex> lock(mutex_);
  workerIds_.erase(std::this_thread::get_id());
}

bool ThreadPool::isFull() const {
  return maxQueueSize_ > 0 && queue_.size() >= maxQueueSize_;
}

}  // namespace thread
}  // namespace pickup
