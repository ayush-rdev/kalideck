#include "auth.hpp"
#include "crypto.hpp"
#include "platform.hpp"

#include <algorithm>

namespace kalideck {

AuthManager::AuthManager(const Config& cfg) : cfg_(cfg) {}

void AuthManager::gc_locked(std::int64_t now) {
  for (auto it = sessions_.begin(); it != sessions_.end();) {
    if (it->second.expires_ms < now || (now - it->second.last_seen_ms) > cfg_.session_idle_ms) {
      it = sessions_.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = attempts_.begin(); it != attempts_.end();) {
    if (it->second.until_ms < now && (now - it->second.last_ms) > 15 * 60 * 1000) {
      it = attempts_.erase(it);
    } else {
      ++it;
    }
  }
}

bool AuthManager::locked_out(const std::string& ip) {
  std::lock_guard<std::mutex> lk(mu_);
  std::int64_t now = plat::unix_ms();
  auto it = attempts_.find(ip);
  return it != attempts_.end() && it->second.until_ms > now;
}

void AuthManager::register_attempt(const std::string& ip, bool ok) {
  std::lock_guard<std::mutex> lk(mu_);
  std::int64_t now = plat::unix_ms();
  if (ok) {
    attempts_.erase(ip);
    return;
  }
  if (attempts_.size() >= kMaxAttempts) {
    gc_locked(now);
    if (attempts_.size() >= kMaxAttempts) attempts_.clear();
  }
  auto& a = attempts_[ip];
  a.count += 1;
  a.last_ms = now;
  if (a.count >= 5) {
    // 5 fails -> 10s lockout, doubling per additional 5 failures, capped at 5 min.
    int step = std::min((a.count - 5) / 5, 5);
    std::int64_t lock_ms = std::min<std::int64_t>(10000LL << step, 300000LL);
    a.until_ms = now + lock_ms;
  }
}

bool AuthManager::verify_password(const std::string& candidate) const {
  return cfg_.verify_password(candidate);
}

AuthManager::Created AuthManager::create_session(const std::string& ip) {
  std::lock_guard<std::mutex> lk(mu_);
  std::int64_t now = plat::unix_ms();
  gc_locked(now);
  while (sessions_.size() >= kMaxSessions) {
    auto oldest = std::min_element(
        sessions_.begin(), sessions_.end(),
        [](const auto& a, const auto& b) { return a.second.last_seen_ms < b.second.last_seen_ms; });
    if (oldest == sessions_.end()) break;
    sessions_.erase(oldest);
  }
  std::string raw_token = crypto::random_hex(32);
  auto digest = crypto::sha256(raw_token);
  std::string key = crypto::hex_encode(digest.data(), digest.size());

  Session s;
  s.created_ms = now;
  s.last_seen_ms = now;
  s.expires_ms = now + cfg_.session_ttl_ms;
  s.ip = ip;
  s.csrf_token = crypto::random_hex(24);
  sessions_[key] = s;
  return Created{raw_token, s.csrf_token, s};
}

std::optional<Session> AuthManager::get_session(std::string_view raw_token, bool touch) {
  if (raw_token.size() != 64) return std::nullopt;
  auto digest = crypto::sha256(raw_token);
  std::string key = crypto::hex_encode(digest.data(), digest.size());
  std::lock_guard<std::mutex> lk(mu_);
  auto it = sessions_.find(key);
  if (it == sessions_.end()) return std::nullopt;
  std::int64_t now = plat::unix_ms();
  if (it->second.expires_ms < now || (now - it->second.last_seen_ms) > cfg_.session_idle_ms) {
    sessions_.erase(it);
    return std::nullopt;
  }
  if (touch) it->second.last_seen_ms = now;
  return it->second;
}

void AuthManager::destroy_session(std::string_view raw_token) {
  if (raw_token.empty()) return;
  auto digest = crypto::sha256(raw_token);
  std::string key = crypto::hex_encode(digest.data(), digest.size());
  std::lock_guard<std::mutex> lk(mu_);
  sessions_.erase(key);
}

std::string AuthManager::make_session_cookie(std::string_view raw_token, bool is_https) const {
  std::int64_t max_age = cfg_.session_ttl_ms / 1000;
  std::string c = "dk=" + std::string(raw_token) + "; Path=/; HttpOnly; SameSite=Strict; Max-Age=" +
                  std::to_string(max_age);
  if (cfg_.secure_cookie || is_https) c += "; Secure";
  return c;
}

std::string AuthManager::make_clear_cookie(bool is_https) const {
  std::string c = "dk=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0";
  if (cfg_.secure_cookie || is_https) c += "; Secure";
  return c;
}

std::string AuthManager::extract_cookie(std::string_view cookie_header, std::string_view name) {
  if (cookie_header.empty()) return {};
  std::size_t pos = 0;
  while (pos < cookie_header.size()) {
    std::size_t semi = cookie_header.find(';', pos);
    std::string_view part = (semi == std::string_view::npos)
                                ? cookie_header.substr(pos)
                                : cookie_header.substr(pos, semi - pos);
    while (!part.empty() && (part.front() == ' ' || part.front() == '\t')) part.remove_prefix(1);
    std::size_t eq = part.find('=');
    if (eq != std::string_view::npos) {
      std::string_view k = part.substr(0, eq);
      while (!k.empty() && (k.back() == ' ' || k.back() == '\t')) k.remove_suffix(1);
      if (k == name) {
        std::string_view v = part.substr(eq + 1);
        while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.remove_suffix(1);
        return std::string(v);
      }
    }
    if (semi == std::string_view::npos) break;
    pos = semi + 1;
  }
  return {};
}

bool AuthManager::same_origin(std::string_view origin_header, std::string_view host_header,
                              bool allow_missing) {
  if (origin_header.empty()) return allow_missing;
  if (origin_header == "null") return false;
  auto scheme = origin_header.find("://");
  if (scheme == std::string_view::npos) return false;
  std::string_view rest = origin_header.substr(scheme + 3);
  auto slash = rest.find('/');
  std::string_view origin_host = (slash == std::string_view::npos) ? rest : rest.substr(0, slash);
  if (origin_host.empty() || host_header.empty()) return false;
  return plat::to_lower(std::string(origin_host)) == plat::to_lower(std::string(host_header));
}

bool AuthManager::check_csrf(const Session& s, std::string_view csrf_header) const {
  if (csrf_header.empty() || s.csrf_token.empty()) return false;
  return crypto::constant_time_eq(csrf_header, s.csrf_token);
}

std::size_t AuthManager::active_sessions() const {
  std::lock_guard<std::mutex> lk(mu_);
  return sessions_.size();
}

}  // namespace kalideck
