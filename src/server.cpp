#include "server.hpp"
#include "crypto.hpp"
#include "embedded_assets.hpp"
#include "platform.hpp"

#include <algorithm>
#include <filesystem>
#include <sstream>
#include <thread>

namespace kalideck {

namespace {

bool is_loopback_ip(const std::string& ip) {
  return ip == "127.0.0.1" || ip == "::1" || ip == "localhost";
}

std::string mime_for_ext(const std::string& ext_raw) {
  std::string ext = plat::to_lower(ext_raw);
  if (ext == ".html") return "text/html; charset=utf-8";
  if (ext == ".js" || ext == ".mjs") return "text/javascript; charset=utf-8";
  if (ext == ".css") return "text/css; charset=utf-8";
  if (ext == ".json") return "application/json; charset=utf-8";
  if (ext == ".svg") return "image/svg+xml";
  if (ext == ".png") return "image/png";
  if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
  if (ext == ".webp") return "image/webp";
  if (ext == ".ico") return "image/x-icon";
  if (ext == ".webmanifest") return "application/manifest+json; charset=utf-8";
  if (ext == ".woff2") return "font/woff2";
  if (ext == ".woff") return "font/woff";
  if (ext == ".otf") return "font/otf";
  if (ext == ".ttf") return "font/ttf";
  return "application/octet-stream";
}

std::string match_prefix_tail(const std::string& path, const std::string& prefix) {
  if (!plat::starts_with(path, prefix)) return "";
  return path.substr(prefix.size());
}

bool match_container_action(const std::string& path, std::string& id, std::string& action) {
  std::string tail = match_prefix_tail(path, "/api/docker/containers/");
  if (tail.empty()) return false;
  auto parts = plat::split(tail, '/');
  if (parts.size() != 2) return false;
  id = parts[0];
  action = parts[1];
  return true;
}

bool match_stack_action(const std::string& path, std::string& project, std::string& action) {
  std::string tail = match_prefix_tail(path, "/api/docker/stacks/");
  if (tail.empty()) return false;
  auto parts = plat::split(tail, '/');
  if (parts.size() != 2) return false;
  project = parts[0];
  action = parts[1];
  return true;
}

bool match_tool_info(const std::string& path, std::string& id) {
  std::string tail = match_prefix_tail(path, "/api/tools/");
  if (tail.empty()) return false;
  if (!plat::ends_with(tail, "/info")) return false;
  id = tail.substr(0, tail.size() - 5);
  return !id.empty() && id.find('/') == std::string::npos;
}

bool match_job_path(const std::string& path, std::string& id, bool& is_abort) {
  std::string tail = match_prefix_tail(path, "/api/jobs/");
  if (tail.empty()) return false;
  if (plat::ends_with(tail, "/abort")) {
    id = tail.substr(0, tail.size() - 6);
    is_abort = true;
    return !id.empty() && id.find('/') == std::string::npos;
  }
  if (tail.find('/') != std::string::npos) return false;
  id = tail;
  is_abort = false;
  return true;
}

http::Response err_json(int status, const std::string& msg) {
  Json j = Json::object();
  j["error"] = msg;
  return http::Response::json(status, j.dump());
}

}  // namespace

DeckApp::DeckApp(Config cfg)
    : cfg_(std::move(cfg)),
      auth_(cfg_),
      docker_(cfg_),
      terminals_(cfg_, docker_),
      system_(cfg_, docker_),
      tools_(cfg_, docker_),
      privacy_(cfg_, docker_, tools_),
      llms_(cfg_),
      server_(cfg_.host, cfg_.port) {
  server_.set_http_handler([this](const http::Request& r) { return handle_http(r); });
  server_.set_ws_handlers(
      [this](const http::Request& r, std::string& s, std::string& m) { return check_ws_auth(r, s, m); },
      [this](std::shared_ptr<http::WebSocket> ws, const http::Request& r) { handle_ws(std::move(ws), r); });
}

bool DeckApp::start() {
  if (!server_.start()) return false;
  // Warm caches asynchronously so first page load feels instant.
  std::thread([this]() {
    tools_.probe_status(true);
    system_.service_health(true);
  }).detach();
  return true;
}

void DeckApp::stop() {
  jobs_.abort_all();
  server_.stop();
}

std::string DeckApp::client_ip(const http::Request& req) const {
  if (cfg_.trust_proxy && is_loopback_ip(req.peer_ip)) {
    std::string xff = req.header("x-forwarded-for");
    if (!xff.empty()) {
      auto first = plat::trim(plat::split(xff, ',')[0]);
      if (!first.empty()) return first;
    }
  }
  return req.peer_ip;
}

bool DeckApp::is_https_req(const http::Request& req) const {
  if (cfg_.secure_cookie) return true;
  if (is_loopback_ip(req.peer_ip)) {
    return plat::to_lower(req.header("x-forwarded-proto")) == "https";
  }
  return false;
}

http::Response DeckApp::handle_http(const http::Request& req) {
  if (plat::starts_with(req.path, "/api/")) {
    auto resp = handle_api(req);
    resp.set_header("Cache-Control", "no-store");
    return resp;
  }
  if (req.method != "GET" && req.method != "HEAD") {
    return err_json(405, "method not allowed");
  }
  return serve_static(req);
}

http::Response DeckApp::handle_api(const http::Request& req) {
  const std::string& path = req.path;
  const std::string& method = req.method;

  if (path == "/api/health" && method == "GET") {
    Json j = Json::object();
    j["ok"] = true;
    j["ts"] = plat::unix_ms();
    j["mode"] = effective_mode();
    j["version"] = "1.0.0";
    return http::Response::json(200, j.dump());
  }

  if (path == "/api/login" && method == "POST") {
    std::string ip = client_ip(req);
    if (auth_.locked_out(ip)) {
      return err_json(429, "too many attempts - wait before retrying");
    }
    if (!AuthManager::same_origin(req.header("origin"), req.header("host"), true)) {
      return err_json(403, "bad origin");
    }
    Json body;
    if (!Json::parse(req.body, body) || !body.is_object()) {
      return err_json(400, "invalid json");
    }
    std::string pw = body.at("password").as_string();
    bool ok = auth_.verify_password(pw);
    auth_.register_attempt(ip, ok);
    if (!ok) return err_json(401, "wrong password");
    auto created = auth_.create_session(ip);
    Json j = Json::object();
    j["ok"] = true;
    j["csrf"] = created.csrf_token;
    j["mode"] = effective_mode();
    auto resp = http::Response::json(200, j.dump());
    resp.set_header("Set-Cookie", auth_.make_session_cookie(created.raw_token, is_https_req(req)));
    return resp;
  }

  if (path == "/api/logout" && method == "POST") {
    std::string raw = AuthManager::extract_cookie(req.header("cookie"), "dk");
    auth_.destroy_session(raw);
    Json j = Json::object();
    j["ok"] = true;
    auto resp = http::Response::json(200, j.dump());
    resp.set_header("Set-Cookie", auth_.make_clear_cookie(is_https_req(req)));
    return resp;
  }

  // Require valid session cookie for everything below.
  std::string raw_tk = AuthManager::extract_cookie(req.header("cookie"), "dk");
  auto sess = auth_.get_session(raw_tk);
  if (!sess) return err_json(401, "unauthorized");

  if (path == "/api/me" && method == "GET") {
    Json j = Json::object();
    j["ok"] = true;
    j["since"] = sess->created_ms;
    j["csrf"] = sess->csrf_token;
    j["mode"] = effective_mode();
    j["os"] = plat::os_name();
    j["termux"] = plat::is_termux();
    j["wsl"] = plat::is_wsl();
    j["dockerAvailable"] = docker_.socket_available();
    return http::Response::json(200, j.dump());
  }

  // CSRF + Origin check for all state-changing routes.
  if (method != "GET" && method != "HEAD") {
    if (!AuthManager::same_origin(req.header("origin"), req.header("host"), true)) {
      return err_json(403, "bad origin");
    }
    if (!auth_.check_csrf(*sess, req.header("x-csrf-token"))) {
      return err_json(403, "invalid csrf token");
    }
  }

  // ---------------------------------------------------------------- system ---
  if (path == "/api/system" && method == "GET") {
    return http::Response::json(200, system_.snapshot(false, effective_mode()).dump());
  }
  if (path == "/api/services" && method == "GET") {
    return http::Response::json(200, system_.service_health(true).dump());
  }

  // ----------------------------------------------------------------- tools ---
  if (path == "/api/tools" && method == "GET") {
    bool refresh = req.param("refresh") == "1";
    return http::Response::json(200, tools_.catalog_with_status(refresh).dump());
  }
  if (path == "/api/tools/status" && method == "GET") {
    bool refresh = req.param("refresh") == "1";
    auto map = tools_.probe_status(refresh);
    Json mj = Json::object();
    for (const auto& [k, v] : map) mj[k] = v;
    Json out = Json::object();
    out["map"] = std::move(mj);
    out["ts"] = plat::unix_ms();
    return http::Response::json(200, out.dump());
  }
  if (path == "/api/tools/smoke" && method == "GET") {
    return http::Response::json(200, tools_.cached_smoke().dump());
  }
  if (path == "/api/tools/smoke" && method == "POST") {
    return http::Response::json(200, tools_.smoke_test(true).dump());
  }
  // ------------------------------------------------------------- workspace ---
  if (path == "/api/workspace" && method == "GET") {
    Json st = cfg_.load_state();
    Json out = Json::object();
    out["targets"] = st.at("targets").is_array() ? st.at("targets") : Json::array();
    out["activeTargetId"] = st.at("activeTargetId").as_string();
    out["pins"] = st.at("pins").is_array() ? st.at("pins") : Json::array();
    out["history"] = st.at("history").is_array() ? st.at("history") : Json::array();
    return http::Response::json(200, out.dump());
  }
  if (path == "/api/workspace" && method == "POST") {
    Json body;
    if (!Json::parse(req.body, body) || !body.is_object()) return err_json(400, "invalid json");
    Json patch = Json::object();
    if (body.contains("targets") && body.at("targets").is_array()) {
      Json clean = Json::array();
      for (const auto& item : body.at("targets").as_array()) {
        if (clean.as_array().size() >= 30) break;
        if (!item.is_object()) continue;
        Json t = Json::object();
        t["id"] = item.at("id").as_string().substr(0, 40);
        t["label"] = item.at("label").as_string().substr(0, 64);
        t["target"] = item.at("target").as_string().substr(0, 128);
        t["domain"] = item.at("domain").as_string().substr(0, 128);
        t["url"] = item.at("url").as_string().substr(0, 256);
        t["cidr"] = item.at("cidr").as_string().substr(0, 64);
        clean.push_back(std::move(t));
      }
      patch["targets"] = std::move(clean);
    }
    if (body.contains("activeTargetId") && body.at("activeTargetId").is_string()) {
      patch["activeTargetId"] = body.at("activeTargetId").as_string().substr(0, 40);
    }
    if (body.contains("pins") && body.at("pins").is_array()) {
      Json clean = Json::array();
      for (const auto& item : body.at("pins").as_array()) {
        if (clean.as_array().size() >= 60) break;
        std::string id = item.as_string();
        if (ToolCatalog::is_valid_tool_id(id)) clean.push_back(id);
      }
      patch["pins"] = std::move(clean);
    }
    if (body.contains("history") && body.at("history").is_array()) {
      Json clean = Json::array();
      for (const auto& item : body.at("history").as_array()) {
        if (clean.as_array().size() >= 50) break;
        if (!item.is_object()) continue;
        Json h = Json::object();
        h["id"] = item.at("id").as_string().substr(0, 40);
        h["toolId"] = item.at("toolId").as_string().substr(0, 64);
        h["toolName"] = item.at("toolName").as_string().substr(0, 64);
        h["cmd"] = item.at("cmd").as_string().substr(0, 1000);
        h["ts"] = item.at("ts").as_int(plat::unix_ms());
        h["mode"] = item.at("mode").as_string().substr(0, 16);
        clean.push_back(std::move(h));
      }
      patch["history"] = std::move(clean);
    }
    Json st = cfg_.save_state(patch);
    Json out = Json::object();
    out["ok"] = true;
    out["targets"] = st.at("targets").is_array() ? st.at("targets") : Json::array();
    out["activeTargetId"] = st.at("activeTargetId").as_string();
    out["pins"] = st.at("pins").is_array() ? st.at("pins") : Json::array();
    out["history"] = st.at("history").is_array() ? st.at("history") : Json::array();
    return http::Response::json(200, out.dump());
  }
  // ------------------------------------------------------------------ loot ---
  if (path == "/api/loot" && method == "GET") {
    fs::path loot_dir = plat::home_dir() / "kalideck-loot";
    Json files = Json::array();
    std::error_code ec;
    if (fs::exists(loot_dir, ec) && fs::is_directory(loot_dir, ec)) {
      for (const auto& e : fs::directory_iterator(loot_dir, ec)) {
        if (!e.is_regular_file(ec)) continue;
        Json f = Json::object();
        f["name"] = e.path().filename().string();
        f["size"] = static_cast<std::int64_t>(e.file_size(ec));
        auto ftime = e.last_write_time(ec);
        (void)ftime;
        files.push_back(std::move(f));
      }
    }
    Json out = Json::object();
    out["dir"] = loot_dir.string();
    out["files"] = std::move(files);
    return http::Response::json(200, out.dump());
  }
  if (path == "/api/loot/save" && method == "POST") {
    Json body;
    if (!Json::parse(req.body, body) || !body.is_object()) return err_json(400, "invalid json");
    std::string name = plat::trim(body.at("name").as_string());
    if (!ToolCatalog::is_safe_loot_name(name)) {
      return err_json(400, "invalid filename (use letters, digits, ., _, -)");
    }
    std::string content = body.at("content").as_string();
    if (content.size() > 1024 * 1024) return err_json(413, "loot file exceeds 1 MiB limit");
    fs::path loot_dir = plat::home_dir() / "kalideck-loot";
    std::error_code ec;
    fs::create_directories(loot_dir, ec);
    fs::path target = loot_dir / name;
    if (!plat::write_secret_file(target, content)) {
      return err_json(500, "failed to write loot file");
    }
    Json out = Json::object();
    out["ok"] = true;
    out["path"] = target.string();
    out["size"] = static_cast<std::int64_t>(content.size());
    return http::Response::json(200, out.dump());
  }
  if (plat::starts_with(path, "/api/loot/") && method == "GET") {
    std::string name = http::Server::url_decode(path.substr(10));
    if (!ToolCatalog::is_safe_loot_name(name)) return err_json(400, "invalid filename");
    auto txt = plat::read_text_file(plat::home_dir() / "kalideck-loot" / name, 1024 * 1024);
    if (!txt) return err_json(404, "not found");
    Json out = Json::object();
    out["name"] = name;
    out["content"] = *txt;
    return http::Response::json(200, out.dump());
  }
  if (std::string tid; match_tool_info(path, tid) && method == "GET") {
    if (!ToolCatalog::is_valid_tool_id(tid)) return err_json(400, "invalid tool id");
    Json info = tools_.tool_info(tid, req.param("refresh") == "1");
    if (info.is_null()) return err_json(404, "unknown tool");
    return http::Response::json(200, info.dump());
  }
  if (path == "/api/tools/install" && method == "POST") {
    Json body;
    if (!Json::parse(req.body, body)) return err_json(400, "invalid json");
    std::vector<std::string> ids;
    for (const auto& item : body.at("ids").as_array()) {
      if (ids.size() >= 60) break;
      std::string id = item.as_string();
      if (ToolCatalog::is_valid_tool_id(id) && tools_.find(id)) ids.push_back(id);
    }
    if (ids.empty()) return err_json(400, "no valid tool ids");
    std::string title = "install " + std::to_string(ids.size()) + " tool" + (ids.size() > 1 ? "s" : "");
    auto job = jobs_.create("install", title, false, [this, ids](std::shared_ptr<Job> j) {
      return tools_.install_tools(
          ids,
          [j](const std::string& c) { j->emit(c); },
          [j]() { return j->aborted.load(); });
    });
    Json out = Json::object();
    out["jobId"] = job->id;
    return http::Response::json(200, out.dump());
  }

  // ------------------------------------------------------------- quick run ---
  if (path == "/api/run" && method == "POST") {
    Json body;
    if (!Json::parse(req.body, body)) return err_json(400, "invalid json");
    std::string cmd = plat::trim(body.at("cmd").as_string());
    if (cmd.empty()) return err_json(400, "empty command");
    if (cmd.size() > 8000) cmd.resize(8000);

    bool tor_route = cfg_.load_state().at("torRoute").as_bool(false);
    if (body.contains("tor") && body.at("tor").is_bool()) tor_route = body.at("tor").as_bool();
    if (tor_route && !plat::starts_with(cmd, "proxychains4") && !plat::starts_with(cmd, "proxychains")) {
      std::string low_cmd = plat::to_lower(cmd);
      // Block raw-socket / ICMP / UDP scans that silently bypass SOCKS5 and leak the real IP.
      auto has_flag = [](std::string_view s, std::string_view flag) {
        std::size_t pos = 0;
        while ((pos = s.find(flag, pos)) != std::string_view::npos) {
          std::size_t end = pos + flag.size();
          if (end == s.size() || s[end] == ' ' || s[end] == '\t') return true;
          pos = end;
        }
        return false;
      };
      bool raw_leak =
          (low_cmd.find("nmap") != std::string::npos &&
           (has_flag(low_cmd, " -ss") || has_flag(low_cmd, " -su") ||
            has_flag(cmd, " -O") || has_flag(low_cmd, " -sn") ||
            has_flag(low_cmd, " -sf") || has_flag(low_cmd, " -sx"))) ||
          plat::starts_with(low_cmd, "masscan") ||
          plat::starts_with(low_cmd, "ping ") ||
          plat::starts_with(low_cmd, "traceroute ") ||
          plat::starts_with(low_cmd, "hping3");
      if (raw_leak) {
        return err_json(400, "Tor SOCKS5 cannot carry raw/ICMP/UDP/SYN scans (would leak your real IP). Use TCP connect instead (e.g. nmap -sT -Pn).");
      }
      std::string pc = (effective_mode() == "docker" || plat::find_in_path("proxychains4"))
                           ? "proxychains4"
                           : (plat::find_in_path("proxychains") ? "proxychains" : "");
      if (pc.empty()) {
        return err_json(400, "Tor routing enabled, but proxychains4 is not installed on this host");
      }
      cmd = pc + " -q " + cmd;
    }

    int timeout_ms = static_cast<int>(std::clamp<std::int64_t>(
        body.at("timeoutMs").as_int(10 * 60 * 1000), 1000, 30 * 60 * 1000));
    std::string mode = effective_mode();
    auto job = jobs_.create("run", cmd.substr(0, 100), false, [this, cmd, timeout_ms, mode](std::shared_ptr<Job> j) {
      if (mode == "docker") {
        auto r = docker_.exec_run(
            {"bash", "-lc", cmd}, "hacker", "/work", {}, true, 160, 48, timeout_ms,
            [j](const std::string& c) {
              if (!j->aborted.load()) j->emit(c);
            },
            [j]() { return j->aborted.load(); });
        return r.exit_code;
      }
      std::string sh = plat::default_shell();
#ifdef _WIN32
      std::vector<std::string> argv = {sh, "-NoLogo", "-Command", cmd};
#else
      std::vector<std::string> argv = {sh, "-lc", cmd};
#endif
      auto r = plat::run_process(
          argv, timeout_ms, plat::home_dir(), {},
          [j](const std::string& c) {
            if (!j->aborted.load()) j->emit(c);
          },
          [j]() { return j->aborted.load(); });
      return r.exit_code;
    });
    Json out = Json::object();
    out["jobId"] = job->id;
    return http::Response::json(200, out.dump());
  }

  // ------------------------------------------------------------------ jobs ---
  {
    std::string jid;
    bool is_abort = false;
    if (match_job_path(path, jid, is_abort)) {
      auto job = jobs_.get(jid);
      if (!job) return err_json(404, "no such job");
      if (is_abort && method == "POST") {
        job->abort();
        return http::Response::json(200, R"({"ok":true})");
      }
      if (!is_abort && method == "GET") {
        return http::Response::json(200, job->to_json(true).dump());
      }
    }
  }

  // ------------------------------------------------------------- terminals ---
  if (path == "/api/terminals" && method == "GET") {
    Json out = Json::object();
    out["terminals"] = terminals_.list();
    out["mode"] = effective_mode();
    return http::Response::json(200, out.dump());
  }
  if (plat::starts_with(path, "/api/terminals/") && method == "DELETE") {
    std::string id = path.substr(15);
    if (!terminals_.kill(id)) return err_json(404, "no such terminal");
    return http::Response::json(200, R"({"ok":true})");
  }

  // ---------------------------------------------------------------- docker ---
  if (path == "/api/docker/containers" && method == "GET") {
    Json out = Json::object();
    out["available"] = docker_.socket_available();
    out["containers"] = docker_.containers(true);
    return http::Response::json(200, out.dump());
  }
  if (path == "/api/docker/images" && method == "GET") {
    Json out = Json::object();
    out["images"] = docker_.images();
    return http::Response::json(200, out.dump());
  }
  if (path == "/api/docker/stacks" && method == "GET") {
    Json out = Json::object();
    out["stacks"] = docker_.stacks();
    return http::Response::json(200, out.dump());
  }
  if (std::string cid, cact; match_container_action(path, cid, cact)) {
    if (!Config::is_valid_container_id(cid)) return err_json(400, "invalid container id");
    if (cact == "logs" && method == "GET") {
      Json info = docker_.container_info(cid);
      if (info.is_null()) return err_json(404, "container not found");
      std::string name = info.at("Name").as_string();
      if (!name.empty() && name[0] == '/') name.erase(0, 1);
      std::string real_id = info.at("Id").as_string();
      bool tty = info.at("Config").at("Tty").as_bool(false);
      int tail = 200;
      try {
        tail = std::clamp(std::stoi(req.param("tail", "200")), 1, 5000);
      } catch (...) {}
      bool follow = req.param("follow", "1") != "0";
      auto job = jobs_.create("logs", "logs: " + name, follow,
                              [this, real_id, tail, tty, follow](std::shared_ptr<Job> j) {
                                docker_.logs_follow(
                                    real_id, tail, tty, follow, j->aborted,
                                    [j](const std::string& c) {
                                      if (!j->aborted.load()) j->emit(c);
                                    },
                                    [j](const std::string& e) {
                                      if (!e.empty() && !j->aborted.load())
                                        j->emit("\n[deck] log stream: " + e + "\n");
                                    });
                                return 0;
                              });
      Json out = Json::object();
      out["jobId"] = job->id;
      return http::Response::json(200, out.dump());
    }
    if (method == "POST") {
      auto r = (cact == "remove") ? docker_.container_remove(cid) : docker_.container_action(cid, cact);
      if (!r.ok) return err_json(r.status >= 400 ? r.status : 500, r.error);
      return http::Response::json(200, R"({"ok":true})");
    }
  }
  if (std::string proj, sact; match_stack_action(path, proj, sact) && method == "POST") {
    if (!Config::is_valid_project_name(proj)) return err_json(400, "invalid project name");
    if (sact != "up" && sact != "down" && sact != "pull" && sact != "restart")
      return err_json(400, "invalid stack action");
    Json body;
    bool remove_volumes = false;
    if (!req.body.empty() && Json::parse(req.body, body)) {
      remove_volumes = body.at("removeVolumes").as_bool(false);
    }
    Json all = docker_.stacks();
    Json matched;
    for (const auto& s : all.as_array()) {
      if (s.at("name").as_string() == proj) {
        matched = s;
        break;
      }
    }
    if (matched.is_null()) return err_json(404, "unknown stack");
    std::string wd = matched.at("workingDir").as_string();
    std::string files = matched.at("files").as_string();
    auto job = jobs_.create("compose", "compose " + sact + ": " + proj, false,
                            [this, proj, sact, wd, files, remove_volumes](std::shared_ptr<Job> j) {
                              return docker_.compose_run(
                                  proj, sact, wd, files, remove_volumes,
                                  [j](const std::string& c) { j->emit(c); },
                                  [j]() { return j->aborted.load(); });
                            });
    Json out = Json::object();
    out["jobId"] = job->id;
    return http::Response::json(200, out.dump());
  }

  // --------------------------------------------------------------- privacy ---
  if (path == "/api/privacy" && method == "GET") {
    bool refresh = req.param("refresh") == "1";
    bool tor_refresh = refresh && req.param("tor") == "1";
    return http::Response::json(200, privacy_.state(refresh, tor_refresh).dump());
  }
  if (path == "/api/privacy/action" && method == "POST") {
    Json body;
    if (!Json::parse(req.body, body)) return err_json(400, "invalid json");
    std::string act = body.at("action").as_string();
    return http::Response::json(200, privacy_.action(act, body).dump());
  }

  // ------------------------------------------------------------------ llms ---
  if (path == "/api/llms" && method == "GET") {
    return http::Response::json(200, llms_.status().dump());
  }
  if (plat::starts_with(path, "/api/llms/doc/") && method == "GET") {
    std::string name = path.substr(14);
    Json doc = llms_.read_doc(name);
    if (doc.is_null()) return err_json(404, "document not found");
    return http::Response::json(200, doc.dump());
  }
  if (path == "/api/llms/chat" && method == "POST") {
    Json body;
    if (!Json::parse(req.body, body)) return err_json(400, "invalid json");
    Json r = llms_.chat(body.at("provider").string_or("ollama"),
                        body.at("model").as_string(),
                        body.at("prompt").as_string(),
                        body.at("system").as_string());
    return http::Response::json(r.at("ok").as_bool(false) ? 200 : 502, r.dump());
  }

  return err_json(404, "not found");
}

http::Response DeckApp::serve_static(const http::Request& req) {
  std::string req_path = http::Server::url_decode(req.path);
  bool accepts_gzip = plat::to_lower(req.header("accept-encoding")).find("gzip") != std::string::npos;

  // 1. Embedded compressed assets (zero disk dependency — single standalone binary!).
  if (assets::count > 0) {
    const assets::Asset* a = assets::find(req_path);
    if (!a && req_path.find('.') == std::string::npos) {
      a = assets::find("/index.html");
    }
    if (a) {
      std::string inm = req.header("if-none-match");
      if (!a->etag.empty() && inm == a->etag) {
        http::Response r;
        r.status = 304;
        r.content_type = std::string(a->mime);
        r.set_header("ETag", std::string(a->etag));
        return r;
      }
      if (!a->gzipped || accepts_gzip) {
        auto r = http::Response::binary(200, a->data, a->size, std::string(a->mime));
        if (a->gzipped) {
          r.set_header("Content-Encoding", "gzip");
          r.set_header("Vary", "Accept-Encoding");
        }
        r.set_header("ETag", std::string(a->etag));
        bool immutable = plat::starts_with(a->path, "/assets/") || plat::starts_with(a->path, "/fonts/");
        r.set_header("Cache-Control", immutable ? "public, max-age=31536000, immutable" : "no-cache");
        return r;
      }
    }
  }

  // 2. Safe disk fallback (for dev mode / non-embedded builds).
  std::error_code ec;
  fs::path base = fs::canonical(cfg_.static_dir, ec);
  if (!ec && fs::is_directory(base, ec)) {
    std::string rel = req_path;
    while (!rel.empty() && rel.front() == '/') rel.erase(0, 1);
    if (rel.empty()) rel = "index.html";
    fs::path candidate = fs::weakly_canonical(base / rel, ec);
    std::string base_str = base.string();
    if (!base_str.empty() && base_str.back() != fs::path::preferred_separator) {
      base_str.push_back(fs::path::preferred_separator);
    }
    // FIX: strict trailing-separator prefix check prevents sibling-directory traversal!
    bool inside = plat::starts_with(candidate.string(), base_str);
    if (inside && (!fs::is_regular_file(candidate, ec)) && req_path.find('.') == std::string::npos) {
      candidate = base / "index.html";
    }
    if (plat::starts_with(candidate.string(), base_str) && fs::is_regular_file(candidate, ec)) {
      if (auto bytes = plat::read_text_file(candidate, 16 * 1024 * 1024)) {
        auto r = http::Response::text(200, *bytes, mime_for_ext(candidate.extension().string()));
        bool immutable = plat::starts_with(req_path, "/assets/");
        r.set_header("Cache-Control", immutable ? "public, max-age=31536000, immutable" : "no-cache");
        return r;
      }
    }
  }

  return http::Response::text(
      503, "UI assets not embedded or built yet. Run: bash setup.sh\n");
}

bool DeckApp::check_ws_auth(const http::Request& req, std::string& rej_status, std::string& rej_msg) {
  // Security fix: authenticate WebSockets ONLY via HttpOnly cookie, never ?tk=.
  std::string raw_tk = AuthManager::extract_cookie(req.header("cookie"), "dk");
  if (!auth_.get_session(raw_tk)) {
    rej_status = "401 Unauthorized";
    rej_msg = "unauthorized";
    return false;
  }
  // Reject cross-site WebSocket hijacking (CSWSH).
  if (!AuthManager::same_origin(req.header("origin"), req.header("host"), false)) {
    rej_status = "403 Forbidden";
    rej_msg = "bad origin";
    return false;
  }
  if (req.path != "/ws/term" && req.path != "/ws/job") {
    rej_status = "404 Not Found";
    rej_msg = "not found";
    return false;
  }
  return true;
}

void DeckApp::handle_ws(std::shared_ptr<http::WebSocket> ws, const http::Request& req) {
  if (req.path == "/ws/job") {
    std::string jid = req.param("job");
    auto job = jobs_.get(jid);
    if (!job) {
      ws->send_text(R"({"t":"error","error":"no such job"})");
      ws->close(1008, "no such job");
      return;
    }
    jobs_.attach_ws(job, ws);
    return;
  }

  if (req.path == "/ws/term") {
    std::string existing = req.param("term");
    std::shared_ptr<TermSession> term;
    if (!existing.empty()) {
      term = terminals_.get(existing);
      if (!term || term->exited.load()) {
        ws->send_text(R"({"t":"exit","error":"session expired"})");
        ws->close(1000, "expired");
        return;
      }
    } else {
      std::string preset = req.param("preset", "shell");
      std::string cmd = req.param("cmd", "");
      int cols = 100, rows = 30;
      try {
        cols = std::stoi(req.param("cols", "100"));
        rows = std::stoi(req.param("rows", "30"));
      } catch (...) {}
      std::string err;
      term = terminals_.open(preset, cmd, cols, rows, &err);
      if (!term) {
        Json ej = Json::object();
        ej["t"] = "error";
        ej["error"] = err.empty() ? "failed to open terminal" : err;
        ws->send_text(ej.dump());
        ws->close(1011, "open failed");
        return;
      }
    }
    terminals_.attach_ws(term, ws);
  }
}

}  // namespace kalideck
