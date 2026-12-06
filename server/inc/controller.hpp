#pragma once

#include "canvas.hpp"
#include "client.hpp"
#include "tcp.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

using ns_ts = std::chrono::time_point<std::chrono::system_clock,
                                      std::chrono::nanoseconds>;
using ns_dur = std::chrono::nanoseconds;

struct Event;

struct Event {
  ns_ts timestamp;
  std::optional<ns_dur> period;
  std::shared_ptr<Element> element;
};

class EventQueue {
  static bool eventCompare(const Event &a, const Event &b) {
    return a.timestamp < b.timestamp;
  }

  std::multiset<Event, decltype(eventCompare) *> m_queue{eventCompare};

public:
  EventQueue();

  void clear();
  void addEvent(Event evnt);
  std::optional<Event> tryPopEvent(ns_ts cutoff_time);
};

/**
 * Drives frame rendering and sending.
 *
 * Frames are made and sent on a dedicated frame thread (see start()), while
 * commands and CEF message loop work happen on the main thread. The canvas and
 * the event queue are shared between the two, so any code outside the frame
 * thread that touches either of them must hold the lock returned by lock().
 */
class Controller {
  VirtualCanvas &m_canvas;
  std::shared_ptr<LEDTCPServer> m_tcpServer;
  std::shared_ptr<const ClientConnInfo> m_clientConnInfo;
  EventQueue m_eventQueue;
  int64_t m_nsPerFrame;

  // Guards m_canvas and m_eventQueue.
  std::mutex m_canvasMutex;

  std::atomic<bool> m_isPaused = false;

  bool m_debugWindowEnabled = false;
  std::mutex m_debugFrameMutex;
  cv::Mat m_debugFrame;
  bool m_hasNewDebugFrame = false;

  std::jthread m_frameThread;

public:
  Controller(VirtualCanvas &canvas, std::shared_ptr<LEDTCPServer> tcpServer,
             int64_t nsPerFrame);
  ~Controller();

  Controller(const Controller &) = delete;
  Controller &operator=(const Controller &) = delete;

  /**
   * Start making and sending frames on the frame thread.
   *
   * @param showDebugWindow If true, frames are made available to
   *                        updateDebugWindow() for display.
   */
  void start(bool showDebugWindow);

  /**
   * Stop the frame thread and wait for it to exit. Safe to call if the thread
   * is not running.
   */
  void stop();

  /**
   * Lock the canvas and event queue so they can be safely accessed from
   * outside the frame thread (e.g. when processing commands).
   */
  [[nodiscard]] std::unique_lock<std::mutex> lock() {
    return std::unique_lock(m_canvasMutex);
  }

  void setPaused(bool isPaused) { m_isPaused = isPaused; }
  bool isPaused() const { return m_isPaused; }

  /**
   * Show the latest frame in the debug window, if there is a new one. GUI
   * functions must be called from the main thread on some platforms (macOS),
   * so this must be called periodically from the main thread.
   */
  void updateDebugWindow();

  /**
   * Clears the event queue and re-initializes it with the current canvas
   * elements. This should get called whenever a new element gets added to the
   * canvas or an element's framerate gets changed.
   *
   * The caller must hold the lock from lock() if the frame thread is running.
   */
  void reinitializeCanvasEvents();

private:
  void frameThreadFunc(std::stop_token stopToken);

  /**
   * Make and send one frame.
   */
  void frameExec();

  /**
   * Send a pixel matrix to the microcontroller clients.
   */
  void setAllLEDs(const cv::Mat &pixelMatrix);

  /**
   * Send a re-draw message to all microcontroller clients.
   */
  void redrawAll();

  void frameWait() const;
};
