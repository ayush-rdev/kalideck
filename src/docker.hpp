#pragma once

#include "config.hpp"
#include "json.hpp"
#include "platform.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace kalideck::docker {

struct ApiResponse {
  bool ok = false;
  int status = 0;
  std::string body;
  std::string error;
};

struct HijackConn {
  plat::socket_t fd = plat::kInvalidSocket;
  std::string initial_bytes;  // bytes arriving after HTTP 101 \r\n\r\n
  ~HijackConn() { close(); }
  void close() {
    if (fd != plat::kInvalidSocket) {
      plat::close_socket(fd);
      fd = plat::kInvalidSocket;
    }
  }
};

struct ExecResult {
  int exit_code = -1;
  std::string output;
  bool killed = false;
  std::string error;
};

struct PtyHandle {
  std::string exec_id;
  std::unique_ptr<HijackConn> conn;
};

class Client {
 public:
  explicit Client(const Config& cfg);

  bool socket_available() const;
  bool container_running(const std::string& name_or_id = "") const;
  std::string socket_path() const { return sock_path_; }

  ApiResponse api(const std::string& method, const std::string& path,
                  const std::string& json_body = "", int timeout_ms = 20000) const;

  Json containers(bool all = true) const;
  Json container_info(const std::string& id) const;
  ApiResponse container_action(const std::string& id, const std::string& action) const;
  ApiResponse container_remove(const std::string& id) const;
  Json images() const;
  Json stacks() const;

  std::string exec_create(const std::vector<std::string>& cmd,
                          const std::string& user = "",
                          const std::string& workdir = "",
                          const std::vector<std::string>& env = {},
                          bool tty = false,
                          bool stdin_open = false,
                          const std::string& container_override = "") const;

  std::unique_ptr<HijackConn> exec_start_hijack(const std::string& exec_id, bool tty,
                                                int timeout_ms = 20000) const;

  bool exec_resize(const std::string& exec_id, int cols, int rows) const;
  int exec_exit_code(const std::string& exec_id, int tries = 8) const;
  void exec_kill(const std::string& exec_id) const;

  ExecResult exec_run(const std::vector<std::string>& cmd,
                      const std::string& user = "",
                      const std::string& workdir = "",
                      const std::vector<std::string>& env = {},
                      bool tty = false,
                      int cols = 160,
                      int rows = 50,
                      int timeout_ms = 120000,
                      std::function<void(const std::string&)> on_chunk = nullptr,
                      std::function<bool()> is_aborted = nullptr,
                      std::size_t max_output = 600000) const;

  PtyHandle pty_open(const std::vector<std::string>& cmd,
                     const std::string& user,
                     const std::string& workdir,
                     int cols,
                     int rows,
                     std::string* err = nullptr) const;

  // Streams container logs until EOF or stop flag becomes true.
  void logs_follow(const std::string& id,
                   int tail,
                   bool tty,
                   bool follow,
                   std::atomic<bool>& stop_flag,
                   std::function<void(const std::string&)> on_chunk,
                   std::function<void(const std::string&)> on_end) const;

  // Invokes `docker compose` with validated project/files.
  int compose_run(const std::string& project,
                  const std::string& action,
                  const std::string& working_dir,
                  const std::string& config_files,
                  bool remove_volumes,
                  std::function<void(const std::string&)> on_chunk,
                  std::function<bool()> is_aborted) const;

 private:
  plat::socket_t connect_socket() const;

  const Config& cfg_;
  std::string sock_path_;
};

// Demux helper exposed for unit self-tests.
// Pulls one Docker non-TTY frame ([stream,0,0,0,len BE] + payload) from `buf`.
bool demux_pull(std::string& buf, std::string& out_payload);

}  // namespace kalideck::docker
