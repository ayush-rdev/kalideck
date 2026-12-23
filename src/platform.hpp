#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace kalideck::plat {

namespace fs = std::filesystem;

#ifdef _WIN32
using socket_t = std::uintptr_t;
inline constexpr socket_t kInvalidSocket = ~static_cast<socket_t>(0);
#else
using socket_t = int;
inline constexpr socket_t kInvalidSocket = -1;
#endif

// Process/socket lifecycle
void init_platform();
void shutdown_platform();
void close_socket(socket_t fd);
int last_socket_error();
bool set_socket_timeouts(socket_t fd, int recv_ms, int send_ms);

// Platform identification
std::string os_name();       // linux | termux | macos | windows
std::string arch_name();     // x86_64 | arm64 | ...
std::string hostname();
std::string kernel_release();
std::string current_user();
std::string default_shell();
fs::path home_dir();
fs::path executable_path();
bool is_termux();
bool is_wsl();
bool is_root();
int cpu_cores();
double uptime_seconds();

// Environment & filesystem
std::optional<std::string> get_env(const char* key);
std::string get_env_or(const char* key, const std::string& fallback);
std::optional<fs::path> find_in_path(const std::string& binary);
bool file_exists(const fs::path& p);
std::optional<std::string> read_text_file(const fs::path& p, std::size_t max_bytes = 8 * 1024 * 1024);
// Writes file atomically (write temp + rename) with 0600 permissions on POSIX.
bool write_secret_file(const fs::path& p, const std::string& content);
bool write_file_atomic(const fs::path& p, const std::string& content, bool secret = false);
std::optional<int> file_mode_posix(const fs::path& p);

// Time helpers
std::int64_t unix_ms();
std::int64_t steady_ms();

// CSPRNG backed by OS entropy (getrandom / arc4random_buf / BCryptGenRandom).
bool secure_random_bytes(unsigned char* out, std::size_t len);

// Safe subprocess execution via argv (never invokes a shell unless argv[0] is one).
struct ProcResult {
  int exit_code = -1;
  std::string output;
  bool timed_out = false;
  bool aborted = false;
};

ProcResult run_process(
    const std::vector<std::string>& argv,
    int timeout_ms = 15000,
    const std::optional<fs::path>& cwd = std::nullopt,
    const std::vector<std::pair<std::string, std::string>>& extra_env = {},
    std::function<void(const std::string&)> on_chunk = nullptr,
    std::function<bool()> is_aborted = nullptr,
    std::size_t max_output = 512 * 1024);

// Shell quoting helper (POSIX single-quote escaping).
std::string shell_quote(const std::string& s);

// String helpers
std::string trim(const std::string& s);
std::string to_lower(std::string s);
std::vector<std::string> split(const std::string& s, char delim);
bool starts_with(std::string_view s, std::string_view prefix);
bool ends_with(std::string_view s, std::string_view suffix);

}  // namespace kalideck::plat
