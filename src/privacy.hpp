#pragma once

#include "config.hpp"
#include "docker.hpp"
#include "json.hpp"
#include "tools.hpp"

#include <atomic>
#include <mutex>
#include <string>

namespace kalideck {

class PrivacyManager {
 public:
  PrivacyManager(Config& cfg, const docker::Client& docker, ToolCatalog& tools);

  // Non-blocking: always returns quickly using cached IP checks and triggers
  // async refreshes when requested or stale.
  Json state(bool refresh_direct = false, bool refresh_tor = false);
  Json action(const std::string& act, const Json& params);

  // Real RFC 1928 SOCKS5 greeting check on host:port.
  static bool probe_socks5(const std::string& host, int port, int timeout_ms = 600);
  static Json wireguard_state();
  static bool is_ipv4(std::string_view s);
  static bool is_ipv6(std::string_view s);

 private:
  void kick_ip_check(bool tor, bool force);
  void kick_ipv6_check(bool force);
  void kick_vpn_check(bool force);
  Json fetch_ip_sync(bool tor) const;
  Json fetch_ipv6_sync() const;
  Json fetch_vpn_sync() const;
  std::string effective_mode() const;
  bool tor_installed() const;
  bool proxychains_installed() const;
  bool torsocks_installed() const;
  int proxychains_dns_safe() const;  // 1=yes, 0=no, -1=unknown/absent

  static constexpr int kSocksPort = 9050;

  Config& cfg_;
  const docker::Client& docker_;
  ToolCatalog& tools_;

  mutable std::mutex mu_;
  Json direct_ip_;
  Json direct_ipv6_;
  Json tor_ip_;
  std::int64_t direct_ts_ms_ = 0;
  std::int64_t direct_v6_ts_ms_ = 0;
  std::int64_t tor_ts_ms_ = 0;
  std::atomic<bool> checking_direct_{false};
  std::atomic<bool> checking_ipv6_{false};
  std::atomic<bool> checking_tor_{false};
  std::atomic<bool> checking_vpn_{false};
  mutable std::int64_t vpn_cache_ms_ = 0;
  mutable Json vpn_cache_;
};

}  // namespace kalideck
