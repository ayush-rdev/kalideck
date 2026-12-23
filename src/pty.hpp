#pragma once

#include "config.hpp"
#include "docker.hpp"
#include "http.hpp"
#include "json.hpp"

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace kalideck {

struct TermSession {
  std::string id;
  std::string label;
  std::string backend;  // docker | native
  int cols = 100;
  int rows = 30;
  std::int64_t created_ms = 0;
  std::int64_t last_active_ms = 0;
  std::int64_t orphan_since_ms = 0;
  std::int64_t exited_at_ms = 0;
  std::atomic<bool> exited{false};
  std::atomic<bool> closed{false};
  int exit_code = 0;

  // Docker PTY state
  std::string docker_exec_id;
  std::unique_ptr<docker::HijackConn> docker_conn;

  // Native PTY state (POSIX fd or Windows ConPTY handles)
  int native_fd = -1;
  std::int64_t native_pid = -1;
#ifdef _WIN32
  void* win_hpc = nullptr;
  void* win_in_write = nullptr;
  void* win_out_read = nullptr;
  void* win_process = nullptr;
  void* win_thread = nullptr;
#endif

  std::mutex mu;
  std::deque<std::string> ring;
  std::size_t ring_bytes = 0;
  std::unordered_set<std::shared_ptr<http::WebSocket>> clients;
  std::thread reader_thread;

  void ring_push_locked(const std::string& data);
  void broadcast_binary(const std::string& data);
  void broadcast_text(const std::string& json_str);
  void write_input(const std::string& data);
  void resize(const docker::Client& docker, int c, int r);
  void terminate(const docker::Client& docker);
};

class TerminalManager {
 public:
  TerminalManager(const Config& cfg, const docker::Client& docker);
  ~TerminalManager();

  std::string effective_mode() const;

  std::shared_ptr<TermSession> open(const std::string& preset,
                                    const std::string& cmd,
                                    int cols,
                                    int rows,
                                    std::string* err = nullptr);

  std::shared_ptr<TermSession> get(const std::string& id);
  bool kill(const std::string& id);
  void attach_ws(std::shared_ptr<TermSession> term, std::shared_ptr<http::WebSocket> ws);
  Json list() const;

 private:
  static constexpr std::size_t kMaxSessions = 24;
  static constexpr std::int64_t kOrphanMs = 5LL * 60 * 1000;
  static constexpr std::int64_t kExitRetainMs = 90LL * 1000;

  void reap_loop();
  bool open_docker(std::shared_ptr<TermSession>& t, const std::string& preset,
                   const std::string& cmd, int cols, int rows, std::string* err);
  bool open_native(std::shared_ptr<TermSession>& t, const std::string& preset,
                   const std::string& cmd, int cols, int rows, std::string* err);

  const Config& cfg_;
  const docker::Client& docker_;
  mutable std::mutex mu_;
  std::unordered_map<std::string, std::shared_ptr<TermSession>> sessions_;
  std::atomic<bool> stop_reaper_{false};
  std::thread reaper_;
};

}  // namespace kalideck
