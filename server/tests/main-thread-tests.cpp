#include "main-thread.hpp"
#include <atomic>
#include <gtest/gtest.h>
#include <stdexcept>
#include <thread>

namespace {

void ProcessTasksUntil(const std::atomic<bool> &done) {
  while (!done) {
    MainThread::get().waitAndProcessTasks(std::chrono::milliseconds(10));
  }
}

} // namespace

TEST(MainThread, RunExecutesOnMainThread) {
  MainThread::get().setCurrentThreadAsMain();
  const std::thread::id mainID = std::this_thread::get_id();

  std::atomic<bool> done = false;
  std::thread::id ranOn;
  bool wasCurrentInOtherThread = true;

  std::jthread other([&] {
    wasCurrentInOtherThread = MainThread::get().isCurrent();
    MainThread::get().run([&] { ranOn = std::this_thread::get_id(); });
    done = true;
  });

  ProcessTasksUntil(done);
  other.join();

  EXPECT_FALSE(wasCurrentInOtherThread);
  EXPECT_EQ(ranOn, mainID);
}

TEST(MainThread, RunFromMainThreadExecutesImmediately) {
  MainThread::get().setCurrentThreadAsMain();

  bool ran = false;
  MainThread::get().run([&] { ran = true; });
  EXPECT_TRUE(ran);
}

TEST(MainThread, RunRethrowsExceptions) {
  MainThread::get().setCurrentThreadAsMain();

  std::atomic<bool> done = false;
  bool caught = false;

  std::jthread other([&] {
    try {
      MainThread::get().run([] { throw std::runtime_error("oops"); });
    } catch (const std::runtime_error &) {
      caught = true;
    }
    done = true;
  });

  ProcessTasksUntil(done);
  other.join();

  EXPECT_TRUE(caught);
}
