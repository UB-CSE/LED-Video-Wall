#include "main-thread.hpp"

#include <exception>

void MainThread::setCurrentThreadAsMain() {
  m_mainThreadID = std::this_thread::get_id();
  m_hasMainThread = true;
}

bool MainThread::isCurrent() const {
  return !m_hasMainThread || std::this_thread::get_id() == m_mainThreadID;
}

void MainThread::run(const std::function<void()> &func) {
  if (isCurrent()) {
    func();
    return;
  }

  Task task{.func = &func, .done = {}};
  std::future<void> future = task.done.get_future();

  {
    std::lock_guard lock(m_tasksMutex);
    m_tasks.push_back(&task);
  }
  m_tasksCV.notify_one();

  future.get(); // Re-throws any exception from func.
}

void MainThread::waitAndProcessTasks(std::chrono::milliseconds timeout) {
  std::deque<Task *> tasks;
  {
    std::unique_lock lock(m_tasksMutex);
    m_tasksCV.wait_for(lock, timeout, [this] { return !m_tasks.empty(); });
    tasks.swap(m_tasks);
  }

  for (Task *task : tasks) {
    try {
      (*task->func)();
      task->done.set_value();
    } catch (...) {
      task->done.set_exception(std::current_exception());
    }
  }
}
