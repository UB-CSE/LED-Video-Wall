#pragma once

#include "canvas.hpp"
#include "controller.hpp"
#include "unix-socket-msg-channel-tests.hpp"
#include <atomic>
#include <functional>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <queue>
#include <spdlog/spdlog.h>
#include <string>
#include <string_view>
#include <thread>

struct CommandParser {
  /**
   * Get the next token from a string.
   *
   * Tokens are separated by whitespace.
   *
   * Text between two single quotes or between two double quotes is treated as a
   * token.
   *
   * A backslash escapes the next character, inside or outside of quotes, so
   * that it is taken literally (e.g. \" inside a double-quoted token, or \\
   * for a backslash).
   *
   * @param input Input string. When successful, this gets iterated past the
   *              acquired token.
   * @return The unescaped token if successful, or std::nullopt if no token
   *         could be acquired (only whitespace left, no closing quote, or a
   *         trailing backslash).
   */
  static std::optional<std::string> NextToken(std::string_view &input);

  /**
   * Parses a command line string into a command and arguments.
   *
   * @param input Command line string.
   * @param parsedCommandName First token in the string (command name).
   * @param parsedArgs The rest of the tokens (the command's arguments).
   * @return Success. Fails if there is no command name or a token is
   *         malformed.
   */
  static bool ToArgs(std::string_view input, std::string &parsedCommandName,
                     std::vector<std::string> &parsedArgs);
};

/**
 * Parses and executes a command.
 *
 * @param vCanvas Canvas.
 * @param controller Controller.
 * @param line Command line string to parse.
 * @param isPaused (Output) Will be assigned if the paused state gets changed by
 *                 pause & resume commands.
 * @param isRunning (Output) Will be assigned to `true` if a quit command is
 *                  run.
 * @param logger The command output logger.
 * @return JSON Result, or an empty JSON if there was an invocation error.
 */
nlohmann::json ProcessCommand(VirtualCanvas &vCanvas, Controller &controller,
                              const std::string &line, bool &isPaused,
                              bool &isRunning,
                              std::shared_ptr<spdlog::logger> logger);

class CommandSource {
public:
  virtual ~CommandSource() = default;

  virtual void process() {}

  virtual std::string consumeLatestCommand() = 0;
  virtual void handleResponse(const nlohmann::json &response) {};

  virtual std::shared_ptr<spdlog::logger> getCommandOutputLogger() {
    return spdlog::default_logger();
  }

protected:
  CommandSource() = default;
};

/**
 * A GNU readline command prompt. Processes in a separate thread. Starts up at
 * the first access.
 */
class PromptCommandSource : public CommandSource {
  std::jthread m_thread;

  std::mutex m_mutex;
  std::queue<std::string> m_cmdQueue;

  std::atomic<bool> m_isRunning = true;
  std::atomic<bool> m_isActive = false;

  std::string m_promptName = "ledvw";

  std::shared_ptr<spdlog::logger> m_cmdOutputLogger;

public:
  static PromptCommandSource &get() {
    static PromptCommandSource instance;
    return instance;
  }

  ~PromptCommandSource() override;

  PromptCommandSource(const PromptCommandSource &) = delete;
  PromptCommandSource &operator=(const PromptCommandSource &) = delete;

  void setPromptName(std::string_view name);

  void activate() { m_isActive = true; }
  std::string consumeLatestCommand() override;

  std::shared_ptr<spdlog::logger> getCommandOutputLogger() override {
    return m_cmdOutputLogger;
  }

private:
  PromptCommandSource();

  void threadFunc();
};

class UnixSocketCommandSource : public CommandSource {
  UnixSocketMessageChannel<MessageChannel::Server> m_channel;

  std::queue<std::string> m_cmdQueue;

  std::chrono::steady_clock::time_point m_lastHeartbeatTime;

  std::shared_ptr<spdlog::logger> m_cmdOutputLogger;

public:
  UnixSocketCommandSource(const std::filesystem::path &path);
  ~UnixSocketCommandSource() override = default;

  void process() override;

  std::string consumeLatestCommand() override;
  void handleResponse(const nlohmann::json &response) override;

  std::shared_ptr<spdlog::logger> getCommandOutputLogger() override {
    return m_cmdOutputLogger;
  }
};

/**
 * Receives and executes commands from command sources on a dedicated thread.
 *
 * Commands are executed while holding the controller's canvas lock. Anything
 * a command does that must happen on the main thread is dispatched there via
 * MainThread::run(), so the main thread must keep processing main thread
 * tasks while this thread is running.
 */
class CommandThread {
  VirtualCanvas &m_canvas;
  Controller &m_controller;
  std::vector<CommandSource *> m_sources;
  std::function<void()> m_afterCommand;

  std::atomic<bool> m_isQuitRequested = false;
  std::atomic<bool> m_hasExited = false;

  std::jthread m_thread;

public:
  /**
   * @param afterCommand Optional function called on the command thread after
   *                     each command is executed.
   */
  CommandThread(VirtualCanvas &canvas, Controller &controller,
                std::vector<CommandSource *> sources,
                std::function<void()> afterCommand = {});
  ~CommandThread();

  CommandThread(const CommandThread &) = delete;
  CommandThread &operator=(const CommandThread &) = delete;

  void start();

  /**
   * Stop the thread and wait for it to exit. If called from the main thread,
   * main thread tasks keep getting processed while waiting so that an
   * in-progress command can finish.
   */
  void stop();

  /**
   * @return True if a quit command was executed.
   */
  bool isQuitRequested() const { return m_isQuitRequested; }

private:
  void threadFunc(std::stop_token stopToken);

  /**
   * Execute the next pending command, if there is one.
   * @return True if a command was executed.
   */
  bool processNextCommand();
};
