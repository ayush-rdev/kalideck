#pragma once

#include "config.hpp"

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace kalideck {

struct Session {
  std::int64_t created_ms = 0;
  std::int64_t last_seen_ms = 0;
  std::int64_t expires_ms = 0;
  std::string ip;
  std::string csrf_token;
};

class AuthManager {
 public:
  explicit AuthManager(const Config& cfg);

  bool locked_out(const std::string& ip);
  void register_attempt(const std::string& ip, bool ok);
  bool verify_password(const std::string& candidate) const;

  struct Created {
    std::string raw_token;
    std::string csrf_token;
    Session session;
  };
  Created create_session(const std::string& ip);
  std::optional<Session> get_session(std::string_view raw_token, bool touch = true);
  void destroy_session(std::string_view raw_token);

  std::string make_session_cookie(std::string_view raw_token, bool is_https) const;
  std::string make_clear_cookie(bool is_https) const;

  static std::string extract_cookie(std::string_view cookie_header, std::string_view name);
  static bool same_origin(std::string_view origin_header, std::string_view host_header,
                          bool allow_missing = false);
  bool check_csrf(const Session& s, std::string_view csrf_header) const;

  std::size_t active_sessions() const;

 private:
  static constexpr std::size_t kMaxSessions = 128;
  static constexpr std::size_t kMaxAttempts = 10000;

  struct Attempt {
    int count = 0;
    std::int64_t until_ms = 0;
    std::int64_t last_ms = 0;
  };

  void gc_locked(std::int64_t now);

  const Config& cfg_;
  mutable std::mutex mu_;
  std::unordered_map<std::string, Session> sessions_;  // keyed by SHA-256 hex of raw token
  std::unordered_map<std::string, Attempt> attempts_;
};

}  // namespace kalideck
