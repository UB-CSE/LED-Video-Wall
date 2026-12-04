#include "tests-util.hpp"

#include <tcp.hpp>

#include <chrono>
#include <optional>
#include <poll.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

using namespace std::chrono_literals;

namespace {

constexpr int CanvasWidth = 16;
constexpr int CanvasHeight = 8;
constexpr int MatrixSize = 4;

/**
 * Make a client with one 4x4 matrix at the given canvas position.
 */
std::shared_ptr<Client> makeClient(uint32_t x, uint32_t y,
                                   Rotation rot = Rotation::UP,
                                   uint32_t specWidth = MatrixSize,
                                   uint32_t specHeight = MatrixSize) {
  auto spec = std::make_shared<LEDMatrixSpec>(LEDMatrixSpec{
      .id = "spec",
      .powerLimitAmps = 1.f,
      .width = specWidth,
      .height = specHeight,
  });
  auto matrix = std::make_shared<LEDMatrix>(LEDMatrix{
      .id = "matrix",
      .spec = spec,
      .pos = {.x = x, .y = y, .width = 0, .height = 0, .rot = rot},
  });
  return std::make_shared<Client>(Client{
      .macAddr = 1,
      .matConnections = {{.pin = -1, .matrices = {matrix}}},
  });
}

/**
 * Make a canvas filled with one color. Like the real canvas, it is BGR.
 */
cv::Mat makeCanvas(uint8_t r = 0, uint8_t g = 0, uint8_t b = 0) {
  return cv::Mat(CanvasHeight, CanvasWidth, CV_8UC3, cv::Scalar(b, g, r));
}

/**
 * Read one whole message from a socket, or nothing if none arrives in time.
 */
std::optional<std::vector<uint8_t>>
readMessage(int sock, std::chrono::milliseconds timeout) {
  struct pollfd pfd = {.fd = sock, .events = POLLIN, .revents = 0};
  if (poll(&pfd, 1, static_cast<int>(timeout.count())) <= 0) {
    return std::nullopt;
  }

  uint32_t size = 0;
  if (recv(sock, &size, sizeof(size), MSG_WAITALL) !=
      static_cast<ssize_t>(sizeof(size))) {
    return std::nullopt;
  }
  std::vector<uint8_t> msg(size);
  memcpy(msg.data(), &size, sizeof(size));
  const size_t rest = size - sizeof(size);
  if (recv(sock, msg.data() + sizeof(size), rest, MSG_WAITALL) !=
      static_cast<ssize_t>(rest)) {
    return std::nullopt;
  }
  return msg;
}

/**
 * Get the first pixel (as R, G, B) of the first matrix in a set_leds_batched
 * message encoded as RGB24.
 */
std::array<uint8_t, 3> firstPixel(const std::vector<uint8_t> &msg) {
  const size_t offset = sizeof(SetLEDsBatchedMessageHeader) +
                        sizeof(LEDsBatchEntryHeader) + sizeof(LEDsPixelData);
  return {msg[offset], msg[offset + 1], msg[offset + 2]};
}

/**
 * A sender connected to one end of a socket pair, with the test reading from
 * the other end.
 */
class ClientSenderTest : public Test {
protected:
  std::shared_ptr<Client> m_client = makeClient(0, 0);
  // Not listening on anything; only used to encode frames.
  LEDTCPServer m_server{0, -1, {m_client}, 100.f, ImageEncoding::RGB_24};
  int m_readSocket = -1;
  std::unique_ptr<ClientSender> m_sender;

  void startSender(ClientSender::Clock::duration resendInterval =
                       ClientSender::DefaultResendInterval) {
    int fds[2];
    ASSERT_THAT(socketpair(AF_UNIX, SOCK_STREAM, 0, fds), Eq(0));
    m_readSocket = fds[1];
    m_sender = std::make_unique<ClientSender>(m_server, m_client, fds[0],
                                              resendInterval);
  }

  void TearDown() override {
    m_sender.reset();
    if (m_readSocket >= 0) {
      close(m_readSocket);
    }
  }
};

} // namespace

TEST(ClientRegionHash, SameForIdenticalFrames) {
  auto client = makeClient(4, 0);
  cv::Mat a = makeCanvas(10, 20, 30);
  cv::Mat b = a.clone();
  EXPECT_THAT(LEDTCPServer::hashClientRegion(*client, a),
              Eq(LEDTCPServer::hashClientRegion(*client, b)));
}

TEST(ClientRegionHash, ChangesWhenPixelInRegionChanges) {
  auto client = makeClient(4, 0);
  cv::Mat a = makeCanvas();
  cv::Mat b = a.clone();
  // Last pixel of the client's 4x4 region at (4, 0).
  b.at<cv::Vec3b>(3, 7) = cv::Vec3b(0, 0, 1);
  EXPECT_THAT(LEDTCPServer::hashClientRegion(*client, a),
              Ne(LEDTCPServer::hashClientRegion(*client, b)));
}

TEST(ClientRegionHash, IgnoresPixelsOutsideRegion) {
  auto client = makeClient(4, 0);
  cv::Mat a = makeCanvas();
  cv::Mat b = a.clone();
  // Just outside the region on each side.
  b.at<cv::Vec3b>(0, 3) = cv::Vec3b(255, 255, 255);
  b.at<cv::Vec3b>(0, 8) = cv::Vec3b(255, 255, 255);
  b.at<cv::Vec3b>(4, 4) = cv::Vec3b(255, 255, 255);
  EXPECT_THAT(LEDTCPServer::hashClientRegion(*client, a),
              Eq(LEDTCPServer::hashClientRegion(*client, b)));
}

TEST(ClientRegionHash, UsesRotatedSizeForSidewaysMatrices) {
  // A 2x6 matrix rotated sideways covers 6x2 pixels of the canvas.
  auto client = makeClient(0, 0, Rotation::LEFT, 2, 6);
  cv::Mat a = makeCanvas();

  cv::Mat inside = a.clone();
  inside.at<cv::Vec3b>(1, 5) = cv::Vec3b(1, 1, 1);
  EXPECT_THAT(LEDTCPServer::hashClientRegion(*client, inside),
              Ne(LEDTCPServer::hashClientRegion(*client, a)));

  cv::Mat outside = a.clone();
  outside.at<cv::Vec3b>(2, 0) = cv::Vec3b(1, 1, 1);
  EXPECT_THAT(LEDTCPServer::hashClientRegion(*client, outside),
              Eq(LEDTCPServer::hashClientRegion(*client, a)));
}

TEST_F(ClientSenderTest, SendsFirstFrame) {
  startSender();
  m_sender->submitFrame(makeCanvas(1, 2, 3));

  auto msg = readMessage(m_readSocket, 1000ms);
  ASSERT_TRUE(msg.has_value());
  EXPECT_THAT(get_message_op_code(msg->data()),
              Eq(OperationCode::SET_LEDS_BATCHED));
  EXPECT_THAT(firstPixel(*msg), ElementsAre(1, 2, 3));
}

TEST_F(ClientSenderTest, SkipsUnchangedFrames) {
  startSender();
  cv::Mat frame = makeCanvas(1, 2, 3);

  m_sender->submitFrame(frame);
  ASSERT_TRUE(readMessage(m_readSocket, 1000ms).has_value());

  // Same content, as a new Mat each time like the controller makes.
  for (int i = 0; i < 5; ++i) {
    m_sender->submitFrame(frame.clone());
    std::this_thread::sleep_for(10ms);
  }
  EXPECT_FALSE(readMessage(m_readSocket, 200ms).has_value());
}

TEST_F(ClientSenderTest, SkipsFramesChangedOnlyOutsideRegion) {
  startSender();
  cv::Mat frame = makeCanvas();

  m_sender->submitFrame(frame);
  ASSERT_TRUE(readMessage(m_readSocket, 1000ms).has_value());

  cv::Mat changed = frame.clone();
  changed.at<cv::Vec3b>(7, 15) = cv::Vec3b(255, 255, 255);
  m_sender->submitFrame(changed);
  EXPECT_FALSE(readMessage(m_readSocket, 200ms).has_value());
}

TEST_F(ClientSenderTest, SendsChangedFrame) {
  startSender();
  m_sender->submitFrame(makeCanvas(1, 2, 3));
  ASSERT_TRUE(readMessage(m_readSocket, 1000ms).has_value());

  m_sender->submitFrame(makeCanvas(4, 5, 6));
  auto msg = readMessage(m_readSocket, 1000ms);
  ASSERT_TRUE(msg.has_value());
  EXPECT_THAT(firstPixel(*msg), ElementsAre(4, 5, 6));
}

TEST_F(ClientSenderTest, SendsChangeThenRevert) {
  startSender();
  m_sender->submitFrame(makeCanvas(1, 2, 3));
  ASSERT_TRUE(readMessage(m_readSocket, 1000ms).has_value());

  m_sender->submitFrame(makeCanvas(4, 5, 6));
  ASSERT_TRUE(readMessage(m_readSocket, 1000ms).has_value());

  // Back to the first frame: it differs from the last one sent, so it must go.
  m_sender->submitFrame(makeCanvas(1, 2, 3));
  auto msg = readMessage(m_readSocket, 1000ms);
  ASSERT_TRUE(msg.has_value());
  EXPECT_THAT(firstPixel(*msg), ElementsAre(1, 2, 3));
}

TEST_F(ClientSenderTest, ResendsUnchangedFrameAfterInterval) {
  startSender(100ms);
  cv::Mat frame = makeCanvas(1, 2, 3);

  m_sender->submitFrame(frame);
  ASSERT_TRUE(readMessage(m_readSocket, 1000ms).has_value());

  // Keep submitting the same frame, like the controller does for a static
  // canvas. It should be resent once the interval has passed.
  const auto start = std::chrono::steady_clock::now();
  std::optional<std::vector<uint8_t>> msg;
  while (!msg && std::chrono::steady_clock::now() - start < 2s) {
    m_sender->submitFrame(frame.clone());
    msg = readMessage(m_readSocket, 20ms);
  }
  ASSERT_TRUE(msg.has_value());
  EXPECT_THAT(std::chrono::steady_clock::now() - start, Ge(80ms));
  EXPECT_THAT(firstPixel(*msg), ElementsAre(1, 2, 3));
}
