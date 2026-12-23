#include "docker.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <sstream>
#include <thread>

#ifdef _WIN32
  #include <windows.h>
#else
  #include <arpa/inet.h>
  #include <errno.h>
  #include <poll.h>
  #include <sys/socket.h>
  #include <sys/un.h>
  #include <unistd.h>
#endif

namespace kalideck::docker {

namespace {

bool send_all(plat::socket_t fd, const char* data, std::size_t len) {
#ifdef _WIN32
  (void)fd; (void)data; (void)len;
  return false;
#else
  std::size_t off = 0;
  while (off < len) {
    ssize_t w = ::send(fd, data + off, len - off, MSG_NOSIGNAL);
    if (w <= 0) {
      if (w < 0 && errno == EINTR) continue;
      return false;
    }
    off += static_cast<std::size_t>(w);
  }
  return true;
#endif
}

std::string decode_chunked(const std::string& payload) {
  std::string out;
  std::size_t pos = 0;
  while (pos < payload.size()) {
    auto crlf = payload.find("\r\n", pos);
    if (crlf == std::string::npos) break;
    std::string sz_line = payload.substr(pos, crlf - pos);
    auto semi = sz_line.find(';');
    if (semi != std::string::npos) sz_line = sz_line.substr(0, semi);
    std::size_t sz = 0;
    try {
      sz = static_cast<std::size_t>(std::stoull(plat::trim(sz_line), nullptr, 16));
    } catch (...) {
      break;
    }
    if (sz == 0) break;
    pos = crlf + 2;
    if (pos + sz > payload.size()) {
      out.append(payload.data() + pos, payload.size() - pos);
      break;
    }
    out.append(payload.data() + pos, sz);
    pos += sz + 2;
  }
  return out;
}

std::string parse_docker_error(const std::string& body, int status) {
  Json j;
  if (Json::parse(body, j) && j.is_object() && j.contains("message")) {
    return j.at("message").as_string();
  }
  std::string msg = plat::trim(body.substr(0, 400));
  if (!msg.empty()) return msg;
  return "docker HTTP " + std::to_string(status);
}

std::vector<std::string> split_compose_files(const std::string& raw, const std::string& wd) {
  std::vector<std::string> out;
  // Docker Compose v2 emits comma-separated config_files; older versions used ':'.
  char sep = (raw.find(',') != std::string::npos) ? ',' : ':';
  for (const auto& entry : plat::split(raw, sep)) {
    std::string f = plat::trim(entry);
    if (f.empty()) continue;
    fs::path p(f);
    if (!p.is_absolute() && !wd.empty()) p = fs::path(wd) / p;
    if (plat::file_exists(p)) out.push_back(p.string());
  }
  return out;
}

}  // namespace

bool demux_pull(std::string& buf, std::string& out_payload) {
  if (buf.size() < 8) return false;
  const auto* u = reinterpret_cast<const unsigned char*>(buf.data());
  std::uint32_t len = (static_cast<std::uint32_t>(u[4]) << 24) |
                      (static_cast<std::uint32_t>(u[5]) << 16) |
                      (static_cast<std::uint32_t>(u[6]) << 8) |
                      static_cast<std::uint32_t>(u[7]);
  if (len > 16 * 1024 * 1024) {
    // Corrupt stream guard: drop buffer rather than allocating unboundedly.
    buf.clear();
    return false;
  }
  if (buf.size() < 8 + static_cast<std::size_t>(len)) return false;
  out_payload = buf.substr(8, len);
  buf.erase(0, 8 + static_cast<std::size_t>(len));
  return true;
}

Client::Client(const Config& cfg) : cfg_(cfg) {
  std::string dh = plat::get_env_or("DOCKER_HOST", "");
  if (plat::starts_with(dh, "unix://")) {
    sock_path_ = dh.substr(7);
  } else {
    sock_path_ = "/var/run/docker.sock";
  }
}

plat::socket_t Client::connect_socket() const {
#ifdef _WIN32
  return plat::kInvalidSocket;
#else
  if (sock_path_.size() >= sizeof(sockaddr_un::sun_path)) return plat::kInvalidSocket;
  int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) return plat::kInvalidSocket;
  struct sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  std::memcpy(addr.sun_path, sock_path_.c_str(), sock_path_.size() + 1);
  if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
    ::close(fd);
    return plat::kInvalidSocket;
  }
  return fd;
#endif
}

bool Client::socket_available() const {
#ifdef _WIN32
  return false;
#else
  if (!plat::file_exists(sock_path_)) return false;
  auto fd = connect_socket();
  if (fd == plat::kInvalidSocket) return false;
  plat::close_socket(fd);
  return true;
#endif
}

bool Client::container_running(const std::string& name_or_id) const {
  std::string target = name_or_id.empty() ? cfg_.container : name_or_id;
  if (!Config::is_valid_container_id(target)) return false;
  auto r = api("GET", "/containers/" + target + "/json", "", 4000);
  if (!r.ok) return false;
  Json j;
  if (!Json::parse(r.body, j)) return false;
  return j.at("State").at("Running").as_bool(false);
}

ApiResponse Client::api(const std::string& method, const std::string& path,
                        const std::string& json_body, int timeout_ms) const {
  ApiResponse out;
#ifdef _WIN32
  (void)method; (void)path; (void)json_body; (void)timeout_ms;
  out.error = "docker unix socket unavailable on Windows (use native/WSL mode)";
  return out;
#else
  auto fd = connect_socket();
  if (fd == plat::kInvalidSocket) {
    out.error = "cannot connect to " + sock_path_;
    return out;
  }
  plat::set_socket_timeouts(fd, timeout_ms, timeout_ms);
  std::ostringstream req;
  req << method << " " << path << " HTTP/1.1\r\n"
      << "Host: docker\r\n"
      << "Connection: close\r\n";
  if (!json_body.empty()) {
    req << "Content-Type: application/json\r\n"
        << "Content-Length: " << json_body.size() << "\r\n";
  }
  req << "\r\n" << json_body;
  std::string raw = req.str();
  if (!send_all(fd, raw.data(), raw.size())) {
    plat::close_socket(fd);
    out.error = "docker write failed";
    return out;
  }

  std::string resp;
  char buf[8192];
  static constexpr std::size_t kMaxResp = 8 * 1024 * 1024;
  while (resp.size() < kMaxResp) {
    ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
    if (n <= 0) break;
    resp.append(buf, static_cast<std::size_t>(n));
  }
  plat::close_socket(fd);

  auto sep = resp.find("\r\n\r\n");
  if (sep == std::string::npos) {
    out.error = "invalid docker response";
    return out;
  }
  std::string head = resp.substr(0, sep);
  std::string payload = resp.substr(sep + 4);
  auto line1 = head.substr(0, head.find("\r\n"));
  auto sp = line1.find(' ');
  if (sp != std::string::npos) {
    try {
      out.status = std::stoi(line1.substr(sp + 1));
    } catch (...) {}
  }
  if (plat::to_lower(head).find("transfer-encoding: chunked") != std::string::npos) {
    out.body = decode_chunked(payload);
  } else {
    out.body = std::move(payload);
  }
  if (out.status >= 400 || out.status == 0) {
    out.ok = false;
    out.error = parse_docker_error(out.body, out.status);
  } else {
    out.ok = true;
  }
  return out;
#endif
}

Json Client::containers(bool all) const {
  auto r = api("GET", std::string("/containers/json?all=") + (all ? "1" : "0") + "&limit=300");
  if (!r.ok) return Json::array();
  Json j;
  if (!Json::parse(r.body, j) || !j.is_array()) return Json::array();
  return j;
}

Json Client::container_info(const std::string& id) const {
  if (!Config::is_valid_container_id(id)) return Json(nullptr);
  auto r = api("GET", "/containers/" + id + "/json");
  if (!r.ok) return Json(nullptr);
  Json j;
  if (!Json::parse(r.body, j)) return Json(nullptr);
  return j;
}

ApiResponse Client::container_action(const std::string& id, const std::string& action) const {
  ApiResponse bad;
  if (!Config::is_valid_container_id(id)) {
    bad.status = 400;
    bad.error = "invalid container id";
    return bad;
  }
  std::string q;
  if (action == "start" || action == "pause" || action == "unpause") q = "";
  else if (action == "stop" || action == "restart") q = "?t=8";
  else if (action == "kill") q = "?signal=SIGTERM";
  else {
    bad.status = 400;
    bad.error = "unsupported action";
    return bad;
  }
  return api("POST", "/containers/" + id + "/" + action + q);
}

ApiResponse Client::container_remove(const std::string& id) const {
  ApiResponse bad;
  if (!Config::is_valid_container_id(id)) {
    bad.status = 400;
    bad.error = "invalid container id";
    return bad;
  }
  return api("DELETE", "/containers/" + id + "?force=1&v=0");
}

Json Client::images() const {
  auto r = api("GET", "/images/json");
  if (!r.ok) return Json::array();
  Json j;
  if (!Json::parse(r.body, j) || !j.is_array()) return Json::array();
  return j;
}

Json Client::stacks() const {
  Json list = containers(true);
  std::map<std::string, Json> by_proj;
  for (const auto& c : list.as_array()) {
    const auto& labels = c.at("Labels");
    std::string proj = labels.at("com.docker.compose.project").as_string();
    if (proj.empty()) continue;
    auto& st = by_proj[proj];
    if (st.is_null()) {
      st = Json::object();
      st["name"] = proj;
      st["workingDir"] = labels.at("com.docker.compose.project.working_dir").as_string();
      st["files"] = labels.at("com.docker.compose.project.config_files").as_string();
      st["services"] = Json::array();
    }
    Json sv = Json::object();
    sv["id"] = c.at("Id").as_string();
    std::string sname = labels.at("com.docker.compose.service").as_string();
    if (sname.empty() && !c.at("Names").as_array().empty()) {
      sname = c.at("Names").as_array()[0].as_string();
      if (!sname.empty() && sname[0] == '/') sname.erase(0, 1);
    }
    sv["name"] = sname;
    sv["state"] = c.at("State").as_string();
    sv["status"] = c.at("Status").as_string();
    sv["image"] = c.at("Image").as_string();
    st["services"].push_back(std::move(sv));
  }
  Json out = Json::array();
  for (auto& [_, v] : by_proj) out.push_back(std::move(v));
  return out;
}

std::string Client::exec_create(const std::vector<std::string>& cmd,
                                const std::string& user,
                                const std::string& workdir,
                                const std::vector<std::string>& env,
                                bool tty,
                                bool stdin_open,
                                const std::string& container_override) const {
  std::string target = container_override.empty() ? cfg_.container : container_override;
  if (!Config::is_valid_container_id(target)) return {};
  Json body = Json::object();
  body["AttachStdin"] = (stdin_open || tty);
  body["AttachStdout"] = true;
  body["AttachStderr"] = true;
  body["Tty"] = tty;
  if (!user.empty()) body["User"] = user;
  if (!workdir.empty()) body["WorkingDir"] = workdir;
  if (!env.empty()) {
    Json ea = Json::array();
    for (const auto& e : env) ea.push_back(e);
    body["Env"] = std::move(ea);
  }
  Json ca = Json::array();
  for (const auto& c : cmd) ca.push_back(c);
  body["Cmd"] = std::move(ca);

  auto r = api("POST", "/containers/" + target + "/exec", body.dump());
  if (!r.ok) return {};
  Json j;
  if (!Json::parse(r.body, j)) return {};
  return j.at("Id").as_string();
}

std::unique_ptr<HijackConn> Client::exec_start_hijack(const std::string& exec_id, bool tty,
                                                      int timeout_ms) const {
#ifdef _WIN32
  (void)exec_id; (void)tty; (void)timeout_ms;
  return nullptr;
#else
  if (!Config::is_valid_container_id(exec_id)) return nullptr;
  auto fd = connect_socket();
  if (fd == plat::kInvalidSocket) return nullptr;
  plat::set_socket_timeouts(fd, timeout_ms, timeout_ms);

  Json body = Json::object();
  body["Detach"] = false;
  body["Tty"] = tty;
  std::string payload = body.dump();

  std::ostringstream req;
  req << "POST /exec/" << exec_id << "/start HTTP/1.1\r\n"
      << "Host: docker\r\n"
      << "Content-Type: application/json\r\n"
      << "Content-Length: " << payload.size() << "\r\n"
      << "Connection: upgrade\r\n"
      << "Upgrade: tcp\r\n\r\n"
      << payload;
  std::string raw = req.str();
  if (!send_all(fd, raw.data(), raw.size())) {
    plat::close_socket(fd);
    return nullptr;
  }

  std::string buf;
  char tmp[4096];
  std::size_t sep = std::string::npos;
  while ((sep = buf.find("\r\n\r\n")) == std::string::npos) {
    if (buf.size() > 16384) {
      plat::close_socket(fd);
      return nullptr;
    }
    ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
    if (n <= 0) {
      plat::close_socket(fd);
      return nullptr;
    }
    buf.append(tmp, static_cast<std::size_t>(n));
  }
  std::string line1 = buf.substr(0, buf.find("\r\n"));
  int code = 0;
  auto sp = line1.find(' ');
  if (sp != std::string::npos) {
    try {
      code = std::stoi(line1.substr(sp + 1));
    } catch (...) {}
  }
  if (code != 101 && code != 200) {
    plat::close_socket(fd);
    return nullptr;
  }

  // FIX: preserve any bytes received after \r\n\r\n so initial PTY prompts are never dropped.
  auto conn = std::make_unique<HijackConn>();
  conn->fd = fd;
  conn->initial_bytes = buf.substr(sep + 4);
  plat::set_socket_timeouts(fd, 0, 15000);
  return conn;
#endif
}

bool Client::exec_resize(const std::string& exec_id, int cols, int rows) const {
  if (!Config::is_valid_container_id(exec_id)) return false;
  cols = std::clamp(cols, 1, 500);
  rows = std::clamp(rows, 1, 250);
  auto r = api("POST", "/exec/" + exec_id + "/resize?h=" + std::to_string(rows) +
                           "&w=" + std::to_string(cols),
               "", 4000);
  return r.ok;
}

int Client::exec_exit_code(const std::string& exec_id, int tries) const {
  if (!Config::is_valid_container_id(exec_id)) return -1;
  for (int i = 0; i < tries; ++i) {
    auto r = api("GET", "/exec/" + exec_id + "/json", "", 4000);
    if (r.ok) {
      Json j;
      if (Json::parse(r.body, j) && !j.at("Running").as_bool(true)) {
        return static_cast<int>(j.at("ExitCode").as_int(0));
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  return -1;
}

void Client::exec_kill(const std::string& exec_id) const {
  if (!Config::is_valid_container_id(exec_id)) return;
  auto r = api("GET", "/exec/" + exec_id + "/json", "", 3000);
  if (!r.ok) return;
  Json j;
  if (!Json::parse(r.body, j)) return;
  std::int64_t pid = j.at("Pid").as_int(0);
  if (pid <= 1) return;
  // Send TERM to the exec process group inside the container.
  std::string killer = exec_create(
      {"sh", "-c", "kill -TERM -" + std::to_string(pid) + " " + std::to_string(pid) +
                   " 2>/dev/null || true; sleep 0.2; kill -KILL -" + std::to_string(pid) +
                   " " + std::to_string(pid) + " 2>/dev/null || true"},
      "root", "/", {}, false, false);
  if (!killer.empty()) {
    auto c = exec_start_hijack(killer, false, 4000);
    (void)c;
  }
}

ExecResult Client::exec_run(const std::vector<std::string>& cmd,
                            const std::string& user,
                            const std::string& workdir,
                            const std::vector<std::string>& env,
                            bool tty,
                            int cols,
                            int rows,
                            int timeout_ms,
                            std::function<void(const std::string&)> on_chunk,
                            std::function<bool()> is_aborted,
                            std::size_t max_output) const {
  ExecResult res;
#ifdef _WIN32
  (void)cmd; (void)user; (void)workdir; (void)env; (void)tty; (void)cols; (void)rows;
  (void)timeout_ms; (void)on_chunk; (void)is_aborted; (void)max_output;
  res.error = "docker exec unavailable on Windows";
  return res;
#else
  std::string exec_id = exec_create(cmd, user, workdir, env, tty, false);
  if (exec_id.empty()) {
    res.error = "failed to create docker exec in " + cfg_.container;
    return res;
  }
  auto conn = exec_start_hijack(exec_id, tty, 20000);
  if (!conn) {
    res.error = "failed to start docker exec";
    return res;
  }
  if (tty) exec_resize(exec_id, cols, rows);

  std::string pending;
  auto feed_bytes = [&](const std::string& raw) {
    if (tty) {
      res.output += raw;
      if (res.output.size() > max_output) res.output.erase(0, res.output.size() - max_output);
      if (on_chunk && !raw.empty()) on_chunk(raw);
      return;
    }
    pending += raw;
    std::string payload;
    while (demux_pull(pending, payload)) {
      res.output += payload;
      if (res.output.size() > max_output) res.output.erase(0, res.output.size() - max_output);
      if (on_chunk && !payload.empty()) on_chunk(payload);
    }
  };

  if (!conn->initial_bytes.empty()) feed_bytes(conn->initial_bytes);

  std::int64_t deadline = timeout_ms > 0 ? plat::steady_ms() + timeout_ms : 0;
  char buf[8192];
  for (;;) {
    if (is_aborted && is_aborted()) {
      res.killed = true;
      exec_kill(exec_id);
      break;
    }
    if (deadline > 0 && plat::steady_ms() >= deadline) {
      res.killed = true;
      exec_kill(exec_id);
      break;
    }
    struct pollfd pfd{conn->fd, POLLIN, 0};
    int pr = ::poll(&pfd, 1, 100);
    if (pr > 0) {
      ssize_t n = ::recv(conn->fd, buf, sizeof(buf), 0);
      if (n <= 0) break;
      feed_bytes(std::string(buf, static_cast<std::size_t>(n)));
    }
  }
  conn->close();
  int code = exec_exit_code(exec_id, 6);
  res.exit_code = res.killed ? (is_aborted && is_aborted() ? 130 : 124) : (code >= 0 ? code : 0);
  return res;
#endif
}

PtyHandle Client::pty_open(const std::vector<std::string>& cmd,
                           const std::string& user,
                           const std::string& workdir,
                           int cols,
                           int rows,
                           std::string* err) const {
  PtyHandle h;
  std::vector<std::string> env = {"TERM=xterm-256color", "COLORTERM=truecolor"};
  h.exec_id = exec_create(cmd, user, workdir, env, true, true);
  if (h.exec_id.empty()) {
    if (err) *err = "failed to create PTY exec in " + cfg_.container + " (is it running?)";
    return h;
  }
  h.conn = exec_start_hijack(h.exec_id, true, 20000);
  if (!h.conn) {
    if (err) *err = "failed to attach PTY stream in " + cfg_.container;
    h.exec_id.clear();
    return h;
  }
  exec_resize(h.exec_id, cols, rows);
  return h;
}

void Client::logs_follow(const std::string& id,
                         int tail,
                         bool tty,
                         bool follow,
                         std::atomic<bool>& stop_flag,
                         std::function<void(const std::string&)> on_chunk,
                         std::function<void(const std::string&)> on_end) const {
#ifdef _WIN32
  (void)id; (void)tail; (void)tty; (void)follow; (void)stop_flag; (void)on_chunk;
  if (on_end) on_end("docker logs unavailable on Windows");
  return;
#else
  if (!Config::is_valid_container_id(id)) {
    if (on_end) on_end("invalid container id");
    return;
  }
  tail = std::clamp(tail, 1, 5000);
  auto fd = connect_socket();
  if (fd == plat::kInvalidSocket) {
    if (on_end) on_end("cannot connect to docker socket");
    return;
  }
  std::ostringstream req;
  req << "GET /containers/" << id << "/logs?follow=" << (follow ? "1" : "0")
      << "&stdout=1&stderr=1&tail=" << tail << " HTTP/1.1\r\n"
      << "Host: docker\r\nConnection: close\r\n\r\n";
  std::string raw = req.str();
  if (!send_all(fd, raw.data(), raw.size())) {
    plat::close_socket(fd);
    if (on_end) on_end("write failed");
    return;
  }

  std::string buf;
  char tmp[8192];
  std::size_t sep = std::string::npos;
  while ((sep = buf.find("\r\n\r\n")) == std::string::npos) {
    if (stop_flag.load()) {
      plat::close_socket(fd);
      if (on_end) on_end("");
      return;
    }
    struct pollfd pfd{fd, POLLIN, 0};
    int pr = ::poll(&pfd, 1, 200);
    if (pr <= 0) continue;
    ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
    if (n <= 0) {
      plat::close_socket(fd);
      if (on_end) on_end("stream closed");
      return;
    }
    buf.append(tmp, static_cast<std::size_t>(n));
  }

  std::string head = buf.substr(0, sep);
  std::string rest = buf.substr(sep + 4);
  bool chunked = plat::to_lower(head).find("transfer-encoding: chunked") != std::string::npos;
  std::string line1 = head.substr(0, head.find("\r\n"));
  int code = 0;
  auto sp = line1.find(' ');
  if (sp != std::string::npos) {
    try {
      code = std::stoi(line1.substr(sp + 1));
    } catch (...) {}
  }
  if (code >= 400 || code == 0) {
    plat::close_socket(fd);
    if (on_end) on_end("log stream HTTP " + std::to_string(code));
    return;
  }

  std::string pending;
  std::string chunk_buf;
  std::size_t chunk_rem = 0;
  auto emit_raw = [&](const std::string& data) {
    if (tty) {
      if (on_chunk && !data.empty()) on_chunk(data);
      return;
    }
    pending += data;
    std::string payload;
    while (demux_pull(pending, payload)) {
      if (on_chunk && !payload.empty()) on_chunk(payload);
    }
  };
  auto feed_http = [&](const std::string& data) {
    if (!chunked) {
      emit_raw(data);
      return;
    }
    chunk_buf += data;
    for (;;) {
      if (chunk_rem == 0) {
        auto crlf = chunk_buf.find("\r\n");
        if (crlf == std::string::npos) break;
        std::string sz_s = chunk_buf.substr(0, crlf);
        chunk_buf.erase(0, crlf + 2);
        try {
          chunk_rem = static_cast<std::size_t>(std::stoull(plat::trim(sz_s), nullptr, 16));
        } catch (...) {
          chunk_buf.clear();
          break;
        }
        if (chunk_rem == 0) break;
      }
      std::size_t take = std::min(chunk_rem, chunk_buf.size());
      if (take == 0) break;
      emit_raw(chunk_buf.substr(0, take));
      chunk_buf.erase(0, take);
      chunk_rem -= take;
      if (chunk_rem == 0 && chunk_buf.size() >= 2 && chunk_buf[0] == '\r' && chunk_buf[1] == '\n') {
        chunk_buf.erase(0, 2);
      }
    }
  };

  if (!rest.empty()) feed_http(rest);
  while (!stop_flag.load()) {
    struct pollfd pfd{fd, POLLIN, 0};
    int pr = ::poll(&pfd, 1, 200);
    if (pr <= 0) continue;
    ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
    if (n <= 0) break;
    feed_http(std::string(tmp, static_cast<std::size_t>(n)));
  }
  plat::close_socket(fd);
  if (on_end) on_end("");
#endif
}

int Client::compose_run(const std::string& project,
                        const std::string& action,
                        const std::string& working_dir,
                        const std::string& config_files,
                        bool remove_volumes,
                        std::function<void(const std::string&)> on_chunk,
                        std::function<bool()> is_aborted) const {
  if (!Config::is_valid_project_name(project)) {
    if (on_chunk) on_chunk("[deck] invalid compose project name\n");
    return 2;
  }
  if (action != "up" && action != "down" && action != "pull" && action != "restart") {
    if (on_chunk) on_chunk("[deck] invalid compose action\n");
    return 2;
  }
  // FIX: properly invoke `docker compose` (original Node backend forgot 'compose'!).
  std::vector<std::string> argv = {"docker", "compose"};
  for (const auto& f : split_compose_files(config_files, working_dir)) {
    argv.push_back("-f");
    argv.push_back(f);
  }
  argv.push_back("-p");
  argv.push_back(project);
  if (action == "down") {
    argv.push_back("down");
    if (remove_volumes) argv.push_back("-v");  // never delete volumes by default
  } else if (action == "pull") {
    argv.push_back("pull");
  } else if (action == "restart") {
    argv.push_back("restart");
  } else {
    argv.push_back("up");
    argv.push_back("-d");
    argv.push_back("--remove-orphans");
  }
  std::optional<fs::path> cwd;
  if (!working_dir.empty() && plat::file_exists(working_dir)) cwd = fs::path(working_dir);
  auto r = plat::run_process(argv, 15 * 60 * 1000, cwd, {{"COMPOSE_ANSI", "never"}},
                             std::move(on_chunk), std::move(is_aborted));
  return r.exit_code;
}

}  // namespace kalideck::docker
