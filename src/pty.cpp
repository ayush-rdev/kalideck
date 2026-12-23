#include "pty.hpp"
#include "crypto.hpp"
#include "platform.hpp"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstring>

#ifdef _WIN32
  #include <windows.h>
#else
  #include <errno.h>
  #include <fcntl.h>
  #include <poll.h>
  #include <sys/ioctl.h>
  #include <sys/socket.h>
  #include <sys/wait.h>
  #include <termios.h>
  #include <unistd.h>
  #ifdef __APPLE__
    #include <util.h>
  #else
    #include <pty.h>
  #endif
#endif

namespace kalideck {

namespace {
constexpr std::size_t kRingLimit = 512 * 1024;
constexpr std::size_t kMaxCmdLen = 4096;

bool write_fd_all(int fd, const char* data, std::size_t len) {
#ifdef _WIN32
  (void)fd; (void)data; (void)len;
  return false;
#else
  std::size_t off = 0;
  while (off < len) {
    ssize_t w = ::write(fd, data + off, len - off);
    if (w <= 0) {
      if (w < 0 && errno == EINTR) continue;
      return false;
    }
    off += static_cast<std::size_t>(w);
  }
  return true;
#endif
}
}  // namespace

void TermSession::ring_push_locked(const std::string& data) {
  if (data.empty()) return;
  ring.push_back(data);
  ring_bytes += data.size();
  while (ring_bytes > kRingLimit && ring.size() > 1) {
    ring_bytes -= ring.front().size();
    ring.pop_front();
  }
}

void TermSession::broadcast_binary(const std::string& data) {
  std::vector<std::shared_ptr<http::WebSocket>> targets;
  {
    std::lock_guard<std::mutex> lk(mu);
    ring_push_locked(data);
    targets.assign(clients.begin(), clients.end());
  }
  for (auto& ws : targets) ws->send_binary(data);
}

void TermSession::broadcast_text(const std::string& json_str) {
  std::vector<std::shared_ptr<http::WebSocket>> targets;
  {
    std::lock_guard<std::mutex> lk(mu);
    targets.assign(clients.begin(), clients.end());
  }
  for (auto& ws : targets) ws->send_text(json_str);
}

void TermSession::write_input(const std::string& data) {
  if (exited.load() || closed.load() || data.empty()) return;
#ifdef _WIN32
  if (win_in_write) {
    DWORD written = 0;
    WriteFile(static_cast<HANDLE>(win_in_write), data.data(),
              static_cast<DWORD>(data.size()), &written, nullptr);
  }
#else
  if (backend == "docker" && docker_conn && docker_conn->fd != plat::kInvalidSocket) {
    std::lock_guard<std::mutex> lk(mu);
    if (docker_conn && docker_conn->fd != plat::kInvalidSocket) {
      ssize_t ignored = ::send(docker_conn->fd, data.data(), data.size(), MSG_NOSIGNAL);
      (void)ignored;
    }
  } else if (backend == "native" && native_fd >= 0) {
    std::lock_guard<std::mutex> lk(mu);
    if (native_fd >= 0) write_fd_all(native_fd, data.data(), data.size());
  }
#endif
}

void TermSession::resize(const docker::Client& docker, int c, int r) {
  c = std::clamp(c, 20, 400);
  r = std::clamp(r, 5, 200);
  cols = c;
  rows = r;
#ifdef _WIN32
  if (win_hpc) {
    COORD sz{static_cast<SHORT>(c), static_cast<SHORT>(r)};
    ResizePseudoConsole(static_cast<HPCON>(win_hpc), sz);
  }
#else
  if (backend == "docker" && !docker_exec_id.empty()) {
    docker.exec_resize(docker_exec_id, c, r);
  } else if (backend == "native" && native_fd >= 0) {
    struct winsize ws{};
    ws.ws_col = static_cast<unsigned short>(c);
    ws.ws_row = static_cast<unsigned short>(r);
    ::ioctl(native_fd, TIOCSWINSZ, &ws);
  }
#endif
}

void TermSession::terminate(const docker::Client& docker) {
  bool expected = false;
  if (!closed.compare_exchange_strong(expected, true)) return;
#ifdef _WIN32
  (void)docker;
  if (win_process) {
    TerminateProcess(static_cast<HANDLE>(win_process), 130);
    CloseHandle(static_cast<HANDLE>(win_process));
    win_process = nullptr;
  }
  if (win_thread) {
    CloseHandle(static_cast<HANDLE>(win_thread));
    win_thread = nullptr;
  }
  if (win_hpc) {
    ClosePseudoConsole(static_cast<HPCON>(win_hpc));
    win_hpc = nullptr;
  }
  if (win_in_write) {
    CloseHandle(static_cast<HANDLE>(win_in_write));
    win_in_write = nullptr;
  }
  if (win_out_read) {
    CloseHandle(static_cast<HANDLE>(win_out_read));
    win_out_read = nullptr;
  }
#else
  if (backend == "docker") {
    if (!docker_exec_id.empty() && !exited.load()) docker.exec_kill(docker_exec_id);
    if (docker_conn) docker_conn->close();
  } else if (backend == "native") {
    if (native_fd >= 0) {
      ::close(native_fd);
      native_fd = -1;
    }
    if (native_pid > 1) {
      ::kill(static_cast<pid_t>(native_pid), SIGHUP);
      ::kill(static_cast<pid_t>(native_pid), SIGTERM);
      int st = 0;
      for (int i = 0; i < 8; ++i) {
        if (::waitpid(static_cast<pid_t>(native_pid), &st, WNOHANG) == native_pid) {
          native_pid = -1;
          break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
      }
      if (native_pid > 1) {
        ::kill(static_cast<pid_t>(native_pid), SIGKILL);
        ::waitpid(static_cast<pid_t>(native_pid), &st, 0);
        native_pid = -1;
      }
    }
  }
#endif
  if (reader_thread.joinable()) reader_thread.join();
}

// --------------------------------------------------------- TerminalManager ---
TerminalManager::TerminalManager(const Config& cfg, const docker::Client& docker)
    : cfg_(cfg), docker_(docker) {
  reaper_ = std::thread(&TerminalManager::reap_loop, this);
}

TerminalManager::~TerminalManager() {
  stop_reaper_.store(true);
  if (reaper_.joinable()) reaper_.join();
  std::vector<std::shared_ptr<TermSession>> all;
  {
    std::lock_guard<std::mutex> lk(mu_);
    for (auto& [_, s] : sessions_) all.push_back(s);
    sessions_.clear();
  }
  for (auto& s : all) s->terminate(docker_);
}

std::string TerminalManager::effective_mode() const {
  if (cfg_.mode == "docker") return "docker";
  if (cfg_.mode == "native") return "native";
  return docker_.container_running() ? "docker" : "native";
}

bool TerminalManager::open_docker(std::shared_ptr<TermSession>& t,
                                  const std::string& preset,
                                  const std::string& cmd,
                                  int cols,
                                  int rows,
                                  std::string* err) {
  std::vector<std::string> argv;
  std::string user = "hacker";
  std::string workdir = "/work";
  if (preset == "shell") {
    argv = {"/bin/zsh", "-l"};
    t->label = "shell";
  } else if (preset == "root") {
    argv = {"/bin/zsh", "-l"};
    user = "root";
    workdir = "/root";
    t->label = "root";
  } else if (preset == "tui") {
    argv = {"bash", "-lc", "kali-tui"};
    t->label = "kali-tui";
  } else if (preset == "msf") {
    argv = {"bash", "-lc", "msfconsole -q"};
    t->label = "msfconsole";
  } else if (preset == "cmd") {
    std::string trimmed = plat::trim(cmd).substr(0, kMaxCmdLen);
    if (trimmed.empty()) {
      if (err) *err = "empty command";
      return false;
    }
    argv = {"bash", "-lc", trimmed};
    t->label = trimmed.substr(0, 64);
  } else {
    if (err) *err = "unknown preset";
    return false;
  }

  auto handle = docker_.pty_open(argv, user, workdir, cols, rows, err);
  if (handle.exec_id.empty() || !handle.conn) return false;
  t->backend = "docker";
  t->docker_exec_id = std::move(handle.exec_id);
  t->docker_conn = std::move(handle.conn);

  if (!t->docker_conn->initial_bytes.empty()) {
    t->ring_push_locked(t->docker_conn->initial_bytes);
    t->docker_conn->initial_bytes.clear();
  }

  t->reader_thread = std::thread([t, this]() {
#ifndef _WIN32
    char buf[8192];
    while (!t->closed.load() && t->docker_conn && t->docker_conn->fd != plat::kInvalidSocket) {
      struct pollfd pfd{t->docker_conn->fd, POLLIN, 0};
      int pr = ::poll(&pfd, 1, 200);
      if (pr < 0) {
        if (errno == EINTR) continue;
        break;
      }
      if (pr == 0) continue;
      ssize_t n = ::recv(t->docker_conn->fd, buf, sizeof(buf), 0);
      if (n <= 0) break;
      t->last_active_ms = plat::unix_ms();
      t->broadcast_binary(std::string(buf, static_cast<std::size_t>(n)));
    }
#endif
    t->exited.store(true);
    t->exited_at_ms = plat::unix_ms();
    t->orphan_since_ms = t->exited_at_ms;
    Json ex = Json::object();
    ex["t"] = "exit";
    t->broadcast_text(ex.dump());
  });
  return true;
}

bool TerminalManager::open_native(std::shared_ptr<TermSession>& t,
                                  const std::string& preset,
                                  const std::string& cmd,
                                  int cols,
                                  int rows,
                                  std::string* err) {
#ifdef _WIN32
  std::string shell = plat::default_shell();
  std::string cmdline = shell;
  if (preset == "cmd") {
    std::string trimmed = plat::trim(cmd).substr(0, kMaxCmdLen);
    if (trimmed.empty()) {
      if (err) *err = "empty command";
      return false;
    }
    cmdline = "powershell.exe -NoLogo -Command " + trimmed;
    t->label = trimmed.substr(0, 64);
  } else if (preset == "wsl") {
    cmdline = "wsl.exe";
    t->label = "wsl";
  } else {
    t->label = preset;
  }

  HANDLE in_r = nullptr, in_w = nullptr, out_r = nullptr, out_w = nullptr;
  if (!CreatePipe(&in_r, &in_w, nullptr, 0) || !CreatePipe(&out_r, &out_w, nullptr, 0)) {
    if (in_r) CloseHandle(in_r);
    if (in_w) CloseHandle(in_w);
    if (err) *err = "CreatePipe failed";
    return false;
  }
  HPCON hpc = nullptr;
  COORD sz{static_cast<SHORT>(cols), static_cast<SHORT>(rows)};
  HRESULT hr = CreatePseudoConsole(sz, in_r, out_w, 0, &hpc);
  CloseHandle(in_r);
  CloseHandle(out_w);
  if (FAILED(hr)) {
    CloseHandle(in_w);
    CloseHandle(out_r);
    if (err) *err = "CreatePseudoConsole failed";
    return false;
  }

  SIZE_T attr_sz = 0;
  InitializeProcThreadAttributeList(nullptr, 1, 0, &attr_sz);
  std::vector<char> attr_buf(attr_sz);
  STARTUPINFOEXA si{};
  si.StartupInfo.cb = sizeof(si);
  si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attr_buf.data());
  InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &attr_sz);
  UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                            hpc, sizeof(hpc), nullptr, nullptr);
  PROCESS_INFORMATION pi{};
  BOOL ok = CreateProcessA(nullptr, cmdline.data(), nullptr, nullptr, FALSE,
                           EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                           &si.StartupInfo, &pi);
  DeleteProcThreadAttributeList(si.lpAttributeList);
  if (!ok) {
    ClosePseudoConsole(hpc);
    CloseHandle(in_w);
    CloseHandle(out_r);
    if (err) *err = "CreateProcess failed for ConPTY";
    return false;
  }
  t->backend = "native";
  t->win_hpc = hpc;
  t->win_in_write = in_w;
  t->win_out_read = out_r;
  t->win_process = pi.hProcess;
  t->win_thread = pi.hThread;
  t->reader_thread = std::thread([t]() {
    char buf[8192];
    while (!t->closed.load() && t->win_out_read) {
      DWORD got = 0;
      if (!ReadFile(static_cast<HANDLE>(t->win_out_read), buf, sizeof(buf), &got, nullptr) || got == 0)
        break;
      t->last_active_ms = plat::unix_ms();
      t->broadcast_binary(std::string(buf, got));
    }
    t->exited.store(true);
    t->exited_at_ms = plat::unix_ms();
    t->orphan_since_ms = t->exited_at_ms;
    Json ex = Json::object();
    ex["t"] = "exit";
    t->broadcast_text(ex.dump());
  });
  return true;
#else
  std::string shell = plat::default_shell();
  std::vector<std::string> argv;
  if (preset == "shell") {
    argv = {shell, "-l"};
    t->label = plat::is_termux() ? "termux" : "shell";
  } else if (preset == "root") {
    if (plat::is_root()) {
      argv = {shell, "-l"};
    } else if (auto s = plat::find_in_path("sudo")) {
      argv = {s->string(), "-i"};
    } else if (auto su = plat::find_in_path("su")) {
      argv = {su->string(), "-"};
    } else {
      if (err) *err = "no privilege escalation binary (sudo/su) available";
      return false;
    }
    t->label = "root";
  } else if (preset == "tui") {
    if (auto kt = plat::find_in_path("kali-tui")) {
      argv = {kt->string()};
    } else {
      std::string self = plat::executable_path().string();
      argv = {shell, "-lc",
              plat::shell_quote(self) + " tools status; echo ''; exec " + plat::shell_quote(shell) + " -l"};
    }
    t->label = "kali-tui";
  } else if (preset == "msf") {
    if (auto msf = plat::find_in_path("msfconsole")) {
      argv = {msf->string(), "-q"};
    } else {
      if (err) *err = "msfconsole is not installed on this host (start kali-lab or install metasploit)";
      return false;
    }
    t->label = "msfconsole";
  } else if (preset == "cmd") {
    std::string trimmed = plat::trim(cmd).substr(0, kMaxCmdLen);
    if (trimmed.empty()) {
      if (err) *err = "empty command";
      return false;
    }
    argv = {shell, "-lc", trimmed};
    t->label = trimmed.substr(0, 64);
  } else {
    if (err) *err = "unknown preset";
    return false;
  }

  struct winsize ws{};
  ws.ws_col = static_cast<unsigned short>(cols);
  ws.ws_row = static_cast<unsigned short>(rows);
  int master_fd = -1;
  pid_t pid = ::forkpty(&master_fd, nullptr, nullptr, &ws);
  if (pid < 0) {
    if (err) *err = std::string("forkpty failed: ") + std::strerror(errno);
    return false;
  }
  if (pid == 0) {
    // Close any inherited sockets or secret fds before execing the shell.
    long open_max = ::sysconf(_SC_OPEN_MAX);
    int limit = (open_max > 0 && open_max < 4096) ? static_cast<int>(open_max) : 4096;
    for (int f = 3; f < limit; ++f) ::close(f);
    ::setenv("TERM", "xterm-256color", 1);
    ::setenv("COLORTERM", "truecolor", 1);
    auto home = plat::home_dir();
    if (!home.empty()) {
      int ignored = ::chdir(home.c_str());
      (void)ignored;
    }
    std::vector<char*> cargv;
    cargv.reserve(argv.size() + 1);
    for (const auto& s : argv) cargv.push_back(const_cast<char*>(s.c_str()));
    cargv.push_back(nullptr);
    ::execvp(cargv[0], cargv.data());
    std::string e = "exec failed: " + argv[0] + ": " + std::strerror(errno) + "\r\n";
    ssize_t ignored = ::write(STDOUT_FILENO, e.data(), e.size());
    (void)ignored;
    _exit(127);
  }

  int fl = ::fcntl(master_fd, F_GETFL, 0);
  if (fl >= 0) ::fcntl(master_fd, F_SETFL, fl | O_NONBLOCK);
  t->backend = "native";
  t->native_fd = master_fd;
  t->native_pid = pid;

  t->reader_thread = std::thread([t]() {
    char buf[8192];
    while (!t->closed.load() && t->native_fd >= 0) {
      struct pollfd pfd{t->native_fd, POLLIN, 0};
      int pr = ::poll(&pfd, 1, 200);
      if (pr < 0) {
        if (errno == EINTR) continue;
        break;
      }
      if (pr == 0) continue;
      ssize_t n = ::read(t->native_fd, buf, sizeof(buf));
      if (n > 0) {
        t->last_active_ms = plat::unix_ms();
        t->broadcast_binary(std::string(buf, static_cast<std::size_t>(n)));
      } else if (n == 0) {
        break;
      } else {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) continue;
        break;  // EIO on slave close
      }
    }
    int st = 0;
    if (t->native_pid > 1) {
      if (::waitpid(static_cast<pid_t>(t->native_pid), &st, WNOHANG) == t->native_pid) {
        t->exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
        t->native_pid = -1;
      }
    }
    t->exited.store(true);
    t->exited_at_ms = plat::unix_ms();
    t->orphan_since_ms = t->exited_at_ms;
    Json ex = Json::object();
    ex["t"] = "exit";
    ex["exitCode"] = t->exit_code;
    t->broadcast_text(ex.dump());
  });
  return true;
#endif
}

std::shared_ptr<TermSession> TerminalManager::open(const std::string& preset,
                                                   const std::string& cmd,
                                                   int cols,
                                                   int rows,
                                                   std::string* err) {
  {
    std::lock_guard<std::mutex> lk(mu_);
    if (sessions_.size() >= kMaxSessions) {
      if (err) *err = "too many active terminal sessions (limit 24)";
      return nullptr;
    }
  }
  cols = std::clamp(cols, 20, 400);
  rows = std::clamp(rows, 5, 200);

  auto t = std::make_shared<TermSession>();
  t->id = crypto::random_hex(6);
  t->cols = cols;
  t->rows = rows;
  t->created_ms = plat::unix_ms();
  t->last_active_ms = t->created_ms;

  std::string mode = effective_mode();
  bool ok = (mode == "docker") ? open_docker(t, preset, cmd, cols, rows, err)
                               : open_native(t, preset, cmd, cols, rows, err);
  if (!ok) return nullptr;

  std::lock_guard<std::mutex> lk(mu_);
  sessions_[t->id] = t;
  return t;
}

std::shared_ptr<TermSession> TerminalManager::get(const std::string& id) {
  std::lock_guard<std::mutex> lk(mu_);
  auto it = sessions_.find(id);
  return it == sessions_.end() ? nullptr : it->second;
}

bool TerminalManager::kill(const std::string& id) {
  std::shared_ptr<TermSession> t;
  {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = sessions_.find(id);
    if (it == sessions_.end()) return false;
    t = it->second;
    sessions_.erase(it);
  }
  t->terminate(docker_);
  return true;
}

void TerminalManager::attach_ws(std::shared_ptr<TermSession> term,
                                std::shared_ptr<http::WebSocket> ws) {
  std::string replay;
  {
    std::lock_guard<std::mutex> lk(term->mu);
    term->orphan_since_ms = 0;
    term->last_active_ms = plat::unix_ms();
    term->clients.insert(ws);
    for (const auto& chunk : term->ring) replay += chunk;
  }

  Json ready = Json::object();
  ready["t"] = "ready";
  ready["term"] = term->id;
  ready["label"] = term->label;
  ready["backend"] = term->backend;
  ws->send_text(ready.dump());
  if (!replay.empty()) ws->send_binary(replay);

  std::string msg;
  bool is_bin = false;
  while (ws->read_message(msg, is_bin)) {
    term->last_active_ms = plat::unix_ms();
    if (is_bin) {
      term->write_input(msg);
      continue;
    }
    Json j;
    if (!Json::parse(msg, j)) continue;
    std::string kind = j.at("t").as_string();
    if (kind == "resize") {
      int c = static_cast<int>(j.at("cols").as_int(0));
      int r = static_cast<int>(j.at("rows").as_int(0));
      if (c > 0 && r > 0) term->resize(docker_, c, r);
    } else if (kind == "in") {
      term->write_input(j.at("d").as_string());
    } else if (kind == "kill") {
      kill(term->id);
      break;
    }
  }

  std::lock_guard<std::mutex> lk(term->mu);
  term->clients.erase(ws);
  if (term->clients.empty() && !term->exited.load()) {
    term->orphan_since_ms = plat::unix_ms();
  }
  term->last_active_ms = plat::unix_ms();
}

Json TerminalManager::list() const {
  std::lock_guard<std::mutex> lk(mu_);
  Json arr = Json::array();
  for (const auto& [_, t] : sessions_) {
    std::lock_guard<std::mutex> tl(t->mu);
    Json j = Json::object();
    j["id"] = t->id;
    j["label"] = t->label;
    j["backend"] = t->backend;
    j["cols"] = t->cols;
    j["rows"] = t->rows;
    j["clients"] = static_cast<std::int64_t>(t->clients.size());
    j["exited"] = t->exited.load();
    j["createdAt"] = t->created_ms;
    arr.push_back(std::move(j));
  }
  return arr;
}

void TerminalManager::reap_loop() {
  while (!stop_reaper_.load()) {
    for (int i = 0; i < 30 && !stop_reaper_.load(); ++i) {
      std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    if (stop_reaper_.load()) break;
    std::int64_t now = plat::unix_ms();
    std::vector<std::shared_ptr<TermSession>> victims;
    {
      std::lock_guard<std::mutex> lk(mu_);
      for (auto it = sessions_.begin(); it != sessions_.end();) {
        auto& t = it->second;
        bool drop = false;
        {
          std::lock_guard<std::mutex> tl(t->mu);
          if (t->exited.load() && t->clients.empty() && t->exited_at_ms > 0 &&
              (now - t->exited_at_ms) > kExitRetainMs) {
            drop = true;
          } else if (!t->exited.load() && t->clients.empty() && t->orphan_since_ms > 0 &&
                     (now - t->orphan_since_ms) > kOrphanMs) {
            drop = true;
          }
        }
        if (drop) {
          victims.push_back(t);
          it = sessions_.erase(it);
        } else {
          ++it;
        }
      }
    }
    for (auto& v : victims) v->terminate(docker_);
  }
}

}  // namespace kalideck
