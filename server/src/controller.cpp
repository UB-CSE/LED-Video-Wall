#include "controller.hpp"
#include "canvas.hpp"
#include "tcp.hpp"
#include <cmath>
#include <cstdint>
#include <ctime>
#include <optional>
#include <spdlog/spdlog.h>

EventQueue::EventQueue() = default;

void EventQueue::addEvent(Event event) { m_queue.insert(event); }

void EventQueue::clear() { m_queue.clear(); }

std::optional<Event> EventQueue::tryPopEvent(ns_ts cutoff_time) {
  auto eventIt = m_queue.begin();
  if (eventIt == m_queue.end() || eventIt->timestamp >= cutoff_time) {
    return std::nullopt;
  }

  Event event = *eventIt;
  if (event.period.has_value()) {
    ns_dur period = event.period.value();
    addEvent(Event{
        .timestamp = event.timestamp + period,
        .period = period,
        .element = event.element,
    });
  }
  m_queue.erase(m_queue.begin());
  return event;
}

Controller::Controller(VirtualCanvas &canvas,
                       std::shared_ptr<LEDTCPServer> tcpServer,
                       int64_t nsPerFrame)
    : m_canvas(canvas), m_tcpServer(tcpServer),
      m_clientConnInfo((m_tcpServer != nullptr) ? m_tcpServer->getConnInfo()
                                                : nullptr),
      m_nsPerFrame(nsPerFrame) {
  reinitializeCanvasEvents();
}

Controller::~Controller() { stop(); }

void Controller::start(bool showDebugWindow) {
  if (m_frameThread.joinable()) {
    return;
  }

  m_debugWindowEnabled = showDebugWindow;
  m_frameThread = std::jthread(
      [this](std::stop_token stopToken) { frameThreadFunc(stopToken); });
}

void Controller::stop() {
  if (!m_frameThread.joinable()) {
    return;
  }

  m_frameThread.request_stop();
  m_frameThread.join();
}

void Controller::frameThreadFunc(std::stop_token stopToken) {
  spdlog::info("[Controller] frame thread started");

  while (!stopToken.stop_requested()) {
    if (m_isPaused) {
      frameWait();
      continue;
    }

    try {
      frameExec();
    } catch (const std::exception &e) {
      spdlog::error("[Controller] exception while making frame: {}", e.what());
    }
  }

  spdlog::info("[Controller] frame thread stopped");
}

void Controller::updateDebugWindow() {
  if (!m_debugWindowEnabled) {
    return;
  }

  cv::Mat frame;
  {
    std::lock_guard lock(m_debugFrameMutex);
    if (!m_hasNewDebugFrame) {
      return;
    }
    frame = std::move(m_debugFrame);
    m_hasNewDebugFrame = false;
  }

  cv::namedWindow("Virtual Canvas", cv::WINDOW_NORMAL);
  cv::imshow("Virtual Canvas", frame);
  cv::waitKey(1);
}

void Controller::reinitializeCanvasEvents() {
  m_eventQueue.clear();

  auto cur_time = std::chrono::system_clock::now();
  for (std::shared_ptr element : m_canvas.getElements()) {
    int frameRate = element->getFrameRate();
    if (frameRate > 0) {
      ns_dur period = std::chrono::nanoseconds(1'000'000'000 / frameRate);
      m_eventQueue.addEvent(Event{
          .timestamp = cur_time + period,
          .period = period,
          .element = element,
      });
    }
  }
}

void Controller::frameWait() const {
  struct timespec cur_time;
  clock_gettime(CLOCK_MONOTONIC_RAW, &cur_time);
  int64_t max_sec_as_ns = INT64_MAX / 1'000'000'000;
  int64_t ns_cur_time =
      (cur_time.tv_sec % max_sec_as_ns) * 1'000'000'000 + cur_time.tv_nsec;
  int64_t ns_wait = m_nsPerFrame - (ns_cur_time % m_nsPerFrame);
  struct timespec wait_remaining;
  struct timespec wait = {ns_wait / 1'000'000'000, ns_wait % 1'000'000'000};
  nanosleep(&wait, &wait_remaining);
}

void Controller::frameExec() {
  redrawAll();
  frameWait();

  cv::Mat pixelMatrix;
  {
    std::lock_guard lock(m_canvasMutex);

    auto now = std::chrono::system_clock::now();

    std::optional<Event> eventOpt;
    while (eventOpt = m_eventQueue.tryPopEvent(now), eventOpt.has_value()) {
      auto element = eventOpt->element;
      element->acquireNextFrame();
    }

    m_canvas.pushElementsToPixelMatrix();

    // Copy so that the frame can be sent without holding the canvas lock.
    pixelMatrix = m_canvas.getPixelMatrix().clone();
  }

  if (m_debugWindowEnabled) {
    std::lock_guard lock(m_debugFrameMutex);
    m_debugFrame = pixelMatrix;
    m_hasNewDebugFrame = true;
  }

  setAllLEDs(pixelMatrix);
}

void Controller::setAllLEDs(const cv::Mat &pixelMatrix) {
  if (!m_tcpServer || !m_clientConnInfo) {
    return;
  }

  std::vector<std::pair<uint64_t, int>> conns;
  m_clientConnInfo->getAllConnected(conns);
  for (auto [addr, sock] : conns) {
    m_tcpServer->set_leds(addr, sock, pixelMatrix);
  }
}

void Controller::redrawAll() {
  if (!m_tcpServer || !m_clientConnInfo) {
    return;
  }

  std::vector<std::pair<uint64_t, int>> conns;
  m_clientConnInfo->getAllConnected(conns);
  for (auto [addr, sock] : conns) {
    m_tcpServer->redraw(addr, sock);
  }
}
