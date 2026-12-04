#include "tcp.hpp"
#include "canvas.hpp"
#include "client.hpp"
#include "protocol.hpp"
#include <chrono>
#include <fcntl.h>
#include <iostream>
#include <iterator>
#include <map>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <opencv2/core.hpp>
#include <optional>
#include <poll.h>
#include <ranges>
#include <spdlog/spdlog.h>
#include <string_view>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

const int MAX_WAITING_CLIENTS = 256;

constexpr int SENDER_POLL_TIMEOUT_MS = 100;

/**
 * Most unsent bytes the kernel may hold for a client before the socket stops
 * being writable. Keeping this small means the kernel never holds more than
 * about one frame, so a new frame is never stuck behind a backlog of stale
 * ones.
 */
constexpr int NOT_SENT_LOW_WATER_BYTES = 4096;

// Fallback send buffer size where TCP_NOTSENT_LOWAT isn't available.
constexpr int FALLBACK_SEND_BUFFER_BYTES = 32 * 1024;

/**
 * Set the options for a client socket that keep latency low.
 */
static void configure_client_socket(int sock) {
  // Send each frame straight away instead of letting Nagle's algorithm hold
  // the end of it back while waiting for an ACK (which the ESP32 may delay).
  int enable = 1;
  if (setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &enable, sizeof(enable)) < 0) {
    spdlog::warn("[LEDTCPServer] failed to set TCP_NODELAY: {}",
                 strerror(errno));
  }

#ifdef TCP_NOTSENT_LOWAT
  int lowat = NOT_SENT_LOW_WATER_BYTES;
  if (setsockopt(sock, IPPROTO_TCP, TCP_NOTSENT_LOWAT, &lowat, sizeof(lowat)) <
      0) {
    spdlog::warn("[LEDTCPServer] failed to set TCP_NOTSENT_LOWAT: {}",
                 strerror(errno));
  }
#else
  int sndbuf = FALLBACK_SEND_BUFFER_BYTES;
  if (setsockopt(sock, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf)) < 0) {
    spdlog::warn("[LEDTCPServer] failed to set SO_SNDBUF: {}", strerror(errno));
  }
#endif
}

void LEDTCPServer::handle_conns() {
  listen(m_socket, MAX_WAITING_CLIENTS);

  while (m_isRunning) {
    int client_socket = accept(m_socket, nullptr, nullptr);
    if (client_socket < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        continue;
      }

      spdlog::error("[LEDTCPServer] accept failed: {}", strerror(errno));
      break;
    }

    int flags = fcntl(client_socket, F_GETFL, 0);
    if (flags == -1) {
      close(client_socket);
      continue;
    }
    if (fcntl(client_socket, F_SETFL, flags | O_NONBLOCK) == -1) {
      close(client_socket);
      continue;
    }
    configure_client_socket(client_socket);
    CheckInMessage msg{};
    MessageHeader *header = &msg.header;
    *header = tcp_recv_header(client_socket);
    if (msg.header.op_code != OperationCode::CHECK_IN ||
        msg.header.size != sizeof(CheckInMessage)) {
      spdlog::error("[LEDTCPServer] expected check-in message, got invalid "
                    "op-code or message size");
      close(client_socket);
      continue;
    }
    tcp_recv(client_socket, &(msg.mac_address),
             sizeof(msg) - sizeof(MessageHeader));
    uint64_t mac_addr = 0;
    memcpy(&mac_addr, &(msg.mac_address), 6);

    const std::string macAddrString =
        std::format("{:02x}:{:02x}:{:02x}:{:02x}:{:02x}:{:02x}",
                    unsigned(msg.mac_address[0]), unsigned(msg.mac_address[1]),
                    unsigned(msg.mac_address[2]), unsigned(msg.mac_address[3]),
                    unsigned(msg.mac_address[4]), unsigned(msg.mac_address[5]));
    spdlog::info("[LEDTCPServer] got message from {}", macAddrString);

    auto it = m_clients.find(mac_addr);
    if (!(it == m_clients.end())) {
      const std::shared_ptr<const Client> &c = it->second;

      // If the client reconnects before its old socket has disconnected,
      // stop the old sender (which closes the old socket) and mark the client
      // as disconnected.
      std::unique_ptr<ClientSender> old_sender;
      {
        std::lock_guard lock(m_sendersMutex);
        auto sender_it = m_senders.find(c->macAddr);
        if (sender_it != m_senders.end()) {
          old_sender = std::move(sender_it->second);
          m_senders.erase(sender_it);
        }
      }
      m_connInfo->setDisconnected(c->macAddr);
      old_sender.reset();

      spdlog::info("[LEDTCPServer] accepted client {} (socket {})",
                   macAddrString, client_socket);

      uint8_t num_pins = c->matConnections.size();
      std::vector<PinInfo> pin_info;
      for (const MatricesConnection &conn : c->matConnections) {
        uint32_t max_leds = 0;
        for (const std::shared_ptr<LEDMatrix> &mat : conn.matrices) {
          max_leds += mat->spec->width * mat->spec->height;
        }
        LEDType led_type = (conn.pin < 0) ? LEDType::HUB75 : LEDType::WS2811;
        pin_info.push_back((PinInfo){conn.pin, led_type, max_leds});
      }
      std::vector<uint8_t> encoded_msg =
          encode_set_config(pin_info, m_imageEncoding);
      struct pollfd pfd = {client_socket, POLLOUT, -1};
      poll(&pfd, 1, -1);
      send(client_socket, encoded_msg.data(), encoded_msg.size(), 0);
      spdlog::info("[LEDTCPServer] sent set_config to {}", macAddrString);

      {
        std::lock_guard lock(m_sendersMutex);
        m_senders[c->macAddr] =
            std::make_unique<ClientSender>(*this, c, client_socket);
      }
      m_connInfo->setConnected(c->macAddr, client_socket);
    } else {
      spdlog::error("[LEDTCPServer] did not recognize MAC address {}",
                    macAddrString);
      close(client_socket);
    }
  }
}

std::shared_ptr<LEDTCPServer>
create_server(uint32_t addr, uint16_t port,
              const std::vector<std::shared_ptr<Client>> &clients,
              float brightness_percent, ImageEncoding image_encoding) {
  struct protoent *protocol_entry = getprotobyname("tcp");
  const int tcp_protocol_num = protocol_entry->p_proto;

  int server_socket = socket(AF_INET, SOCK_STREAM, tcp_protocol_num);
  if (server_socket == -1) {
    spdlog::error("[LEDTCPServer] socket() failed: ", strerror(errno));
    return nullptr;
  }

  int enable = 1;
  setsockopt(server_socket, SOL_SOCKET, SO_REUSEPORT, &enable, sizeof(enable));

  struct sockaddr_in s_addr;
  s_addr.sin_family = AF_INET;
  s_addr.sin_port = htons(port);
  s_addr.sin_addr.s_addr = addr;

  int res = bind(server_socket, (struct sockaddr *)&s_addr, sizeof(s_addr));
  if (res == -1) {
    spdlog::error("[LEDTCPServer] bind() failed: ", strerror(errno));
    return nullptr;
  }

  // Set the socket to non-blocking

  int flags = fcntl(server_socket, F_GETFL, 0);
  if (flags < 0) {
    spdlog::error("[LEDTCPServer] failed to get socket flags: ",
                  strerror(errno));
    close(server_socket);
    return nullptr;
  }

  if (fcntl(server_socket, F_SETFL, flags | O_NONBLOCK) < 0) {
    spdlog::error("[LEDTCPServer] failed to set socket to non-blocking: ",
                  strerror(errno));
    close(server_socket);
    return nullptr;
  }

  return std::make_shared<LEDTCPServer>(port, server_socket, clients,
                                        brightness_percent, image_encoding);
}

LEDTCPServer::LEDTCPServer(uint16_t port, int sock,
                           const std::vector<std::shared_ptr<Client>> &clients,
                           float brightnessPercent, ImageEncoding imageEncoding)
    : m_port(port), m_socket(sock),
      m_connInfo(std::make_shared<ClientConnInfo>(clients)),
      m_brightnessPercent(brightnessPercent), m_imageEncoding(imageEncoding) {

  m_brightnessPercent = std::clamp(m_brightnessPercent, 1.f, 100.f);

  for (const std::shared_ptr<Client> &client : clients) {
    m_clients[client->macAddr] = client;
  }
}

LEDTCPServer::~LEDTCPServer() {
  if (m_isRunning) {
    m_isRunning = false;
    m_connHandling.join();
  }
  {
    // Each sender closes its own socket.
    std::lock_guard lock(m_sendersMutex);
    m_senders.clear();
  }
  close(m_socket);

  spdlog::info("[LEDTCPServer] stopped (port {})", m_port);
}

void LEDTCPServer::start() {
  if (!m_isRunning) {
    m_isRunning = true;
    m_connHandling = std::thread(&LEDTCPServer::handle_conns, this);
  }
}

ClientConnInfo::ClientConnInfo(
    const std::vector<std::shared_ptr<Client>> &clients) {
  for (const std::shared_ptr<Client> &c : clients) {
    m_disconnected.insert(c->macAddr);
  }
}

void ClientConnInfo::setConnected(uint64_t addr, int sock) {
  std::lock_guard lock(m_mut);
  if (!m_connected.contains(addr)) {
    m_disconnected.erase(addr);
    m_connected[addr] = sock;
  }
}

std::optional<int> ClientConnInfo::getSocket(uint64_t addr) const {
  std::lock_guard lock(m_mut);
  auto conn = m_connected.find(addr);
  if (conn != m_connected.end()) {
    return conn->second;
  }
  return std::nullopt;
}

void ClientConnInfo::getAllConnected(
    std::vector<std::pair<uint64_t, int>> &v) const {
  std::lock_guard lock(m_mut);
  for (const auto &[addr, sock] : m_connected) {
    v.emplace_back(addr, sock);
  }
}

void ClientConnInfo::getAllDisconnected(std::vector<uint64_t> &v) const {
  std::lock_guard lock(m_mut);
  for (uint64_t addr : m_disconnected) {
    v.push_back(addr);
  }
}

void ClientConnInfo::setDisconnected(uint64_t addr) {
  std::lock_guard lock(m_mut);
  if (!m_disconnected.contains(addr)) {
    m_connected.erase(addr);
    m_disconnected.insert(addr);
  }
}

bool ClientConnInfo::isConnected(uint64_t addr) const {
  std::lock_guard lock(m_mut);
  return m_connected.contains(addr);
}

MessageHeader LEDTCPServer::tcp_recv_header(int sock) {
  MessageHeader header{};
  struct pollfd pfd = {.fd = sock, .events = POLLIN, .revents = 0};
  ssize_t total = 0;
  while (total < static_cast<ssize_t>(sizeof(MessageHeader))) {
    poll(&pfd, 1, -1);
    const ssize_t recvSize =
        recv(sock, (char *)&header + total, sizeof(header) - total, 0);
    if (recvSize < 0) {
      spdlog::error("[LEDTCPServer] error receiving header: {}",
                    strerror(errno));
    } else {
      total += recvSize;
    }
  }
  return header;
}

void LEDTCPServer::tcp_recv(int sock, void *data, int size) {
  struct pollfd pfd = {.fd = sock, .events = POLLIN, .revents = 0};
  poll(&pfd, 1, -1);
  ssize_t total = 0;
  while (total < size) {
    poll(&pfd, 1, -1);
    const ssize_t recvSize = recv(sock, (char *)data + total, size - total, 0);
    if (recvSize < 0) {
      spdlog::error("[LEDTCPServer] error receiving: {}", strerror(errno));
    } else {
      total += recvSize;
    }
  }
}

/**
 * Get the area of the canvas a matrix displays.
 */
static cv::Rect matrix_canvas_rect(const LEDMatrix &ledmat) {
  int width = static_cast<int>(ledmat.spec->width);
  int height = static_cast<int>(ledmat.spec->height);
  // swap width and height if rotated +/-90 degrees
  if (ledmat.pos.rot == Rotation::LEFT || ledmat.pos.rot == Rotation::RIGHT) {
    std::swap(width, height);
  }
  return {static_cast<int>(ledmat.pos.x), static_cast<int>(ledmat.pos.y), width,
          height};
}

static uint64_t hash_combine(uint64_t seed, uint64_t value) {
  // 64-bit variant of boost::hash_combine.
  return seed ^ (value + 0x9e3779b97f4a7c15ULL + (seed << 12) + (seed >> 4));
}

uint64_t LEDTCPServer::hashClientRegion(const Client &client,
                                        const cv::Mat &pixelMatrix) {
  uint64_t hash = 0;
  for (const MatricesConnection &conn : client.matConnections) {
    for (const std::shared_ptr<LEDMatrix> &ledmat : conn.matrices) {
      const cv::Mat region = pixelMatrix(matrix_canvas_rect(*ledmat));
      // The region's rows aren't contiguous in memory (it's a view into the
      // full canvas), so hash it row by row.
      const size_t row_bytes = region.cols * region.elemSize();
      for (int row = 0; row < region.rows; ++row) {
        const std::string_view bytes(
            reinterpret_cast<const char *>(region.ptr(row)), row_bytes);
        hash = hash_combine(hash, std::hash<std::string_view>{}(bytes));
      }
    }
  }
  return hash;
}

std::vector<uint8_t>
LEDTCPServer::encodeSetLEDs(const Client &client,
                            const cv::Mat &pixelMatrix) const {
  std::vector<LEDsBatchEntryData> leds_batches;
  for (const MatricesConnection &conn : client.matConnections) {
    uint64_t total_size = 0;
    int8_t pin = conn.pin;

    std::vector<std::shared_ptr<LEDsPixelData>> matrices;

    // This loop processes each submatrix (corresponding to a ledstrip) one at a
    // time. pixel_buf points to the next part of the temp_buf for the current
    // submatrix. Note that pixel_buf is also updated at the end of each
    // iteration of this loop.
    for (const std::shared_ptr<LEDMatrix> &ledmat : conn.matrices) {
      const size_t pixel_array_size = ledmat->getRGB24PixelArraySize();
      total_size += pixel_array_size;

      std::shared_ptr<LEDsPixelData> outMatrix(
          reinterpret_cast<LEDsPixelData *>(
              new uint8_t[2 * sizeof(uint16_t) + pixel_array_size]));

      const cv::Rect rect = matrix_canvas_rect(*ledmat);
      const uint32_t width = rect.width;
      const Rotation rot = ledmat->pos.rot;

      outMatrix->width = rect.width;
      outMatrix->height = rect.height;

      uint8_t *pixel_buf = outMatrix->pixel_data;

      cv::Mat sub_cvmat = pixelMatrix(rect).clone();
      sub_cvmat.convertTo(sub_cvmat, -1, m_brightnessPercent / 100.0);

      if (rot == Rotation::LEFT) {
        cv::rotate(sub_cvmat, sub_cvmat, cv::ROTATE_90_CLOCKWISE);
      } else if (rot == Rotation::RIGHT) {
        cv::rotate(sub_cvmat, sub_cvmat, cv::ROTATE_90_COUNTERCLOCKWISE);
      } else if (rot == Rotation::DOWN) {
        cv::rotate(sub_cvmat, sub_cvmat, cv::ROTATE_180);
      }

      const uint8_t *data = sub_cvmat.data;
      // todo: brightness_reduction should be configurable!
      // Added brightness percent and removed brightness_reduction;
      const uint32_t num_leds = pixel_array_size / 3;
      for (uint32_t i = 0; (i < num_leds); ++i) {
        uint32_t a = i * 3;
        if (pin < 0 || (i / width) % 2 != 0) {
          pixel_buf[a + 2] = data[a];     // b
          pixel_buf[a + 1] = data[a + 1]; // g
          pixel_buf[a] = data[a + 2];     // r
        } else {
          uint32_t irem = i % width;
          uint32_t b = (((width - 1) - irem) + (i - irem)) * 3;
          pixel_buf[a + 2] = data[b];     // b
          pixel_buf[a + 1] = data[b + 1]; // g
          pixel_buf[a] = data[b + 2];     // r
        }
      }

      matrices.push_back(outMatrix);
    }
    uint32_t num_leds_total = total_size / 3;
    LEDsBatchEntryData batch{
        .gpio_pin = pin,
        .num_leds = num_leds_total,
        .matrices = matrices,
    };
    leds_batches.push_back(batch);
  }
  return encode_set_leds_batched(leds_batches, m_imageEncoding);
}

void LEDTCPServer::submitFrame(const cv::Mat &pixelMatrix) {
  std::vector<std::unique_ptr<ClientSender>> dead_senders;
  {
    std::lock_guard lock(m_sendersMutex);
    for (auto it = m_senders.begin(); it != m_senders.end();) {
      if (!it->second->isAlive()) {
        m_connInfo->setDisconnected(it->first);
        dead_senders.push_back(std::move(it->second));
        it = m_senders.erase(it);
        continue;
      }
      it->second->submitFrame(pixelMatrix);
      ++it;
    }
  }
  // dead_senders are destroyed here, outside the lock. Their threads have
  // already exited, so this doesn't wait long.
}

//
// ClientSender
//

ClientSender::ClientSender(const LEDTCPServer &server,
                           std::shared_ptr<const Client> client, int socket,
                           Clock::duration resendInterval)
    : m_server(server), m_client(std::move(client)), m_socket(socket),
      m_resendInterval(resendInterval),
      m_thread([this](std::stop_token stopToken) { threadFunc(stopToken); }) {}

ClientSender::~ClientSender() {
  m_thread.request_stop();
  m_thread.join();
  close(m_socket);
}

void ClientSender::submitFrame(const cv::Mat &frame) {
  {
    std::lock_guard lock(m_mutex);
    // cv::Mat is reference counted, so this doesn't copy the pixels.
    m_pendingFrame = frame;
    m_hasPendingFrame = true;
  }
  m_cv.notify_one();
}

bool ClientSender::takePendingFrame(cv::Mat &frame) {
  std::lock_guard lock(m_mutex);
  if (!m_hasPendingFrame) {
    return false;
  }
  frame = std::move(m_pendingFrame);
  m_pendingFrame = cv::Mat();
  m_hasPendingFrame = false;
  return true;
}

bool ClientSender::shouldSend(uint64_t hash) const {
  return !m_lastSentHash.has_value() || *m_lastSentHash != hash ||
         Clock::now() - m_lastSendTime >= m_resendInterval;
}

void ClientSender::threadFunc(std::stop_token stopToken) {
  while (!stopToken.stop_requested()) {
    {
      std::unique_lock lock(m_mutex);
      if (!m_cv.wait(lock, stopToken, [this] { return m_hasPendingFrame; })) {
        return; // Stop requested.
      }
    }

    try {
      cv::Mat frame;
      takePendingFrame(frame);
      uint64_t hash = LEDTCPServer::hashClientRegion(*m_client, frame);

      // Skip frames that look the same on this client as the last one sent.
      // Checking before waiting for the socket means a static canvas costs
      // nothing on the network.
      if (!shouldSend(hash)) {
        continue;
      }

      if (!waitWritable(stopToken)) {
        break;
      }

      // A newer frame may have arrived while waiting for room in the socket.
      // If so, send that one instead (unless it turns out to be unchanged).
      cv::Mat newer_frame;
      if (takePendingFrame(newer_frame)) {
        frame = std::move(newer_frame);
        hash = LEDTCPServer::hashClientRegion(*m_client, frame);
        if (!shouldSend(hash)) {
          continue;
        }
      }

      std::vector<uint8_t> msg = m_server.encodeSetLEDs(*m_client, frame);
      if (!sendAll(stopToken, msg)) {
        break;
      }
      m_lastSentHash = hash;
      m_lastSendTime = Clock::now();
    } catch (const std::exception &e) {
      // E.g. a matrix that lies outside the canvas. Drop this frame, but keep
      // the connection.
      spdlog::error("[LEDTCPServer] failed to make frame for client: {}",
                    e.what());
    }
  }
}

bool ClientSender::waitWritable(const std::stop_token &stopToken) {
  while (!stopToken.stop_requested()) {
    struct pollfd pfd = {.fd = m_socket, .events = POLLOUT, .revents = 0};
    const int res = poll(&pfd, 1, SENDER_POLL_TIMEOUT_MS);
    if (res < 0) {
      if (errno == EINTR) {
        continue;
      }
      spdlog::error("[LEDTCPServer] poll failed: {}", strerror(errno));
      m_isAlive = false;
      return false;
    }
    if (res == 0) {
      continue; // Timed out; check for stop and keep waiting.
    }
    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
      spdlog::error("[LEDTCPServer] client connection closed (socket {})",
                    m_socket);
      m_isAlive = false;
      return false;
    }
    if (pfd.revents & POLLOUT) {
      return true;
    }
  }
  return false;
}

bool ClientSender::sendAll(const std::stop_token &stopToken,
                           const std::vector<uint8_t> &data) {
  size_t total_sent = 0;
  while (total_sent < data.size()) {
    const ssize_t sent = send(m_socket, data.data() + total_sent,
                              data.size() - total_sent, MSG_NOSIGNAL);
    if (sent < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        if (!waitWritable(stopToken)) {
          return false;
        }
        continue;
      }
      if (errno == EINTR) {
        continue;
      }
      spdlog::error("[LEDTCPServer] error sending (socket {}): {}", m_socket,
                    strerror(errno));
      m_isAlive = false;
      return false;
    }
    total_sent += sent;
  }
  return true;
}
