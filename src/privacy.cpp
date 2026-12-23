#include "privacy.hpp"
#include "platform.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <thread>

#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
#else
  #include <arpa/inet.h>
  #include <fcntl.h>
  #include <netinet/in.h>
  #include <poll.h>
  #include <sys/socket.h>
  #include <sys/stat.h>
  #include <unistd.h>
#endif

namespace kalideck {

namespace {

bool is_valid_cc(std::string_view s) {
  return s.size() == 2 && std::isalpha(static_cast<unsigned char>(s[0])) &&
         std::isalpha(static_cast<unsigned char>(s[1]));
}

Json parse_ip_json(const std::string& raw, bool tor) {
  auto s = raw.find('{');
  auto e = raw.rfind('}');
  if (s != std::string::npos && e != std::string::npos && e > s) {
    Json j;
    if (Json::parse(raw.substr(s, e - s + 1), j) && j.is_object()) {
      std::string ip = j.at("IP").string_or(j.at("ip").as_string());
      if (PrivacyManager::is_ipv4(ip)) {
        Json out = Json::object();
        out["ip"] = ip;
        out["via"] = tor ? "tor" : "direct";
        out["ts"] = plat::unix_ms();
        if (j.contains("IsTor")) out["isTor"] = j.at("IsTor").as_bool(false);
        std::string city = j.at("city").as_string();
        std::string region = j.at("region").as_string();
        std::string country = j.at("country").string_or(j.at("country_name").as_string());
        std::string org = j.at("connection").at("org").string_or(
            j.at("connection").at("isp").string_or(j.at("org").as_string()));
        if (!city.empty()) out["city"] = city;
        if (!region.empty()) out["region"] = region;
        if (!country.empty()) out["country"] = country;
        if (!org.empty()) out["org"] = org;
        return out;
      }
    }
  }
  auto lines = plat::split(raw, '\n');
  for (auto it = lines.rbegin(); it != lines.rend(); ++it) {
    std::string cand = plat::trim(*it);
    if (PrivacyManager::is_ipv4(cand)) {
      Json out = Json::object();
      out["ip"] = cand;
      out["via"] = tor ? "tor" : "direct";
      out["ts"] = plat::unix_ms();
      return out;
    }
  }
  return Json(nullptr);
}

std::string strip_ansi(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '\x1b' && i + 1 < s.size() && s[i + 1] == '[') {
      i += 2;
      while (i < s.size() && !std::isalpha(static_cast<unsigned char>(s[i]))) ++i;
      continue;
    }
    out.push_back(s[i]);
  }
  return out;
}

fs::path tor_data_dir() {
  return plat::home_dir() / ".cache" / "kalideck" / "tor";
}

}  // namespace

PrivacyManager::PrivacyManager(Config& cfg, const docker::Client& docker, ToolCatalog& tools)
    : cfg_(cfg), docker_(docker), tools_(tools) {}

std::string PrivacyManager::effective_mode() const {
  if (cfg_.mode == "docker") return "docker";
  if (cfg_.mode == "native") return "native";
  return docker_.container_running() ? "docker" : "native";
}

bool PrivacyManager::is_ipv4(std::string_view s) {
  auto parts = plat::split(std::string(s), '.');
  if (parts.size() != 4) return false;
  for (const auto& p : parts) {
    if (p.empty() || p.size() > 3) return false;
    int v = 0;
    for (char c : p) {
      if (!std::isdigit(static_cast<unsigned char>(c))) return false;
      v = v * 10 + (c - '0');
    }
    if (v > 255) return false;
  }
  return true;
}

bool PrivacyManager::is_ipv6(std::string_view s) {
  if (s.empty() || s.size() > 45 || s.find(':') == std::string_view::npos) return false;
  for (char c : s) {
    if (!std::isxdigit(static_cast<unsigned char>(c)) && c != ':') return false;
  }
  return true;
}

bool PrivacyManager::probe_socks5(const std::string& host, int port, int timeout_ms) {
#ifdef _WIN32
  (void)host; (void)port; (void)timeout_ms;
  return false;
#else
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return false;
  struct sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(static_cast<std::uint16_t>(port));
  if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
    ::close(fd);
    return false;
  }
  int flags = ::fcntl(fd, F_GETFL, 0);
  ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
  int r = ::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr));
  if (r != 0 && errno != EINPROGRESS) {
    ::close(fd);
    return false;
  }
  if (r != 0) {
    struct pollfd pfd{fd, POLLOUT, 0};
    if (::poll(&pfd, 1, timeout_ms) <= 0) {
      ::close(fd);
      return false;
    }
    int err = 0;
    socklen_t elen = sizeof(err);
    if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &elen) != 0 || err != 0) {
      ::close(fd);
      return false;
    }
  }
  ::fcntl(fd, F_SETFL, flags);
  plat::set_socket_timeouts(fd, timeout_ms, timeout_ms);
  // RFC 1928 greeting: VER=5, NMETHODS=1, METHOD=0 (no auth)
  const unsigned char hello[3] = {0x05, 0x01, 0x00};
  if (::send(fd, hello, 3, MSG_NOSIGNAL) != 3) {
    ::close(fd);
    return false;
  }
  unsigned char reply[2]{};
  ssize_t n = ::recv(fd, reply, 2, 0);
  ::close(fd);
  return n == 2 && reply[0] == 0x05 && reply[1] == 0x00;
#endif
}

Json PrivacyManager::wireguard_state() {
  Json out = Json::object();
  Json ifaces = Json::array();
  bool active = false;
  bool available = false;
#ifdef __linux__
  std::error_code ec;
  if (fs::exists("/sys/class/net", ec)) {
    available = true;
    for (const auto& entry : fs::directory_iterator("/sys/class/net", ec)) {
      std::string name = entry.path().filename().string();
      if (!plat::starts_with(name, "wg-") && name != "wg0" && !plat::starts_with(name, "wg")) continue;
      // Match wg-* or wg0/wg1
      if (name != "wg0" && !plat::starts_with(name, "wg-")) continue;
      bool up = false;
      if (auto fl = plat::read_text_file(entry.path() / "flags", 64)) {
        try {
          unsigned long flags = std::stoul(plat::trim(*fl), nullptr, 16);
          up = (flags & 0x1UL) != 0;
        } catch (...) {}
      }
      if (up) active = true;
      Json item = Json::object();
      item["name"] = name;
      item["up"] = up;
      ifaces.push_back(std::move(item));
    }
  }
#endif
  out["interfaces"] = std::move(ifaces);
  out["active"] = active;
  out["available"] = available;
  out["wgQuick"] = plat::find_in_path("wg-quick").has_value();
  return out;
}

bool PrivacyManager::tor_installed() const {
  if (effective_mode() == "docker") {
    auto m = tools_.probe_status(false);
    return m.count("tor") && m["tor"];
  }
  return plat::find_in_path("tor").has_value();
}

bool PrivacyManager::proxychains_installed() const {
  if (effective_mode() == "docker") {
    auto m = tools_.probe_status(false);
    return m.count("proxychains4") && m["proxychains4"];
  }
  return plat::find_in_path("proxychains4").has_value() ||
         plat::find_in_path("proxychains").has_value();
}

bool PrivacyManager::torsocks_installed() const {
  if (effective_mode() == "docker") {
    auto m = tools_.probe_status(false);
    return m.count("torsocks") && m["torsocks"];
  }
  return plat::find_in_path("torsocks").has_value();
}

int PrivacyManager::proxychains_dns_safe() const {
  if (!proxychains_installed()) return -1;
  std::vector<fs::path> candidates = {
      plat::home_dir() / ".proxychains" / "proxychains.conf",
      "/etc/proxychains4.conf",
      "/etc/proxychains.conf",
  };
  for (const auto& p : candidates) {
    auto raw = plat::read_text_file(p, 65536);
    if (!raw) continue;
    for (const auto& ln : plat::split(*raw, '\n')) {
      std::string t = plat::trim(ln);
      if (t.empty() || t[0] == '#') continue;
      if (t == "proxy_dns" || plat::starts_with(t, "proxy_dns ")) return 1;
    }
    return 0;
  }
  return -1;
}

Json PrivacyManager::fetch_ip_sync(bool tor) const {
  std::string proxy = "127.0.0.1:" + std::to_string(kSocksPort);
  std::vector<std::vector<std::string>> attempts;
  if (tor) {
    attempts.push_back({"curl", "-4", "-m", "20", "-sS", "--socks5-hostname", proxy,
                        "https://check.torproject.org/api/ip"});
    attempts.push_back({"curl", "-4", "-m", "15", "-sS", "--socks5-hostname", proxy,
                        "https://ifconfig.me/ip"});
  } else {
    attempts.push_back({"curl", "-4", "-m", "8", "-sS", "https://ipwho.is/"});
    attempts.push_back({"curl", "-4", "-m", "6", "-sS", "https://check.torproject.org/api/ip"});
    attempts.push_back({"curl", "-4", "-m", "6", "-sS", "https://ifconfig.me/ip"});
  }
  bool use_docker = (effective_mode() == "docker");
  for (const auto& argv : attempts) {
    std::string output;
    int rc = -1;
    if (use_docker) {
      auto r = docker_.exec_run(argv, "", "", {}, false, 120, 30, tor ? 25000 : 12000);
      rc = r.exit_code;
      output = r.output;
    } else {
      auto r = plat::run_process(argv, tor ? 25000 : 12000);
      rc = r.exit_code;
      output = r.output;
    }
    if (rc != 0 || output.empty()) continue;
    Json parsed = parse_ip_json(output, tor);
    if (!parsed.is_null()) return parsed;
  }
  Json err = Json::object();
  err["error"] = tor ? "tor exit check failed (is Tor bootstrapped?)" : "network check failed";
  err["ts"] = plat::unix_ms();
  return err;
}

Json PrivacyManager::fetch_ipv6_sync() const {
  Json out = Json::object();
  out["ts"] = plat::unix_ms();
  auto r = plat::run_process({"curl", "-6", "-m", "4", "-fsS", "https://api64.ipify.org"}, 6000);
  if (r.exit_code == 0) {
    std::string cand = plat::trim(r.output);
    if (is_ipv6(cand)) {
      out["ip"] = cand;
      out["exposed"] = true;
      return out;
    }
  }
  out["exposed"] = false;
  return out;
}

void PrivacyManager::kick_ipv6_check(bool force) {
  std::int64_t now = plat::steady_ms();
  {
    std::lock_guard<std::mutex> lk(mu_);
    if (!force && direct_v6_ts_ms_ > 0 && (now - direct_v6_ts_ms_) < 120000) return;
  }
  bool expected = false;
  if (!checking_ipv6_.compare_exchange_strong(expected, true)) return;
  std::thread([this]() {
    Json res = fetch_ipv6_sync();
    std::int64_t done = plat::steady_ms();
    {
      std::lock_guard<std::mutex> lk(mu_);
      direct_ipv6_ = std::move(res);
      direct_v6_ts_ms_ = done;
    }
    checking_ipv6_.store(false);
  }).detach();
}

void PrivacyManager::kick_ip_check(bool tor, bool force) {
  std::int64_t now = plat::steady_ms();
  {
    std::lock_guard<std::mutex> lk(mu_);
    std::int64_t last = tor ? tor_ts_ms_ : direct_ts_ms_;
    if (!force && last > 0 && (now - last) < 120000) return;
  }
  std::atomic<bool>& flag = tor ? checking_tor_ : checking_direct_;
  bool expected = false;
  if (!flag.compare_exchange_strong(expected, true)) return;

  std::thread([this, tor]() {
    Json res = fetch_ip_sync(tor);
    std::int64_t done = plat::steady_ms();
    {
      std::lock_guard<std::mutex> lk(mu_);
      if (tor) {
        tor_ip_ = std::move(res);
        tor_ts_ms_ = done;
      } else {
        direct_ip_ = std::move(res);
        direct_ts_ms_ = done;
      }
    }
    (tor ? checking_tor_ : checking_direct_).store(false);
  }).detach();
}

Json PrivacyManager::fetch_vpn_sync() const {
  Json out = Json::object();
  auto pv = plat::find_in_path("protonvpn");
  if (!pv) {
    out["available"] = false;
    out["initialized"] = false;
    out["connected"] = false;
    out["lines"] = Json::array();
    return out;
  }
  auto r = plat::run_process({pv->string(), "status"}, 3000);
  if (r.timed_out) {
    out["available"] = true;
    out["initialized"] = false;
    out["connected"] = false;
    out["error"] = "protonvpn CLI timed out (desktop daemon or keyring busy)";
    out["lines"] = Json::array();
    return out;
  }
  std::string clean = strip_ansi(r.output);
  std::string low = plat::to_lower(clean);
  bool not_init = low.find("no profile initialized") != std::string::npos ||
                  low.find("no session") != std::string::npos;
  bool connected = (low.find("status: connected") != std::string::npos) ||
                   (low.find("connected to") != std::string::npos);
  std::string server, ip, proto;
  Json lines = Json::array();
  for (const auto& ln_raw : plat::split(clean, '\n')) {
    std::string ln = plat::trim(ln_raw);
    if (ln.empty()) continue;
    if (plat::starts_with(ln, "ProtonVPN now offers") || plat::starts_with(ln, "Visit https")) continue;
    lines.push_back(ln);
    auto colon = ln.find(':');
    if (colon != std::string::npos) {
      std::string k = plat::to_lower(plat::trim(ln.substr(0, colon)));
      std::string v = plat::trim(ln.substr(colon + 1));
      if (k == "server") server = v;
      else if (k == "exit ip" || k == "your ip" || k == "ip") ip = v;
      else if (k == "protocol") proto = v;
    }
  }
  out["available"] = true;
  out["initialized"] = !not_init;
  out["connected"] = connected;
  out["server"] = server;
  out["ip"] = ip;
  out["protocol"] = proto;
  out["lines"] = not_init ? Json::array() : std::move(lines);
  return out;
}

void PrivacyManager::kick_vpn_check(bool force) {
  std::int64_t now = plat::steady_ms();
  {
    std::lock_guard<std::mutex> lk(mu_);
    if (!force && vpn_cache_ms_ > 0 && (now - vpn_cache_ms_) < 20000) return;
  }
  bool expected = false;
  if (!checking_vpn_.compare_exchange_strong(expected, true)) return;
  std::thread([this]() {
    Json res = fetch_vpn_sync();
    std::int64_t done = plat::steady_ms();
    {
      std::lock_guard<std::mutex> lk(mu_);
      vpn_cache_ = std::move(res);
      vpn_cache_ms_ = done;
    }
    checking_vpn_.store(false);
  }).detach();
}

Json PrivacyManager::state(bool refresh_direct, bool refresh_tor) {
  bool socks_up = probe_socks5("127.0.0.1", kSocksPort, 400);
  // Kick async IP & VPN lookups without ever blocking the HTTP response!
  kick_ip_check(false, refresh_direct);
  kick_ipv6_check(refresh_direct);
  kick_vpn_check(refresh_direct);
  if (socks_up && (refresh_tor || tor_ts_ms_ == 0)) kick_ip_check(true, refresh_tor);

  Json dns = Json::array();
  if (auto resolv = plat::read_text_file("/etc/resolv.conf", 16384)) {
    for (const auto& ln : plat::split(*resolv, '\n')) {
      std::string t = plat::trim(ln);
      if (plat::starts_with(t, "nameserver")) {
        std::istringstream iss(t);
        std::string kw, ip;
        if (iss >> kw >> ip) dns.push_back(ip);
      }
    }
  }

  Json ip_obj = Json::object();
  Json vpn_snap;
  Json v6_snap;
  {
    std::lock_guard<std::mutex> lk(mu_);
    ip_obj["direct"] = direct_ip_.is_null() ? Json(Json::object()) : direct_ip_;
    ip_obj["directChecking"] = checking_direct_.load();
    v6_snap = direct_ipv6_.is_null() ? Json(Json::object()) : direct_ipv6_;
    ip_obj["directIpv6"] = v6_snap;
    ip_obj["directIpv6Checking"] = checking_ipv6_.load();
    ip_obj["tor"] = socks_up ? (tor_ip_.is_null() ? Json(Json::object()) : tor_ip_) : Json(nullptr);
    ip_obj["torChecking"] = checking_tor_.load();
    if (vpn_cache_.is_null()) {
      vpn_snap = Json::object();
      vpn_snap["available"] = plat::find_in_path("protonvpn").has_value();
      vpn_snap["initialized"] = false;
      vpn_snap["connected"] = false;
      vpn_snap["checking"] = checking_vpn_.load();
      vpn_snap["lines"] = Json::array();
    } else {
      vpn_snap = vpn_cache_;
      vpn_snap["checking"] = checking_vpn_.load();
    }
  }

  bool tor_ok = tor_installed();
  bool pc_ok = proxychains_installed();
  bool ts_ok = torsocks_installed();
  int pc_dns = proxychains_dns_safe();
  Json wg_state = wireguard_state();
  bool vpn_active = wg_state.at("active").as_bool(false) || vpn_snap.at("connected").as_bool(false);
  bool v6_exposed = v6_snap.at("exposed").as_bool(false);

  Json leaks = Json::array();
  auto add_leak = [&](const char* id, const char* severity, const char* title, const char* detail) {
    Json item = Json::object();
    item["id"] = id;
    item["severity"] = severity;  // high | warn | ok | info
    item["title"] = title;
    item["detail"] = detail;
    leaks.push_back(std::move(item));
  };

  if (v6_exposed && !vpn_active) {
    add_leak("ipv6_exposed", "high", "Global IPv6 active without VPN",
             "Dual-stack tools may bypass IPv4 SOCKS5 and expose your real ISP IPv6 prefix.");
  } else if (!checking_ipv6_.load()) {
    add_leak("ipv6_ok", "ok", "No unrouted IPv6 egress detected",
             vpn_active ? "VPN interface is up; verify IPv6 kill-switch rules." : "No direct global IPv6 returned.");
  }

  if (!vpn_active) {
    add_leak("no_vpn", "warn", "No WireGuard or ProtonVPN tunnel active",
             "Direct commands, interactive terminals, and UDP traffic leave with your ISP IP.");
  } else {
    add_leak("vpn_ok", "ok", "VPN tunnel active",
             "Verify firewall kill-switch rules drop traffic if the tunnel disconnects.");
  }

  if (!pc_ok) {
    add_leak("proxychains_missing", "warn", "proxychains4 not installed",
             "Tor-routed Quick Runs fail closed (HTTP 400) until proxychains4 is installed.");
  } else if (pc_dns == 0) {
    add_leak("proxychains_dns_leak", "high", "proxy_dns disabled in proxychains config",
             "DNS lookups leak to your local/ISP resolver even when TCP uses Tor.");
  } else if (pc_dns == 1) {
    add_leak("proxychains_ok", "ok", "proxychains4 with proxy_dns enabled",
             "Dynamic TCP binaries route both DNS and TCP through Tor SOCKS5.");
  }

  if (!dns.as_array().empty()) {
    add_leak("dns_local", "warn", "Host DNS operates outside Tor",
             "Use socks5h:// (or Tor DNSPort/Whonix) so interactive tools do not leak queries.");
  }

  add_leak("ld_preload_bypass", "info", "Go static binaries, UDP, and raw scans bypass proxychains",
           "Pass -proxy socks5://127.0.0.1:9050 to subfinder/httpx/nuclei/ffuf and use nmap -sT -Pn.");

  Json tor = Json::object();
  tor["socksUp"] = socks_up;
  tor["socksPort"] = kSocksPort;
  tor["running"] = socks_up;
  tor["mode"] = effective_mode();

  Json tool_flags = Json::object();
  tool_flags["tor"] = tor_ok;
  tool_flags["proxychains"] = pc_ok;
  tool_flags["torsocks"] = ts_ok;
  tool_flags["proxychainsDnsSafe"] = (pc_dns == -1) ? Json(nullptr) : Json(pc_dns == 1);

  Json out = Json::object();
  out["torRoute"] = cfg_.load_state().at("torRoute").as_bool(false);
  out["tor"] = std::move(tor);
  out["tools"] = std::move(tool_flags);
  out["vpn"] = std::move(vpn_snap);
  out["wireguard"] = std::move(wg_state);
  out["ip"] = std::move(ip_obj);
  out["dns"] = std::move(dns);
  out["leaks"] = std::move(leaks);
  out["ts"] = plat::unix_ms();
  return out;
}

Json PrivacyManager::action(const std::string& act, const Json& params) {
  Json res = Json::object();

  if (act == "route_on" || act == "route_off") {
    bool on = (act == "route_on");
    Json patch = Json::object();
    patch["torRoute"] = on;
    cfg_.save_state(patch);
    res["ok"] = true;
    res["torRoute"] = on;
    return res;
  }

  if (act == "tor_start") {
    if (probe_socks5("127.0.0.1", kSocksPort, 300)) {
      res["ok"] = true;
      res["running"] = true;
      return res;
    }
    if (effective_mode() == "docker") {
      std::string torrc_cmd =
          "mkdir -p /tmp/tor-deck && chmod 700 /tmp/tor-deck && "
          "printf 'SocksPort 127.0.0.1:" + std::to_string(kSocksPort) +
          "\\nDataDirectory /tmp/tor-deck\\nPidFile /tmp/tor-deck/tor.pid\\nRunAsDaemon 1\\n' "
          "> /tmp/tor-deck/torrc && chmod 600 /tmp/tor-deck/torrc && "
          "tor --defaults-torrc /tmp/tor-deck/torrc -f /tmp/tor-deck/torrc";
      auto r = docker_.exec_run({"sh", "-c", torrc_cmd}, "", "", {}, false, 120, 30, 20000);
      for (int i = 0; i < 6; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        if (probe_socks5("127.0.0.1", kSocksPort, 500)) break;
      }
      bool up = probe_socks5("127.0.0.1", kSocksPort, 600);
      res["ok"] = up;
      res["running"] = up;
      res["output"] = r.output.substr(0, 2000);
      if (!up) res["error"] = "tor did not open SOCKS5 on 127.0.0.1:" + std::to_string(kSocksPort);
      return res;
    }
    auto tor_bin = plat::find_in_path("tor");
    if (!tor_bin) {
      res["ok"] = false;
      res["error"] = "tor binary not installed on this host";
      return res;
    }
    auto ddir = tor_data_dir();
    std::error_code ec;
    fs::create_directories(ddir, ec);
#ifndef _WIN32
    ::chmod(ddir.c_str(), 0700);
#endif
    fs::path pidf = ddir / "tor.pid";
    fs::path torrc = ddir / "torrc";
    std::string rc_content =
        "SocksPort 127.0.0.1:" + std::to_string(kSocksPort) + "\n"
        "DataDirectory " + ddir.string() + "\n"
        "PidFile " + pidf.string() + "\n"
        "RunAsDaemon 1\n";
    if (!plat::write_secret_file(torrc, rc_content)) {
      res["ok"] = false;
      res["error"] = "failed to write torrc in " + ddir.string();
      return res;
    }
    auto r = plat::run_process(
        {tor_bin->string(), "--defaults-torrc", torrc.string(), "-f", torrc.string()},
        15000);
    for (int i = 0; i < 6; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(400));
      if (probe_socks5("127.0.0.1", kSocksPort, 500)) break;
    }
    bool up = probe_socks5("127.0.0.1", kSocksPort, 600);
    res["ok"] = up;
    res["running"] = up;
    res["output"] = r.output.substr(0, 2000);
    if (!up) res["error"] = "tor failed to open SOCKS5 on 127.0.0.1:" + std::to_string(kSocksPort);
    return res;
  }

  if (act == "tor_stop") {
    if (effective_mode() == "docker") {
      docker_.exec_run({"pkill", "-x", "tor"}, "", "", {}, false, 120, 30, 8000);
    } else {
      fs::path pidf = tor_data_dir() / "tor.pid";
      if (auto pids = plat::read_text_file(pidf, 64)) {
        std::string p = plat::trim(*pids);
        if (!p.empty() && std::all_of(p.begin(), p.end(), [](unsigned char c) { return std::isdigit(c); })) {
          plat::run_process({"kill", "-TERM", p}, 5000);
        }
      }
      // Do not blindly kill system tor unless our PID file didn't stop it
      std::error_code ec;
      fs::remove(pidf, ec);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    bool still_up = probe_socks5("127.0.0.1", kSocksPort, 400);
    res["ok"] = !still_up;
    res["running"] = still_up;
    if (still_up) res["error"] = "tor is still running (managed externally or via systemd)";
    return res;
  }

  if (act == "ip_check") {
    Json ip = fetch_ip_sync(false);
    {
      std::lock_guard<std::mutex> lk(mu_);
      direct_ip_ = ip;
      direct_ts_ms_ = plat::steady_ms();
    }
    res["ok"] = !ip.contains("error");
    res["ip"] = ip;
    if (ip.contains("error")) res["error"] = ip.at("error").as_string();
    return res;
  }

  if (act == "tor_ip_check") {
    if (!probe_socks5("127.0.0.1", kSocksPort, 500)) {
      res["ok"] = false;
      res["error"] = "tor SOCKS5 port is not listening";
      return res;
    }
    Json ip = fetch_ip_sync(true);
    {
      std::lock_guard<std::mutex> lk(mu_);
      tor_ip_ = ip;
      tor_ts_ms_ = plat::steady_ms();
    }
    res["ok"] = !ip.contains("error");
    res["ip"] = ip;
    if (ip.contains("error")) res["error"] = ip.at("error").as_string();
    return res;
  }

  if (act == "vpn_connect") {
    std::string mode = params.at("mode").string_or("fastest");
    std::vector<std::string> argv = {"sudo", "-n", "protonvpn", "connect"};
    if (mode == "country") {
      std::string cc = params.at("cc").as_string();
      std::transform(cc.begin(), cc.end(), cc.begin(),
                     [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
      if (!is_valid_cc(cc)) {
        res["ok"] = false;
        res["error"] = "invalid 2-letter ISO country code";
        return res;
      }
      argv.push_back("--cc");
      argv.push_back(cc);
    } else if (mode == "random") {
      argv.push_back("-r");
    } else if (mode == "tor") {
      argv.push_back("--tor");
    } else if (mode == "securecore") {
      argv.push_back("--sc");
    } else {
      argv.push_back("-f");
    }
    auto r = plat::run_process(argv, 45000);
    {
      std::lock_guard<std::mutex> lk(mu_);
      vpn_cache_ms_ = 0;
    }
    res["ok"] = (r.exit_code == 0);
    res["output"] = r.output.substr(0, 2000);
    res["status"] = fetch_vpn_sync();
    if (r.exit_code != 0) {
      bool needs_sudo = plat::to_lower(r.output).find("password") != std::string::npos ||
                        plat::to_lower(r.output).find("sudo") != std::string::npos;
      res["error"] = needs_sudo
                         ? "sudo needs a password — run sudo kali-deck/setup-sudo.sh once, or use Interactive"
                         : "protonvpn connect failed";
    }
    return res;
  }

  if (act == "vpn_disconnect") {
    auto r = plat::run_process({"sudo", "-n", "protonvpn", "disconnect"}, 30000);
    if (r.exit_code != 0) r = plat::run_process({"protonvpn", "disconnect"}, 30000);
    {
      std::lock_guard<std::mutex> lk(mu_);
      vpn_cache_ms_ = 0;
    }
    res["ok"] = (r.exit_code == 0);
    res["output"] = r.output.substr(0, 2000);
    res["status"] = fetch_vpn_sync();
    if (r.exit_code != 0) res["error"] = "protonvpn disconnect failed";
    return res;
  }

  if (act == "wg_up" || act == "wg_down") {
    std::string name = params.at("name").as_string();
    if (!Config::is_valid_wg_name(name)) {
      res["ok"] = false;
      res["error"] = "invalid WireGuard interface name (must match wg-*)";
      return res;
    }
    std::string verb = (act == "wg_up") ? "up" : "down";
    auto r = plat::run_process({"sudo", "-n", "/usr/local/sbin/kali-deck-wg", verb, name}, 45000);
    res["ok"] = (r.exit_code == 0);
    res["wireguard"] = wireguard_state();
    res["output"] = r.output.substr(0, 2000);
    if (r.exit_code != 0) {
      bool needs_sudo = plat::to_lower(r.output).find("password") != std::string::npos ||
                        plat::to_lower(r.output).find("sudo") != std::string::npos;
      res["error"] = needs_sudo
                         ? "sudo needs a password — run sudo kali-deck/setup-sudo.sh once"
                         : ("wg-quick " + verb + " failed");
    }
    return res;
  }

  res["ok"] = false;
  res["error"] = "unknown privacy action";
  return res;
}

}  // namespace kalideck
