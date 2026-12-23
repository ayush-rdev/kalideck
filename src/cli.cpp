#include "cli.hpp"
#include "auth.hpp"
#include "config.hpp"
#include "crypto.hpp"
#include "docker.hpp"
#include "embedded_assets.hpp"
#include "http.hpp"
#include "llms.hpp"
#include "platform.hpp"
#include "privacy.hpp"
#include "server.hpp"
#include "tools.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <iostream>
#include <thread>

namespace kalideck::cli {

namespace {

std::atomic<bool> g_stop{false};

void on_signal(int) { g_stop.store(true); }

void print_help() {
  std::cout <<
      "kalideck 1.0.0 — C++20 single-binary console for Kali Linux labs\n\n"
      "Usage:\n"
      "  kalideck [serve] [options]       Start the web console server\n"
      "  kalideck setup [--docker|--native|--system]\n"
      "                                   Detect OS/dependencies and set up missing pieces\n"
      "  kalideck doctor [--json]         Check system, Docker, tools, Tor, VPN, and LLMs\n"
      "  kalideck tools status|list|verify|search <q>|install <id...>\n"
      "                                   Inspect or install the 180-tool catalog\n"
      "  kalideck privacy status|tor-start|tor-stop|ip\n"
      "                                   Check Tor SOCKS5, WireGuard, ProtonVPN, and egress IP\n"
      "  kalideck password show|reset|hash [pw]\n"
      "                                   Manage login password (stored mode 0600)\n"
      "  kalideck self-test               Run built-in security & protocol verification suite\n"
      "  kalideck version                 Print version and build target\n\n"
      "Serve options:\n"
      "  --host <addr>                    Bind address (default 127.0.0.1)\n"
      "  --port <port>                    Listen port (default 8080)\n"
      "  --mode <auto|docker|native>      Execution backend (default auto)\n"
      "  --env <path>                     Explicit .env file path\n";
}

int cmd_version() {
  std::cout << "kalideck 1.0.0 (" << plat::os_name() << "/" << plat::arch_name()
            << ", embedded-assets=" << assets::count << ")\n";
  return 0;
}

int cmd_serve(const std::vector<std::string>& args) {
  std::string explicit_env, host_override, mode_override;
  int port_override = 0;
  for (std::size_t i = 0; i < args.size(); ++i) {
    if (args[i] == "--host" && i + 1 < args.size()) host_override = args[++i];
    else if (args[i] == "--port" && i + 1 < args.size()) port_override = std::stoi(args[++i]);
    else if (args[i] == "--mode" && i + 1 < args.size()) mode_override = args[++i];
    else if (args[i] == "--env" && i + 1 < args.size()) explicit_env = args[++i];
    else if (args[i] == "-h" || args[i] == "--help") {
      print_help();
      return 0;
    }
  }

  Config cfg = Config::load(explicit_env.empty() ? fs::path{} : fs::path(explicit_env));
  if (!host_override.empty()) cfg.host = host_override;
  if (port_override > 0 && port_override <= 65535) cfg.port = port_override;
  if (!mode_override.empty()) cfg.mode = plat::to_lower(mode_override);
  cfg.ensure_password();

  std::string pw_note = cfg.password_generated ? ("  generated password: " + cfg.password + "\n") : "";
  DeckApp app(cfg);
  if (!app.start()) {
    std::cerr << "error: failed to bind " << cfg.host << ":" << cfg.port << "\n";
    return 1;
  }

  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);
  std::string display_host = (cfg.host == "0.0.0.0" || cfg.host == "::") ? "127.0.0.1" : cfg.host;
  std::cout << "\n  kalideck 1.0.0\n"
            << "  url:      http://" << display_host << ":" << app.bound_port() << "/\n"
            << "  mode:     " << app.effective_mode() << " (" << plat::os_name() << "/" << plat::arch_name() << ")\n"
            << "  assets:   " << (assets::count > 0 ? "embedded" : "disk") << "\n"
            << "  env:      " << cfg.env_file.string() << "\n"
            << pw_note << "\n";
  if (cfg.host == "0.0.0.0" || cfg.host == "::") {
    std::cout << "  warning:  bound to all interfaces; prefer 127.0.0.1 + Tailscale/SSH tunnel\n\n";
  }
  std::cout << std::flush;

  while (!g_stop.load()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
  }
  app.stop();
  std::cout << "\n  kalideck stopped.\n";
  return 0;
}

int cmd_doctor(const std::vector<std::string>& args) {
  bool as_json = false;
  for (const auto& a : args) if (a == "--json") as_json = true;

  Config cfg = Config::load();
  docker::Client docker(cfg);
  ToolCatalog catalog(cfg, docker);
  LlmManager llms(cfg);

  bool docker_sock = docker.socket_available();
  bool kali_up = docker_sock && docker.container_running();
  std::string mode = (cfg.mode == "docker") ? "docker"
                     : (cfg.mode == "native") ? "native"
                     : (kali_up ? "docker" : "native");
  auto status_map = catalog.probe_status(true);
  int installed = 0;
  for (const auto& [_, ok] : status_map) if (ok) ++installed;

  bool tor_bin = plat::find_in_path("tor").has_value();
  bool tor_socks = PrivacyManager::probe_socks5("127.0.0.1", 9050, 400);
  bool pc_bin = plat::find_in_path("proxychains4").has_value() || plat::find_in_path("proxychains").has_value();
  bool wg_bin = plat::find_in_path("wg-quick").has_value();
  bool pv_bin = plat::find_in_path("protonvpn").has_value();
  Json wg = PrivacyManager::wireguard_state();
  Json llm = llms.status();
  auto env_mode = plat::file_mode_posix(cfg.env_file);
  bool env_secure = !env_mode.has_value() || ((*env_mode & 0077) == 0);

  if (as_json) {
    Json out = Json::object();
    out["os"] = plat::os_name();
    out["arch"] = plat::arch_name();
    out["termux"] = plat::is_termux();
    out["wsl"] = plat::is_wsl();
    out["mode"] = mode;
    out["embeddedAssets"] = static_cast<std::int64_t>(assets::count);
    out["dockerSocket"] = docker_sock;
    out["kaliContainerRunning"] = kali_up;
    out["catalogTotal"] = static_cast<std::int64_t>(catalog.tools().size());
    out["catalogInstalled"] = installed;
    out["torBinary"] = tor_bin;
    out["torSocks5"] = tor_socks;
    out["proxychains"] = pc_bin;
    out["wgQuick"] = wg_bin;
    out["wgInterfaces"] = wg.at("interfaces");
    out["protonvpn"] = pv_bin;
    out["envFile"] = cfg.env_file.string();
    out["envSecure"] = env_secure;
    out["llms"] = llm;
    std::cout << out.dump(2) << "\n";
    return 0;
  }

  auto row = [](const char* level, const std::string& label, const std::string& detail) {
    std::printf("  [%-4s] %-22s %s\n", level, label.c_str(), detail.c_str());
  };
  std::cout << "\nkalideck doctor\n" << std::string(64, '-') << "\n";
  row("PASS", "platform", plat::os_name() + "/" + plat::arch_name() + (plat::is_termux() ? " (termux)" : ""));
  row("PASS", "execution mode", mode + (mode == "native" ? " (local PTY fallback)" : " (container)"));
  row(assets::count > 0 ? "PASS" : "WARN", "embedded UI",
      assets::count > 0 ? (std::to_string(assets::count) + " gzipped assets") : "none (using disk dist/)");
  row(docker_sock ? "PASS" : "WARN", "docker socket", docker_sock ? docker.socket_path() : "not running");
  row(kali_up ? "PASS" : "WARN", "kali-lab container", kali_up ? "running" : "not running (native PTY active)");
  row(installed > 0 ? "PASS" : "WARN", "tool catalog",
      std::to_string(installed) + "/" + std::to_string(catalog.tools().size()) + " detected in " + mode + " mode");
  row(tor_socks ? "PASS" : (tor_bin ? "WARN" : "WARN"), "tor SOCKS5 (:9050)",
      tor_socks ? "active (RFC 1928 ok)" : (tor_bin ? "installed, stopped" : "not installed"));
  row(pc_bin ? "PASS" : "WARN", "proxychains4", pc_bin ? "installed" : "not installed");
  row(wg_bin ? "PASS" : "WARN", "wireguard",
      wg_bin ? (wg.at("active").as_bool(false) ? "tunnel up" : "installed (no active tunnel)") : "not installed");
  row(pv_bin ? "PASS" : "WARN", "protonvpn", pv_bin ? "CLI found" : "not installed");
  row(llm.at("ollama").at("up").as_bool(false) ? "PASS" : "INFO", "ollama",
      llm.at("ollama").at("up").as_bool(false) ? "running" : (llm.at("ollama").at("binary").as_bool(false) ? "installed, stopped" : "not detected"));
  row(llm.at("llamaCpp").at("up").as_bool(false) ? "PASS" : "INFO", "llama.cpp server",
      llm.at("llamaCpp").at("up").as_bool(false) ? "running" : (llm.at("llamaCpp").at("binary").as_bool(false) ? "installed, stopped" : "not detected"));
  row(llm.at("openWebUi").at("up").as_bool(false) ? "PASS" : "INFO", "open-webui",
      llm.at("openWebUi").at("up").as_bool(false) ? ("running at " + cfg.open_webui_url) : "not detected");
  row(llm.at("llmsDirExists").as_bool(false) ? "PASS" : "WARN", "llms/ folder", cfg.llms_dir.string());
  row(env_secure ? "PASS" : "FAIL", ".env permissions",
      plat::file_exists(cfg.env_file) ? (env_secure ? "secure (0600)" : "too permissive (run chmod 600)") : "will generate on first start");
  std::cout << "\n";
  return env_secure ? 0 : 1;
}

int cmd_tools(const std::vector<std::string>& args) {
  Config cfg = Config::load();
  docker::Client docker(cfg);
  ToolCatalog catalog(cfg, docker);
  std::string sub = args.empty() ? "status" : args[0];

  if (sub == "status") {
    auto map = catalog.probe_status(true);
    std::printf("%-30s %9s %6s\n", "category", "installed", "total");
    std::cout << std::string(48, '-') << "\n";
    int all_i = 0, all_t = 0;
    for (const auto& c : catalog.categories()) {
      int ci = 0, ct = 0;
      for (const auto& t : catalog.tools()) {
        if (t.cat != c.id) continue;
        ++ct;
        if (map[t.id]) ++ci;
      }
      all_i += ci;
      all_t += ct;
      std::printf("%-30s %9d %6d\n", c.name.c_str(), ci, ct);
    }
    std::cout << std::string(48, '-') << "\n";
    std::printf("%-30s %9d %6d\n", "TOTAL", all_i, all_t);
    return 0;
  }
  if (sub == "list" || sub == "search") {
    std::string needle = (sub == "search" && args.size() > 1) ? plat::to_lower(args[1]) : "";
    auto map = catalog.probe_status(false);
    int shown = 0;
    for (const auto& t : catalog.tools()) {
      if (!needle.empty()) {
        std::string hay = plat::to_lower(t.id + " " + t.name + " " + t.desc + " " + t.cat);
        if (hay.find(needle) == std::string::npos) continue;
      }
      std::printf("  [%s] %-22s %-10s %s\n",
                  map[t.id] ? "OK " : "   ", t.id.c_str(), t.kind.c_str(), t.desc.c_str());
      ++shown;
    }
    std::cout << "\n" << shown << " tool(s)\n";
    return 0;
  }
  if (sub == "verify") {
    bool run_smoke = false;
    for (std::size_t i = 1; i < args.size(); ++i) {
      if (args[i] == "--run" || args[i] == "--smoke") run_smoke = true;
    }
    if (run_smoke) {
      std::cout << "Running live smoke-tests on installed tools...\n";
      Json sm = catalog.smoke_test(true);
      for (const auto& r : sm.at("results").as_array()) {
        std::printf("  [%-6s] %-22s %4lldms  %s\n",
                    r.at("ok").as_bool(false) ? "OK" : "BROKEN",
                    r.at("id").as_string().c_str(),
                    static_cast<long long>(r.at("ms").as_int(0)),
                    r.at("version").as_string().c_str());
      }
      std::cout << "\n" << sm.at("ok").as_int(0) << " ok, "
                << sm.at("broken").as_int(0) << " broken (of "
                << sm.at("installed").as_int(0) << " installed)\n";
      return sm.at("broken").as_int(0) == 0 ? 0 : 1;
    }
    auto map = catalog.probe_status(true);
    int miss = 0;
    for (const auto& t : catalog.tools()) {
      if (!map[t.id]) {
        ++miss;
        std::printf("  missing: %-22s (%s)\n", t.id.c_str(), t.cat.c_str());
      }
    }
    if (miss == 0) {
      std::cout << "all " << catalog.tools().size() << " tools installed\n";
      return 0;
    }
    std::cout << "\n" << miss << "/" << catalog.tools().size() << " missing\n";
    return 1;
  }
  if (sub == "install") {
    std::vector<std::string> ids(args.begin() + 1, args.end());
    if (ids.empty()) {
      std::cerr << "usage: kalideck tools install <id...>\n";
      return 2;
    }
    return catalog.install_tools(ids, [](const std::string& c) { std::cout << c << std::flush; }, nullptr);
  }
  std::cerr << "unknown tools subcommand: " << sub << "\n";
  return 2;
}

int cmd_privacy(const std::vector<std::string>& args) {
  Config cfg = Config::load();
  docker::Client docker(cfg);
  ToolCatalog catalog(cfg, docker);
  PrivacyManager pm(cfg, docker, catalog);
  std::string sub = args.empty() ? "status" : args[0];

  if (sub == "tor-start") {
    std::cout << pm.action("tor_start", Json::object()).dump(2) << "\n";
    return 0;
  }
  if (sub == "tor-stop") {
    std::cout << pm.action("tor_stop", Json::object()).dump(2) << "\n";
    return 0;
  }
  if (sub == "ip") {
    std::cout << pm.action("ip_check", Json::object()).dump(2) << "\n";
    return 0;
  }
  std::cout << pm.state(false, false).dump(2) << "\n";
  return 0;
}

int cmd_password(const std::vector<std::string>& args) {
  Config cfg = Config::load();
  std::string sub = args.empty() ? "show" : args[0];
  if (sub == "show") {
    if (!cfg.password_hash.empty()) {
      std::cout << "password is stored hashed (PBKDF2-HMAC-SHA256) in " << cfg.env_file.string() << "\n";
      return 0;
    }
    cfg.ensure_password();
    std::cout << cfg.password << "\n";
    return 0;
  }
  if (sub == "reset") {
    std::string pw = args.size() > 1 ? args[1] : crypto::random_base64url(18);
    if (!cfg.reset_password(pw, false)) {
      std::cerr << "error: password must be at least 8 characters\n";
      return 1;
    }
    std::cout << "updated " << cfg.env_file.string() << " (mode 0600)\n";
    if (args.size() <= 1) std::cout << "new password: " << pw << "\n";
    return 0;
  }
  if (sub == "hash") {
    std::string pw = args.size() > 1 ? args[1] : cfg.password;
    if (pw.size() < 8) {
      std::cerr << "error: pass a password >= 8 chars (or have DECK_PASSWORD set)\n";
      return 1;
    }
    if (!cfg.reset_password(pw, true)) {
      std::cerr << "error: failed to hash/write password\n";
      return 1;
    }
    std::cout << "migrated DECK_PASSWORD to PBKDF2-HMAC-SHA256 DECK_PASSWORD_HASH in "
              << cfg.env_file.string() << " (mode 0600)\n";
    return 0;
  }
  std::cerr << "usage: kalideck password [show|reset [pw]|hash [pw]]\n";
  return 2;
}

int cmd_setup(const std::vector<std::string>& args) {
  // Intelligent self-installer: delegates to setup.sh if repo root has it,
  // passing through flags; otherwise checks & installs essential runtime config.
  Config cfg = Config::load();
  fs::path script = cfg.repo_root / "setup.sh";
  if (plat::file_exists(script) && plat::os_name() != "windows") {
    std::vector<std::string> argv = {"bash", script.string()};
    for (const auto& a : args) argv.push_back(a);
    auto r = plat::run_process(argv, 30 * 60 * 1000, cfg.repo_root, {},
                               [](const std::string& c) { std::cout << c << std::flush; });
    return r.exit_code;
  }
  cfg.ensure_password();
  std::cout << "kalideck native setup complete.\n"
            << "  env: " << cfg.env_file.string() << "\n"
            << "  run: kalideck serve\n";
  return 0;
}

int cmd_self_test() {
  int pass = 0, fail = 0;
  auto check = [&](const std::string& name, bool cond) {
    if (cond) {
      ++pass;
      std::printf("  [PASS] %s\n", name.c_str());
    } else {
      ++fail;
      std::printf("  [FAIL] %s\n", name.c_str());
    }
  };

  std::cout << "\nkalideck self-test\n" << std::string(52, '-') << "\n";

  // 1. NIST FIPS 180-4 SHA-256 test vector ("abc")
  auto d_abc = crypto::sha256("abc");
  check("sha256('abc') NIST vector",
        crypto::hex_encode(d_abc.data(), d_abc.size()) ==
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

  // 2. RFC 6455 WebSocket SHA-1 vector
  auto d_ws = crypto::sha1_ws_only("dGhlIHNhbXBsZSBub25jZQ==258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
  check("RFC 6455 Sec-WebSocket-Accept",
        crypto::base64_encode(d_ws.data(), d_ws.size()) == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");

  // 3. PBKDF2-HMAC-SHA256 roundtrip & reject wrong password
  std::string ph = crypto::make_password_hash("StrongTestPass!2026", 5000);
  check("PBKDF2 password hash verify ok", crypto::verify_password_hash("StrongTestPass!2026", ph));
  check("PBKDF2 password hash reject bad", !crypto::verify_password_hash("wrong", ph));

  // 4. Constant-time compare
  check("constant_time_eq match", crypto::constant_time_eq("secret-token", "secret-token"));
  check("constant_time_eq mismatch", !crypto::constant_time_eq("secret-token", "secret-tokeN"));

  // 5. Strict JSON parser + depth limit DoS guard
  Json parsed;
  check("JSON parse valid object", Json::parse(R"({"a":1,"b":[true,null,"hi\n"]})", parsed) &&
                                       parsed.at("a").as_int() == 1 &&
                                       parsed.at("b").as_array().size() == 3);
  std::string deep(100, '[');
  deep.append(100, ']');
  check("JSON depth limit blocks nesting DoS", !Json::parse(deep, parsed));

  // 6. Path traversal rejection
  check("path safe /index.html", http::Server::is_safe_path("/index.html"));
  check("path rejects /../etc/passwd", !http::Server::is_safe_path("/../etc/passwd"));
  check("path rejects /%2e%2e/secret", !http::Server::is_safe_path("/%2e%2e/secret"));
  check("path rejects backslash", !http::Server::is_safe_path("/foo\\bar"));
  check("path rejects null byte", !http::Server::is_safe_path("/foo%00bar"));

  // 7. Docker ID / Compose project / WG interface / tool ID / package spec validators
  check("container id valid", Config::is_valid_container_id("kali-lab"));
  check("container id rejects traversal", !Config::is_valid_container_id("foo/../bar"));
  check("container id rejects slash", !Config::is_valid_container_id("a/b"));
  check("wg name valid", Config::is_valid_wg_name("wg-US-FREE-1"));
  check("wg name rejects injection", !Config::is_valid_wg_name("wg-a;id"));
  check("wg name rejects non-wg", !Config::is_valid_wg_name("eth0"));
  check("tool id valid", ToolCatalog::is_valid_tool_id("bloodhound.py"));
  check("tool id rejects injection", !ToolCatalog::is_valid_tool_id("nmap;rm -rf /"));
  check("pkg spec safe", ToolCatalog::is_safe_pkg_spec("github.com/projectdiscovery/nuclei/v3@latest"));
  check("pkg spec rejects shell metachars", !ToolCatalog::is_safe_pkg_spec("nmap && id"));

  // 8. Auth: cookie parse, same-origin, CSRF, lockout
  check("cookie extract", AuthManager::extract_cookie("a=1; dk=deadbeef; b=2", "dk") == "deadbeef");
  check("same_origin match", AuthManager::same_origin("http://127.0.0.1:8080", "127.0.0.1:8080", false));
  check("same_origin blocks evil", !AuthManager::same_origin("https://evil.example", "127.0.0.1:8080", false));
  check("same_origin blocks null", !AuthManager::same_origin("null", "127.0.0.1:8080", false));

  Config cfg = Config::load();
  AuthManager am(cfg);
  for (int i = 0; i < 5; ++i) am.register_attempt("192.0.2.1", false);
  check("auth lockout after 5 fails", am.locked_out("192.0.2.1"));
  auto cr = am.create_session("127.0.0.1");
  auto s = am.get_session(cr.raw_token);
  check("session lookup & CSRF ok", s.has_value() && am.check_csrf(*s, cr.csrf_token));
  check("CSRF rejects wrong token", s.has_value() && !am.check_csrf(*s, "bad"));

  // 9. Docker stream demuxer
  std::string frame;
  frame.push_back(1); frame.push_back(0); frame.push_back(0); frame.push_back(0);
  frame.push_back(0); frame.push_back(0); frame.push_back(0); frame.push_back(5);
  frame += "hello";
  std::string payload;
  check("docker demux pulls exact payload", docker::demux_pull(frame, payload) && payload == "hello" && frame.empty());

  // 10. IPv4 validator
  check("ipv4 valid", PrivacyManager::is_ipv4("127.0.0.1"));
  check("ipv4 rejects invalid", !PrivacyManager::is_ipv4("999.1.1.1") && !PrivacyManager::is_ipv4("1.2.3"));

  // 11. Tool catalog integrity (all 180 tools)
  docker::Client dc(cfg);
  ToolCatalog cat(cfg, dc);
  std::string cerr;
  bool loaded = cat.load(&cerr);
  check("catalog loads (180 tools)", loaded && cat.tools().size() >= 180);
  bool all_ids_safe = true;
  bool all_specs_safe = true;
  for (const auto& t : cat.tools()) {
    if (!ToolCatalog::is_valid_tool_id(t.id)) all_ids_safe = false;
    if ((t.kind == "apt" || t.kind == "go" || t.kind == "pipx" || t.kind == "pip" || t.kind == "cargo" || t.kind == "gem") &&
        !ToolCatalog::is_safe_pkg_spec(t.spec)) {
      all_specs_safe = false;
    }
    if (t.kind == "git" && !ToolCatalog::is_safe_git_url(t.spec)) all_specs_safe = false;
  }
  check("catalog all tool IDs pass allowlist", all_ids_safe);
  check("catalog all specs/URLs pass safety checks", all_specs_safe);
  check("loot filename blocks traversal",
        ToolCatalog::is_safe_loot_name("nmap-scan_1.txt") &&
            !ToolCatalog::is_safe_loot_name("../evil.txt") &&
            !ToolCatalog::is_safe_loot_name(".hidden"));

  // 12. Shell quote safety
  check("shell_quote escapes single quotes", plat::shell_quote("a'b;id") == "'a'\\''b;id'");

  std::cout << std::string(52, '-') << "\n"
            << "Passed: " << pass << "  Failed: " << fail << "\n\n";
  return fail == 0 ? 0 : 1;
}

}  // namespace

int run(int argc, char** argv) {
  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
  if (args.empty()) return cmd_serve({});

  std::string cmd = args[0];
  std::vector<std::string> rest(args.begin() + 1, args.end());

  if (cmd == "serve" || cmd == "start" || cmd == "run") return cmd_serve(rest);
  if (cmd == "--host" || cmd == "--port" || cmd == "--mode" || cmd == "--env") return cmd_serve(args);
  if (cmd == "setup" || cmd == "install") return cmd_setup(rest);
  if (cmd == "doctor" || cmd == "check") return cmd_doctor(rest);
  if (cmd == "tools" || cmd == "tool") return cmd_tools(rest);
  if (cmd == "privacy" || cmd == "tor" || cmd == "vpn") return cmd_privacy(rest);
  if (cmd == "password" || cmd == "passwd") return cmd_password(rest);
  if (cmd == "self-test" || cmd == "test") return cmd_self_test();
  if (cmd == "version" || cmd == "-v" || cmd == "--version") return cmd_version();
  if (cmd == "help" || cmd == "-h" || cmd == "--help") {
    print_help();
    return 0;
  }
  std::cerr << "unknown command: " << cmd << " (try: kalideck help)\n";
  return 2;
}

}  // namespace kalideck::cli
