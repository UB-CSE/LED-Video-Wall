#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <thread>

/**
 * Runs work on the main thread.
 *
 * Some APIs (CEF, GUI windows on macOS) must only be used from the main thread.
 * Other threads can use run() to execute such work on the main thread and wait
 * for it to finish. The main thread must periodically call
 * waitAndProcessTasks() for queued tasks to execute.
 */
class MainThread final {
public:
  static MainThread &get() {
    static MainThread instance;
    return instance;
  }

  MainThread(const MainThread &) = delete;
  MainThread &operator=(const MainThread &) = delete;

  /**
   * Designate the calling thread as the main thread. Call once at startup.
   *
   * If this is never called (e.g. in unit tests), run() executes tasks
   * immediately on the calling thread.
   */
  void setCurrentThreadAsMain();

  /**
   * @return True if the calling thread is the main thread, or if no main thread
   *         has been designated.
   */
  bool isCurrent() const;

  /**
   * Execute a function on the main thread and wait for it to complete. If
   * called from the main thread, the function executes immediately. Exceptions
   * thrown by the function are re-thrown in the calling thread.
   *
   * IMPORTANT: The main thread must never block waiting on something (e.g. a
   * mutex) that the caller of this function may be holding, or it will
   * deadlock.
   */
  void run(const std::function<void()> &func);

  /**
   * Wait up to `timeout` for tasks to be queued, then execute all queued tasks.
   * Returns early as soon as tasks have been executed. Must only be called from
   * the main thread.
   */
  void waitAndProcessTasks(std::chrono::milliseconds timeout);

private:
  MainThread() = default;

  struct Task {
    const std::function<void()> *func;
    std::promise<void> done;
  };

  std::atomic<bool> m_hasMainThread = false;
  std::atomic<std::thread::id> m_mainThreadID;

  std::mutex m_tasksMutex;
  std::condition_variable m_tasksCV;
  std::deque<Task *> m_tasks;
};
