#include "platform.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>

#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #include <windows.h>
  #include <bcrypt.h>
  #include <io.h>
  #include <direct.h>
#else
  #include <arpa/inet.h>
  #include <errno.h>
  #include <fcntl.h>
  #include <poll.h>
  #include <pwd.h>
  #include <sys/socket.h>
  #include <sys/stat.h>
  #include <sys/time.h>
  #include <sys/utsname.h>
  #include <sys/wait.h>
  #include <unistd.h>
  #ifdef __linux__
    #include <sys/random.h>
    #include <sys/sysinfo.h>
  #endif
  #ifdef __APPLE__
    #include <mach-o/dyld.h>
    #include <sys/sysctl.h>
  #endif
#endif

namespace kalideck::plat {

void init_platform() {
#ifdef _WIN32
  WSADATA wsa{};
  WSAStartup(MAKEWORD(2, 2), &wsa);
#else
  std::signal(SIGPIPE, SIG_IGN);
#endif
}

void shutdown_platform() {
#ifdef _WIN32
  WSACleanup();
#endif
}

void close_socket(socket_t fd) {
  if (fd == kInvalidSocket) return;
#ifdef _WIN32
  ::closesocket(static_cast<SOCKET>(fd));
#else
  ::close(fd);
#endif
}

int last_socket_error() {
#ifdef _WIN32
  return WSAGetLastError();
#else
  return errno;
#endif
}

bool set_socket_timeouts(socket_t fd, int recv_ms, int send_ms) {
#ifdef _WIN32
  DWORD r = static_cast<DWORD>(recv_ms);
  DWORD s = static_cast<DWORD>(send_ms);
  bool ok1 = ::setsockopt(static_cast<SOCKET>(fd), SOL_SOCKET, SO_RCVTIMEO,
                          reinterpret_cast<const char*>(&r), sizeof(r)) == 0;
  bool ok2 = ::setsockopt(static_cast<SOCKET>(fd), SOL_SOCKET, SO_SNDTIMEO,
                          reinterpret_cast<const char*>(&s), sizeof(s)) == 0;
  return ok1 && ok2;
#else
  struct timeval tv_r{recv_ms / 1000, (recv_ms % 1000) * 1000};
  struct timeval tv_s{send_ms / 1000, (send_ms % 1000) * 1000};
  bool ok1 = ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv_r, sizeof(tv_r)) == 0;
  bool ok2 = ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv_s, sizeof(tv_s)) == 0;
  return ok1 && ok2;
#endif
}

bool is_termux() {
#if defined(__ANDROID__)
  return true;
#else
  auto prefix = get_env("PREFIX");
  if (prefix && prefix->find("com.termux") != std::string::npos) return true;
  return file_exists("/data/data/com.termux/files/usr/bin/pkg");
#endif
}

bool is_wsl() {
#ifdef __linux__
  if (get_env("WSL_DISTRO_NAME")) return true;
  auto v = read_text_file("/proc/version", 4096);
  if (v) {
    auto low = to_lower(*v);
    if (low.find("microsoft") != std::string::npos || low.find("wsl") != std::string::npos)
      return true;
  }
#endif
  return false;
}

bool is_root() {
#ifdef _WIN32
  return false;
#else
  return ::geteuid() == 0;
#endif
}

std::string os_name() {
#ifdef _WIN32
  return "windows";
#elif defined(__APPLE__)
  return "macos";
#else
  return is_termux() ? "termux" : "linux";
#endif
}

std::string arch_name() {
#ifdef _WIN32
  SYSTEM_INFO si{};
  GetNativeSystemInfo(&si);
  switch (si.wProcessorArchitecture) {
    case PROCESSOR_ARCHITECTURE_AMD64: return "x86_64";
    case PROCESSOR_ARCHITECTURE_ARM64: return "arm64";
    case PROCESSOR_ARCHITECTURE_INTEL: return "x86";
    default: return "unknown";
  }
#else
  struct utsname u{};
  if (::uname(&u) == 0) {
    std::string m = u.machine;
    if (m == "aarch64") return "arm64";
    return m;
  }
  return "unknown";
#endif
}

std::string hostname() {
#ifdef _WIN32
  char buf[256]{};
  DWORD sz = sizeof(buf);
  if (GetComputerNameA(buf, &sz)) return std::string(buf, sz);
  return "windows";
#else
  char buf[256]{};
  if (::gethostname(buf, sizeof(buf) - 1) == 0) return std::string(buf);
  return "host";
#endif
}

std::string kernel_release() {
#ifdef _WIN32
  return "windows";
#else
  struct utsname u{};
  if (::uname(&u) == 0) return std::string(u.release);
  return "unknown";
#endif
}

std::string current_user() {
#ifdef _WIN32
  return get_env_or("USERNAME", "user");
#else
  if (auto u = get_env("USER"); u && !u->empty()) return *u;
  if (struct passwd* pw = ::getpwuid(::geteuid())) {
    if (pw->pw_name) return pw->pw_name;
  }
  return "user";
#endif
}

fs::path home_dir() {
#ifdef _WIN32
  auto p = get_env("USERPROFILE");
  if (p && !p->empty()) return fs::path(*p);
  return fs::path(".");
#else
  if (auto h = get_env("HOME"); h && !h->empty()) return fs::path(*h);
  if (struct passwd* pw = ::getpwuid(::geteuid())) {
    if (pw->pw_dir) return fs::path(pw->pw_dir);
  }
  return fs::path(".");
#endif
}

std::string default_shell() {
#ifdef _WIN32
  if (auto ps = find_in_path("pwsh.exe")) return ps->string();
  if (auto ps2 = find_in_path("powershell.exe")) return ps2->string();
  return get_env_or("COMSPEC", "cmd.exe");
#else
  if (auto s = get_env("SHELL"); s && !s->empty() && file_exists(*s)) return *s;
  for (const char* cand : {"/bin/zsh", "/usr/bin/zsh", "/bin/bash", "/usr/bin/bash",
                           "/data/data/com.termux/files/usr/bin/zsh",
                           "/data/data/com.termux/files/usr/bin/bash", "/bin/sh"}) {
    if (file_exists(cand)) return cand;
  }
  return "/bin/sh";
#endif
}

fs::path executable_path() {
#ifdef _WIN32
  wchar_t buf[MAX_PATH]{};
  DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
  if (len > 0) return fs::path(std::wstring(buf, len));
  return fs::current_path();
#elif defined(__APPLE__)
  char buf[4096]{};
  uint32_t sz = sizeof(buf);
  if (_NSGetExecutablePath(buf, &sz) == 0) {
    std::error_code ec;
    auto c = fs::canonical(buf, ec);
    return ec ? fs::path(buf) : c;
  }
  return fs::current_path();
#else
  char buf[4096]{};
  ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
  if (n > 0) {
    buf[n] = '\0';
    return fs::path(buf);
  }
  return fs::current_path();
#endif
}

int cpu_cores() {
  unsigned int n = std::thread::hardware_concurrency();
  return n > 0 ? static_cast<int>(n) : 1;
}

double uptime_seconds() {
#ifdef _WIN32
  return static_cast<double>(GetTickCount64()) / 1000.0;
#elif defined(__linux__)
  if (auto raw = read_text_file("/proc/uptime", 256)) {
    std::istringstream iss(*raw);
    double up = 0.0;
    if (iss >> up) return up;
  }
  struct sysinfo si{};
  if (::sysinfo(&si) == 0) return static_cast<double>(si.uptime);
  return 0.0;
#elif defined(__APPLE__)
  struct timeval boottime{};
  size_t len = sizeof(boottime);
  int mib[2] = {CTL_KERN, KERN_BOOTTIME};
  if (sysctl(mib, 2, &boottime, &len, nullptr, 0) == 0) {
    auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    return static_cast<double>(now - boottime.tv_sec);
  }
  return 0.0;
#else
  return 0.0;
#endif
}

std::optional<std::string> get_env(const char* key) {
  if (!key) return std::nullopt;
  const char* v = std::getenv(key);
  if (!v) return std::nullopt;
  return std::string(v);
}

std::string get_env_or(const char* key, const std::string& fallback) {
  auto v = get_env(key);
  return v ? *v : fallback;
}

bool file_exists(const fs::path& p) {
  std::error_code ec;
  return fs::exists(p, ec);
}

std::optional<fs::path> find_in_path(const std::string& binary) {
  if (binary.empty()) return std::nullopt;
  if (binary.find('/') != std::string::npos
#ifdef _WIN32
      || binary.find('\\') != std::string::npos
#endif
  ) {
#ifdef _WIN32
    if (file_exists(binary)) return fs::path(binary);
#else
    if (::access(binary.c_str(), X_OK) == 0) return fs::path(binary);
#endif
    return std::nullopt;
  }
  std::string path_env = get_env_or("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin");
#ifdef _WIN32
  const char sep = ';';
  const std::vector<std::string> exts = {"", ".exe", ".cmd", ".bat"};
#else
  const char sep = ':';
  const std::vector<std::string> exts = {""};
#endif
  for (const auto& dir : split(path_env, sep)) {
    if (dir.empty()) continue;
    for (const auto& ext : exts) {
      fs::path cand = fs::path(dir) / (binary + ext);
#ifdef _WIN32
      std::error_code ec;
      if (fs::is_regular_file(cand, ec)) return cand;
#else
      struct stat st{};
      if (::stat(cand.c_str(), &st) == 0 && S_ISREG(st.st_mode) && ::access(cand.c_str(), X_OK) == 0) {
        return cand;
      }
#endif
    }
  }
  return std::nullopt;
}

std::optional<std::string> read_text_file(const fs::path& p, std::size_t max_bytes) {
  std::ifstream in(p, std::ios::binary);
  if (!in.is_open()) return std::nullopt;
  std::string out;
  std::array<char, 8192> buf{};
  while (in && out.size() < max_bytes) {
    std::size_t want = std::min(buf.size(), max_bytes - out.size());
    in.read(buf.data(), static_cast<std::streamsize>(want));
    std::streamsize got = in.gcount();
    if (got <= 0) break;
    out.append(buf.data(), static_cast<std::size_t>(got));
  }
  return out;
}

bool write_file_atomic(const fs::path& p, const std::string& content, bool secret) {
  std::error_code ec;
  if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
  fs::path tmp = p;
  tmp += ".tmp." + std::to_string(unix_ms());
#ifdef _WIN32
  std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
  if (!out.is_open()) return false;
  out.write(content.data(), static_cast<std::streamsize>(content.size()));
  out.close();
  if (!out) {
    fs::remove(tmp, ec);
    return false;
  }
  fs::rename(tmp, p, ec);
  if (ec) {
    fs::remove(p, ec);
    ec.clear();
    fs::rename(tmp, p, ec);
  }
  return !ec;
#else
  int mode = secret ? 0600 : 0644;
  int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, mode);
  if (fd < 0) return false;
  ::fchmod(fd, mode);
  std::size_t off = 0;
  while (off < content.size()) {
    ssize_t w = ::write(fd, content.data() + off, content.size() - off);
    if (w < 0) {
      if (errno == EINTR) continue;
      ::close(fd);
      ::unlink(tmp.c_str());
      return false;
    }
    off += static_cast<std::size_t>(w);
  }
  ::fsync(fd);
  if (::close(fd) != 0) {
    ::unlink(tmp.c_str());
    return false;
  }
  if (::rename(tmp.c_str(), p.c_str()) != 0) {
    ::unlink(tmp.c_str());
    return false;
  }
  ::chmod(p.c_str(), mode);
  return true;
#endif
}

bool write_secret_file(const fs::path& p, const std::string& content) {
  return write_file_atomic(p, content, true);
}

std::optional<int> file_mode_posix(const fs::path& p) {
#ifdef _WIN32
  (void)p;
  return std::nullopt;
#else
  struct stat st{};
  if (::stat(p.c_str(), &st) != 0) return std::nullopt;
  return static_cast<int>(st.st_mode & 0777);
#endif
}

std::int64_t unix_ms() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

std::int64_t steady_ms() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

bool secure_random_bytes(unsigned char* out, std::size_t len) {
  if (len == 0) return true;
#ifdef _WIN32
  return BCryptGenRandom(nullptr, out, static_cast<ULONG>(len), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#elif defined(__APPLE__)
  ::arc4random_buf(out, len);
  return true;
#elif defined(__linux__)
  std::size_t off = 0;
  while (off < len) {
    ssize_t n = ::getrandom(out + off, len - off, 0);
    if (n < 0) {
      if (errno == EINTR) continue;
      break;
    }
    off += static_cast<std::size_t>(n);
  }
  if (off == len) return true;
  // Fallback to /dev/urandom if getrandom unavailable
  int fd = ::open("/dev/urandom", O_RDONLY);
  if (fd < 0) return false;
  while (off < len) {
    ssize_t n = ::read(fd, out + off, len - off);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      ::close(fd);
      return false;
    }
    off += static_cast<std::size_t>(n);
  }
  ::close(fd);
  return true;
#else
  int fd = ::open("/dev/urandom", O_RDONLY);
  if (fd < 0) return false;
  std::size_t off = 0;
  while (off < len) {
    ssize_t n = ::read(fd, out + off, len - off);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      ::close(fd);
      return false;
    }
    off += static_cast<std::size_t>(n);
  }
  ::close(fd);
  return true;
#endif
}

ProcResult run_process(
    const std::vector<std::string>& argv,
    int timeout_ms,
    const std::optional<fs::path>& cwd,
    const std::vector<std::pair<std::string, std::string>>& extra_env,
    std::function<void(const std::string&)> on_chunk,
    std::function<bool()> is_aborted,
    std::size_t max_output) {
  ProcResult res;
  if (argv.empty()) {
    res.exit_code = 127;
    res.output = "empty argv";
    return res;
  }

#ifdef _WIN32
  SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
  HANDLE rd = nullptr, wr = nullptr;
  if (!CreatePipe(&rd, &wr, &sa, 0)) {
    res.exit_code = 127;
    return res;
  }
  SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

  auto quote_win = [](const std::string& s) {
    if (s.find_first_of(" \t\"") == std::string::npos) return s;
    std::string q = "\"";
    for (char c : s) {
      if (c == '"') q += "\\\"";
      else q += c;
    }
    q += "\"";
    return q;
  };
  std::string cmdline;
  for (std::size_t i = 0; i < argv.size(); ++i) {
    if (i > 0) cmdline += ' ';
    cmdline += quote_win(argv[i]);
  }
  for (const auto& kv : extra_env) {
    SetEnvironmentVariableA(kv.first.c_str(), kv.second.c_str());
  }
  STARTUPINFOA si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdOutput = wr;
  si.hStdError = wr;
  si.hStdInput = nullptr;
  PROCESS_INFORMATION pi{};
  std::string cwd_s = cwd ? cwd->string() : std::string();
  BOOL ok = CreateProcessA(
      nullptr, cmdline.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
      nullptr, cwd ? cwd_s.c_str() : nullptr, &si, &pi);
  CloseHandle(wr);
  if (!ok) {
    CloseHandle(rd);
    res.exit_code = 127;
    res.output = "CreateProcess failed";
    return res;
  }
  std::int64_t deadline = steady_ms() + timeout_ms;
  char buf[4096];
  for (;;) {
    DWORD avail = 0;
    if (PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
      DWORD got = 0;
      if (ReadFile(rd, buf, sizeof(buf), &got, nullptr) && got > 0) {
        std::string chunk(buf, got);
        res.output += chunk;
        if (res.output.size() > max_output) res.output.erase(0, res.output.size() - max_output);
        if (on_chunk) on_chunk(chunk);
      }
      continue;
    }
    if (WaitForSingleObject(pi.hProcess, 25) == WAIT_OBJECT_0) {
      DWORD got = 0;
      while (ReadFile(rd, buf, sizeof(buf), &got, nullptr) && got > 0) {
        std::string chunk(buf, got);
        res.output += chunk;
        if (res.output.size() > max_output) res.output.erase(0, res.output.size() - max_output);
        if (on_chunk) on_chunk(chunk);
      }
      break;
    }
    if (is_aborted && is_aborted()) {
      res.aborted = true;
      TerminateProcess(pi.hProcess, 130);
      break;
    }
    if (timeout_ms > 0 && steady_ms() >= deadline) {
      res.timed_out = true;
      TerminateProcess(pi.hProcess, 124);
      break;
    }
  }
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  res.exit_code = res.aborted ? 130 : (res.timed_out ? 124 : static_cast<int>(code));
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  CloseHandle(rd);
  return res;
#else
  int pipefd[2]{-1, -1};
  if (::pipe(pipefd) != 0) {
    res.exit_code = 127;
    res.output = "pipe() failed";
    return res;
  }
  ::fcntl(pipefd[0], F_SETFD, FD_CLOEXEC);
  ::fcntl(pipefd[1], F_SETFD, FD_CLOEXEC);

  pid_t pid = ::fork();
  if (pid < 0) {
    ::close(pipefd[0]);
    ::close(pipefd[1]);
    res.exit_code = 127;
    res.output = "fork() failed";
    return res;
  }
  if (pid == 0) {
    // Child: own process group so timeout/abort kills descendants cleanly.
    ::setpgid(0, 0);
    ::close(pipefd[0]);
    int devnull = ::open("/dev/null", O_RDONLY);
    if (devnull >= 0) {
      ::dup2(devnull, STDIN_FILENO);
      ::close(devnull);
    }
    ::dup2(pipefd[1], STDOUT_FILENO);
    ::dup2(pipefd[1], STDERR_FILENO);
    ::close(pipefd[1]);
    // Close any inherited sockets or secret fds (defense-in-depth).
    long open_max = ::sysconf(_SC_OPEN_MAX);
    int limit = (open_max > 0 && open_max < 4096) ? static_cast<int>(open_max) : 4096;
    for (int f = 3; f < limit; ++f) ::close(f);

    if (cwd) {
      if (::chdir(cwd->c_str()) != 0) _exit(126);
    }
    for (const auto& [k, v] : extra_env) {
      ::setenv(k.c_str(), v.c_str(), 1);
    }
    std::vector<char*> cargv;
    cargv.reserve(argv.size() + 1);
    for (const auto& s : argv) cargv.push_back(const_cast<char*>(s.c_str()));
    cargv.push_back(nullptr);
    ::execvp(cargv[0], cargv.data());
    std::string err = "exec failed: " + argv[0] + ": " + std::strerror(errno) + "\n";
    ssize_t ignored = ::write(STDERR_FILENO, err.data(), err.size());
    (void)ignored;
    _exit(127);
  }

  ::close(pipefd[1]);
  int flags = ::fcntl(pipefd[0], F_GETFL, 0);
  if (flags >= 0) ::fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);

  std::int64_t deadline = timeout_ms > 0 ? steady_ms() + timeout_ms : 0;
  char buf[8192];
  bool child_done = false;
  int status = 0;

  auto kill_group = [&]() {
    ::kill(-pid, SIGTERM);
    for (int i = 0; i < 10; ++i) {
      pid_t w = ::waitpid(pid, &status, WNOHANG);
      if (w == pid) {
        child_done = true;
        return;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    ::kill(-pid, SIGKILL);
    if (::waitpid(pid, &status, 0) == pid) child_done = true;
  };

  for (;;) {
    if (is_aborted && is_aborted()) {
      res.aborted = true;
      kill_group();
      break;
    }
    if (deadline > 0 && steady_ms() >= deadline) {
      res.timed_out = true;
      kill_group();
      break;
    }
    struct pollfd pfd{pipefd[0], POLLIN, 0};
    int pr = ::poll(&pfd, 1, 50);
    if (pr > 0) {
      ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
      if (n > 0) {
        std::string chunk(buf, static_cast<std::size_t>(n));
        res.output += chunk;
        if (res.output.size() > max_output) {
          res.output.erase(0, res.output.size() - max_output);
        }
        if (on_chunk) on_chunk(chunk);
        continue;
      }
      if (n == 0) break;  // EOF
      if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) break;
    }
    if (!child_done) {
      pid_t w = ::waitpid(pid, &status, WNOHANG);
      if (w == pid) {
        child_done = true;
        // Drain any remaining bytes from pipe
        for (;;) {
          ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
          if (n <= 0) break;
          std::string chunk(buf, static_cast<std::size_t>(n));
          res.output += chunk;
          if (res.output.size() > max_output) {
            res.output.erase(0, res.output.size() - max_output);
          }
          if (on_chunk) on_chunk(chunk);
        }
        break;
      }
    }
  }
  ::close(pipefd[0]);
  if (!child_done) ::waitpid(pid, &status, 0);

  if (res.aborted) {
    res.exit_code = 130;
  } else if (res.timed_out) {
    res.exit_code = 124;
  } else if (WIFEXITED(status)) {
    res.exit_code = WEXITSTATUS(status);
  } else if (WIFSIGNALED(status)) {
    res.exit_code = 128 + WTERMSIG(status);
  } else {
    res.exit_code = 1;
  }
  return res;
#endif
}

std::string shell_quote(const std::string& s) {
  std::string out = "'";
  for (char c : s) {
    if (c == '\'') out += "'\\''";
    else out += c;
  }
  out += "'";
  return out;
}

std::string trim(const std::string& s) {
  std::size_t a = 0;
  while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  std::size_t b = s.size();
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return s.substr(a, b - a);
}

std::string to_lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::vector<std::string> split(const std::string& s, char delim) {
  std::vector<std::string> out;
  std::size_t start = 0;
  for (;;) {
    auto pos = s.find(delim, start);
    if (pos == std::string::npos) {
      out.push_back(s.substr(start));
      break;
    }
    out.push_back(s.substr(start, pos - start));
    start = pos + 1;
  }
  return out;
}

bool starts_with(std::string_view s, std::string_view prefix) {
  return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

bool ends_with(std::string_view s, std::string_view suffix) {
  return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

}  // namespace kalideck::plat
