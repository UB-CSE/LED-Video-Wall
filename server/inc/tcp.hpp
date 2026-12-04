#pragma once

#include "canvas.hpp"
#include "client.hpp"
#include "protocol.hpp"
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <netdb.h>
#include <netinet/in.h>
#include <optional>
#include <set>
#include <string.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h> // for close
#include <unordered_map>
#include <vector>

class ClientConnInfo {
  mutable std::mutex m_mut;
  std::map<uint64_t, int> m_connected;
  std::set<uint64_t> m_disconnected;

  friend class LEDTCPServer;

public:
  explicit ClientConnInfo(const std::vector<std::shared_ptr<Client>> &clients);

  void setConnected(uint64_t addr, int socket);
  std::optional<int> getSocket(uint64_t addr) const;
  void getAllConnected(std::vector<std::pair<uint64_t, int>> &v) const;
  void getAllDisconnected(std::vector<uint64_t> &v) const;
  void setDisconnected(uint64_t addr);
  bool isConnected(uint64_t addr) const;
};

class LEDTCPServer;

/**
 * Sends frames to one connected microcontroller on its own thread.
 *
 * Only the newest frame is kept. If the client can't keep up, frames submitted
 * while a send is in progress replace each other instead of queueing, so a
 * slow link never builds up a backlog of stale frames, and one slow client
 * never holds up the others.
 *
 * The sender owns the socket and closes it when destroyed.
 */
class ClientSender {
  const LEDTCPServer &m_server;
  std::shared_ptr<const Client> m_client;
  int m_socket;

  std::mutex m_mutex;
  std::condition_variable_any m_cv;
  cv::Mat m_pendingFrame;
  bool m_hasPendingFrame = false;

  std::atomic<bool> m_isAlive = true;

  // Declared last so that it starts after all other members are initialized.
  std::jthread m_thread;

  void threadFunc(std::stop_token stopToken);
  bool waitWritable(const std::stop_token &stopToken);
  bool sendAll(const std::stop_token &stopToken,
               const std::vector<uint8_t> &data);

public:
  ClientSender(const LEDTCPServer &server, std::shared_ptr<const Client> client,
               int socket);
  ~ClientSender();

  ClientSender(const ClientSender &) = delete;
  ClientSender &operator=(const ClientSender &) = delete;

  /**
   * Replace the pending frame. Never blocks on the network.
   *
   * @param frame The full canvas pixel matrix. It must not be modified
   *              afterwards, since it is read from the sender thread.
   */
  void submitFrame(const cv::Mat &frame);

  /**
   * Whether the connection is still usable. False after a send error.
   */
  bool isAlive() const { return m_isAlive; }
};

class LEDTCPServer {
  uint16_t m_port;
  int m_socket;
  std::shared_ptr<ClientConnInfo> m_connInfo;
  std::thread m_connHandling;
  std::atomic<bool> m_isRunning = false;

  std::unordered_map<uint64_t, std::shared_ptr<const Client>> m_clients;

  void handle_conns();

  float m_brightnessPercent;
  ImageEncoding m_imageEncoding;

  // One sender per connected client, keyed by MAC address.
  std::mutex m_sendersMutex;
  std::unordered_map<uint64_t, std::unique_ptr<ClientSender>> m_senders;

public:
  LEDTCPServer(uint16_t port, int socket,
               const std::vector<std::shared_ptr<Client>> &clients,
               float brightness_percent, ImageEncoding image_encoding);
  ~LEDTCPServer();

  LEDTCPServer(const LEDTCPServer &) = delete;
  LEDTCPServer &operator=(const LEDTCPServer &) = delete;

  std::shared_ptr<const ClientConnInfo> getConnInfo() const {
    return m_connInfo;
  }

  void start();

  MessageHeader tcp_recv_header(int socket);
  void tcp_recv(int socket, void *data, int size);

  /**
   * Hand a new frame to every connected client's sender. Never blocks on the
   * network. Also cleans up clients whose connections have failed.
   *
   * @param pixelMatrix The full canvas pixel matrix. It must not be modified
   *                    afterwards, since sender threads read it.
   */
  void submitFrame(const cv::Mat &pixelMatrix);

  /**
   * Encode the part of the canvas a client is responsible for as a
   * set_leds_batched message.
   */
  std::vector<uint8_t> encodeSetLEDs(const Client &client,
                                     const cv::Mat &pixelMatrix) const;
};

std::shared_ptr<LEDTCPServer>
create_server(uint32_t addr, uint16_t port,
              const std::vector<std::shared_ptr<Client>> &clients,
              float brightness_percent, ImageEncoding image_encoding);
