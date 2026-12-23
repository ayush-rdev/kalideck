#include "http.hpp"
#include "crypto.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <sstream>
#include <thread>

#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
#else
  #include <arpa/inet.h>
  #include <errno.h>
  #include <fcntl.h>
  #include <netdb.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <poll.h>
  #include <sys/socket.h>
  #include <sys/types.h>
  #include <unistd.h>
#endif

namespace kalideck::http {

namespace {

constexpr std::size_t kMaxHeaderBytes = 16 * 1024;
constexpr std::size_t kMaxHeaders = 64;
constexpr std::size_t kMaxBodyBytes = 256 * 1024;
constexpr std::size_t kMaxWsFrameBytes = 1024 * 1024;
constexpr int kMaxConcurrentConns = 256;

const char* reason_phrase(int code) {
  switch (code) {
    case 101: return "Switching Protocols";
    case 200: return "OK";
    case 204: return "No Content";
    case 304: return "Not Modified";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    case 429: return "Too Many Requests";
    case 500: return "Internal Server Error";
    case 502: return "Bad Gateway";
    case 503: return "Service Unavailable";
    default: return "OK";
  }
}

bool send_all(plat::socket_t fd, const char* data, std::size_t len) {
  std::size_t off = 0;
  while (off < len) {
#ifdef _WIN32
    int w = ::send(static_cast<SOCKET>(fd), data + off, static_cast<int>(len - off), 0);
#else
    ssize_t w = ::send(fd, data + off, len - off, MSG_NOSIGNAL);
#endif
    if (w <= 0) {
      if (w < 0) {
#ifndef _WIN32
        if (errno == EINTR) continue;
#endif
      }
      return false;
    }
    off += static_cast<std::size_t>(w);
  }
  return true;
}

std::string normalize_ip(const std::string& raw) {
  if (plat::starts_with(raw, "::ffff:")) return raw.substr(7);
  return raw;
}

bool is_loopback_host(std::string_view h) {
  std::string low = plat::to_lower(std::string(h));
  return low == "127.0.0.1" || low == "localhost" || low == "::1";
}

bool parse_url(const std::string& url, std::string& host, int& port, std::string& path) {
  if (!plat::starts_with(url, "http://")) return false;
  std::string rest = url.substr(7);
  std::string hostport;
  auto slash = rest.find('/');
  if (slash == std::string::npos) {
    hostport = rest;
    path = "/";
  } else {
    hostport = rest.substr(0, slash);
    path = rest.substr(slash);
  }
  if (hostport.empty()) return false;
  if (hostport.front() == '[') {
    auto rb = hostport.find(']');
    if (rb == std::string::npos) return false;
    host = hostport.substr(1, rb - 1);
    if (rb + 1 < hostport.size() && hostport[rb + 1] == ':') {
      port = std::stoi(hostport.substr(rb + 2));
    } else {
      port = 80;
    }
  } else {
    auto colon = hostport.rfind(':');
    if (colon != std::string::npos) {
      host = hostport.substr(0, colon);
      try {
        port = std::stoi(hostport.substr(colon + 1));
      } catch (...) {
        return false;
      }
    } else {
      host = hostport;
      port = 80;
    }
  }
  return port >= 1 && port <= 65535 && !host.empty();
}

}  // namespace

std::string Request::header(std::string_view key, const std::string& def) const {
  auto it = headers.find(plat::to_lower(std::string(key)));
  return it == headers.end() ? def : it->second;
}

std::string Request::param(const std::string& key, const std::string& def) const {
  auto it = query_params.find(key);
  return it == query_params.end() ? def : it->second;
}

Response Response::json(int code, const std::string& json_body) {
  Response r;
  r.status = code;
  r.content_type = "application/json; charset=utf-8";
  r.body = json_body;
  return r;
}

Response Response::text(int code, const std::string& body, const std::string& mime) {
  Response r;
  r.status = code;
  r.content_type = mime;
  r.body = body;
  return r;
}

Response Response::binary(int code, const unsigned char* data, std::size_t len,
                          const std::string& mime) {
  Response r;
  r.status = code;
  r.content_type = mime;
  r.body.assign(reinterpret_cast<const char*>(data), len);
  return r;
}

// --------------------------------------------------------------- WebSocket ---
WebSocket::WebSocket(plat::socket_t fd) : fd_(fd) {}

WebSocket::~WebSocket() {
  open_.store(false);
}

bool WebSocket::read_exact(unsigned char* dst, std::size_t len) {
  std::size_t off = 0;
  while (off < len) {
#ifdef _WIN32
    int n = ::recv(static_cast<SOCKET>(fd_), reinterpret_cast<char*>(dst + off),
                   static_cast<int>(len - off), 0);
#else
    ssize_t n = ::recv(fd_, dst + off, len - off, 0);
#endif
    if (n == 0) return false;
    if (n < 0) {
#ifndef _WIN32
      if (errno == EINTR) continue;
#endif
      return false;
    }
    off += static_cast<std::size_t>(n);
  }
  return true;
}

bool WebSocket::send_frame(unsigned char opcode, const unsigned char* data, std::size_t len) {
  if (!open_.load()) return false;
  std::lock_guard<std::mutex> lk(send_mu_);
  if (!open_.load()) return false;
  unsigned char hdr[10];
  std::size_t hlen = 0;
  hdr[hlen++] = static_cast<unsigned char>(0x80 | (opcode & 0x0f));
  if (len <= 125) {
    hdr[hlen++] = static_cast<unsigned char>(len);
  } else if (len <= 65535) {
    hdr[hlen++] = 126;
    hdr[hlen++] = static_cast<unsigned char>((len >> 8) & 0xff);
    hdr[hlen++] = static_cast<unsigned char>(len & 0xff);
  } else {
    hdr[hlen++] = 127;
    std::uint64_t l64 = static_cast<std::uint64_t>(len);
    for (int i = 7; i >= 0; --i) hdr[hlen++] = static_cast<unsigned char>((l64 >> (i * 8)) & 0xff);
  }
  if (!send_all(fd_, reinterpret_cast<const char*>(hdr), hlen)) {
    open_.store(false);
    return false;
  }
  if (len > 0 && !send_all(fd_, reinterpret_cast<const char*>(data), len)) {
    open_.store(false);
    return false;
  }
  return true;
}

bool WebSocket::send_text(std::string_view msg) {
  return send_frame(0x1, reinterpret_cast<const unsigned char*>(msg.data()), msg.size());
}

bool WebSocket::send_binary(const unsigned char* data, std::size_t len) {
  return send_frame(0x2, data, len);
}

bool WebSocket::send_binary(std::string_view data) {
  return send_binary(reinterpret_cast<const unsigned char*>(data.data()), data.size());
}

bool WebSocket::send_pong(std::string_view payload) {
  std::size_t len = std::min<std::size_t>(payload.size(), 125);
  return send_frame(0xA, reinterpret_cast<const unsigned char*>(payload.data()), len);
}

void WebSocket::close(std::uint16_t code, std::string_view reason) {
  bool expected = true;
  if (!open_.compare_exchange_strong(expected, false)) return;
  std::string payload;
  payload.push_back(static_cast<char>((code >> 8) & 0xff));
  payload.push_back(static_cast<char>(code & 0xff));
  payload.append(reason.substr(0, 120));
  std::lock_guard<std::mutex> lk(send_mu_);
  unsigned char hdr[2] = {0x88, static_cast<unsigned char>(payload.size())};
  send_all(fd_, reinterpret_cast<const char*>(hdr), 2);
  send_all(fd_, payload.data(), payload.size());
#ifdef _WIN32
  ::shutdown(static_cast<SOCKET>(fd_), SD_BOTH);
#else
  ::shutdown(fd_, SHUT_RDWR);
#endif
}

bool WebSocket::read_message(std::string& out_data, bool& out_binary) {
  out_data.clear();
  bool fragmented = false;
  unsigned char msg_opcode = 0;

  for (;;) {
    unsigned char h2[2]{};
    if (!read_exact(h2, 2)) {
      open_.store(false);
      return false;
    }
    bool fin = (h2[0] & 0x80) != 0;
    unsigned char rsv = h2[0] & 0x70;
    unsigned char opcode = h2[0] & 0x0f;
    bool masked = (h2[1] & 0x80) != 0;
    std::uint64_t plen = h2[1] & 0x7f;

    // RFC 6455: RSV must be 0, client-to-server frames MUST be masked.
    if (rsv != 0 || !masked) {
      close(1002, "protocol error");
      return false;
    }

    if (plen == 126) {
      unsigned char ext[2]{};
      if (!read_exact(ext, 2)) return false;
      plen = (static_cast<std::uint64_t>(ext[0]) << 8) | ext[1];
    } else if (plen == 127) {
      unsigned char ext[8]{};
      if (!read_exact(ext, 8)) return false;
      if (ext[0] & 0x80) {
        close(1002, "invalid length");
        return false;
      }
      plen = 0;
      for (int i = 0; i < 8; ++i) plen = (plen << 8) | ext[i];
    }

    if (plen > kMaxWsFrameBytes || out_data.size() + plen > kMaxWsFrameBytes) {
      close(1009, "frame too large");
      return false;
    }

    unsigned char mask[4]{};
    if (!read_exact(mask, 4)) return false;

    std::string payload(static_cast<std::size_t>(plen), '\0');
    if (plen > 0) {
      if (!read_exact(reinterpret_cast<unsigned char*>(payload.data()), static_cast<std::size_t>(plen)))
        return false;
      for (std::size_t i = 0; i < payload.size(); ++i) {
        payload[i] = static_cast<char>(static_cast<unsigned char>(payload[i]) ^ mask[i & 3]);
      }
    }

    if (opcode == 0x8) {  // Close
      close(1000, "");
      return false;
    }
    if (opcode == 0x9) {  // Ping
      send_pong(payload);
      continue;
    }
    if (opcode == 0xA) {  // Pong
      continue;
    }

    if (opcode == 0x0) {
      if (!fragmented) {
        close(1002, "unexpected continuation");
        return false;
      }
      out_data += payload;
    } else if (opcode == 0x1 || opcode == 0x2) {
      if (fragmented) {
        close(1002, "interleaved frame");
        return false;
      }
      msg_opcode = opcode;
      out_data = std::move(payload);
      fragmented = !fin;
    } else {
      close(1002, "unsupported opcode");
      return false;
    }

    if (fin) {
      out_binary = (msg_opcode == 0x2);
      return true;
    }
  }
}

// ------------------------------------------------------------------ Server ---
Server::Server(std::string host, int port) : host_(std::move(host)), port_(port) {}

Server::~Server() { stop(); }

std::string Server::url_decode(std::string_view s) {
  auto hex = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  std::string out;
  out.reserve(s.size());
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '+') {
      out.push_back(' ');
    } else if (s[i] == '%' && i + 2 < s.size()) {
      int hi = hex(s[i + 1]), lo = hex(s[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
        continue;
      }
      out.push_back(s[i]);
    } else {
      out.push_back(s[i]);
    }
  }
  return out;
}

bool Server::is_safe_path(std::string_view path) {
  if (path.empty() || path[0] != '/') return false;
  if (path.find('\0') != std::string_view::npos) return false;
  if (path.find('\\') != std::string_view::npos) return false;
  std::string decoded = url_decode(path);
  if (decoded.find('\0') != std::string::npos) return false;
  if (decoded.find('\\') != std::string::npos) return false;
  // Reject dot-dot segments anywhere
  for (const auto& seg : plat::split(decoded, '/')) {
    if (seg == "..") return false;
  }
  return true;
}

bool Server::start() {
  struct addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_PASSIVE;
  struct addrinfo* res = nullptr;
  std::string port_s = std::to_string(port_);
  const char* node = host_.empty() ? "127.0.0.1" : host_.c_str();
  if (::getaddrinfo(node, port_s.c_str(), &hints, &res) != 0) return false;

  plat::socket_t fd = plat::kInvalidSocket;
  for (auto* p = res; p != nullptr; p = p->ai_next) {
    fd = static_cast<plat::socket_t>(::socket(p->ai_family, p->ai_socktype, p->ai_protocol));
    if (fd == plat::kInvalidSocket) continue;
#ifndef _WIN32
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
    int yes = 1;
#ifdef _WIN32
    ::setsockopt(static_cast<SOCKET>(fd), SOL_SOCKET, SO_REUSEADDR,
                 reinterpret_cast<const char*>(&yes), sizeof(yes));
#else
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#endif
    if (::bind(fd, p->ai_addr, static_cast<socklen_t>(p->ai_addrlen)) == 0 &&
        ::listen(fd, 64) == 0) {
      break;
    }
    plat::close_socket(fd);
    fd = plat::kInvalidSocket;
  }
  ::freeaddrinfo(res);
  if (fd == plat::kInvalidSocket) return false;

  // Read actual bound port (useful when port == 0 in tests).
  struct sockaddr_storage ss{};
  socklen_t sslen = sizeof(ss);
  if (::getsockname(fd, reinterpret_cast<struct sockaddr*>(&ss), &sslen) == 0) {
    if (ss.ss_family == AF_INET) {
      port_ = ntohs(reinterpret_cast<struct sockaddr_in*>(&ss)->sin_port);
    } else if (ss.ss_family == AF_INET6) {
      port_ = ntohs(reinterpret_cast<struct sockaddr_in6*>(&ss)->sin6_port);
    }
  }

  listen_fd_ = fd;
  running_.store(true);
  accept_thread_ = std::thread(&Server::accept_loop, this);
  return true;
}

void Server::stop() {
  bool expected = true;
  if (!running_.compare_exchange_strong(expected, false)) return;
  if (listen_fd_ != plat::kInvalidSocket) {
#ifdef _WIN32
    ::shutdown(static_cast<SOCKET>(listen_fd_), SD_BOTH);
#else
    ::shutdown(listen_fd_, SHUT_RDWR);
#endif
    plat::close_socket(listen_fd_);
    listen_fd_ = plat::kInvalidSocket;
  }
  if (accept_thread_.joinable()) accept_thread_.join();
}

void Server::accept_loop() {
  while (running_.load()) {
    struct sockaddr_storage ss{};
    socklen_t sslen = sizeof(ss);
#ifdef _WIN32
    SOCKET cfd = ::accept(static_cast<SOCKET>(listen_fd_),
                          reinterpret_cast<struct sockaddr*>(&ss), &sslen);
    if (cfd == INVALID_SOCKET) {
      if (!running_.load()) break;
      continue;
    }
    plat::socket_t fd = static_cast<plat::socket_t>(cfd);
#else
    int cfd = ::accept(listen_fd_, reinterpret_cast<struct sockaddr*>(&ss), &sslen);
    if (cfd < 0) {
      if (!running_.load()) break;
      if (errno == EINTR) continue;
      continue;
    }
    ::fcntl(cfd, F_SETFD, FD_CLOEXEC);
    plat::socket_t fd = cfd;
#endif
    if (active_conns_.load() >= kMaxConcurrentConns) {
      Response r = Response::json(503, R"({"error":"server busy"})");
      write_http_response(fd, r, false, true);
      plat::close_socket(fd);
      continue;
    }
    char ipbuf[INET6_ADDRSTRLEN]{};
    if (ss.ss_family == AF_INET) {
      ::inet_ntop(AF_INET, &reinterpret_cast<struct sockaddr_in*>(&ss)->sin_addr, ipbuf, sizeof(ipbuf));
    } else if (ss.ss_family == AF_INET6) {
      ::inet_ntop(AF_INET6, &reinterpret_cast<struct sockaddr_in6*>(&ss)->sin6_addr, ipbuf, sizeof(ipbuf));
    }
    std::string peer_ip = normalize_ip(ipbuf);
    active_conns_.fetch_add(1);
    std::thread([this, fd, ip = std::move(peer_ip)]() {
      handle_client(fd, ip);
      plat::close_socket(fd);
      active_conns_.fetch_sub(1);
    }).detach();
  }
}

void Server::write_http_response(plat::socket_t fd, const Response& resp, bool head_only, bool close_conn) {
  std::ostringstream oss;
  oss << "HTTP/1.1 " << resp.status << " " << reason_phrase(resp.status) << "\r\n";
  oss << "Content-Type: " << resp.content_type << "\r\n";
  oss << "Content-Length: " << resp.body.size() << "\r\n";
  oss << "Connection: " << (close_conn ? "close" : "keep-alive") << "\r\n";
  if (!resp.skip_security_headers) {
    oss << "X-Content-Type-Options: nosniff\r\n";
    oss << "X-Frame-Options: DENY\r\n";
    oss << "Referrer-Policy: strict-origin-when-cross-origin\r\n";
    oss << "Permissions-Policy: camera=(), microphone=(), geolocation=()\r\n";
    oss << "Cross-Origin-Opener-Policy: same-origin\r\n";
    oss << "Cross-Origin-Resource-Policy: same-origin\r\n";
    oss << "Content-Security-Policy: default-src 'self'; script-src 'self'; "
           "style-src 'self' 'unsafe-inline'; img-src 'self' data:; font-src 'self' data:; "
           "connect-src 'self' ws: wss:; object-src 'none'; base-uri 'self'; frame-ancestors 'none'\r\n";
  }
  auto strip_crlf = [](const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (char c : in) {
      if (c != '\r' && c != '\n' && c != '\0') out.push_back(c);
    }
    return out;
  };
  for (const auto& [k, v] : resp.headers) {
    oss << strip_crlf(k) << ": " << strip_crlf(v) << "\r\n";
  }
  oss << "\r\n";
  std::string head = oss.str();
  send_all(fd, head.data(), head.size());
  if (!head_only && !resp.body.empty()) {
    send_all(fd, resp.body.data(), resp.body.size());
  }
}

void Server::handle_client(plat::socket_t fd, std::string peer_ip) {
  int yes = 1;
#ifdef _WIN32
  ::setsockopt(static_cast<SOCKET>(fd), IPPROTO_TCP, TCP_NODELAY,
               reinterpret_cast<const char*>(&yes), sizeof(yes));
#else
  ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
#endif
  plat::set_socket_timeouts(fd, 15000, 15000);

  std::string buf;
  buf.reserve(4096);
  char tmp[4096];

  for (int keepalive = 0; keepalive < 100 && running_.load(); ++keepalive) {
    std::size_t hdr_end = std::string::npos;
    while ((hdr_end = buf.find("\r\n\r\n")) == std::string::npos) {
      if (buf.size() > kMaxHeaderBytes) {
        write_http_response(fd, Response::json(413, R"({"error":"headers too large"})"), false, true);
        return;
      }
#ifdef _WIN32
      int n = ::recv(static_cast<SOCKET>(fd), tmp, sizeof(tmp), 0);
#else
      ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
#endif
      if (n <= 0) return;
      buf.append(tmp, static_cast<std::size_t>(n));
    }

    std::string header_block = buf.substr(0, hdr_end);
    buf.erase(0, hdr_end + 4);

    auto lines = plat::split(header_block, '\n');
    if (lines.empty()) return;
    std::string req_line = plat::trim(lines[0]);
    auto rl = plat::split(req_line, ' ');
    if (rl.size() < 3) {
      write_http_response(fd, Response::json(400, R"({"error":"bad request line"})"), false, true);
      return;
    }

    Request req;
    req.method = rl[0];
    req.raw_target = rl[1];
    req.peer_ip = peer_ip;
    if (req.method.empty() || req.raw_target.empty() || !plat::starts_with(rl[2], "HTTP/1.")) {
      write_http_response(fd, Response::json(400, R"({"error":"bad request"})"), false, true);
      return;
    }

    auto qpos = req.raw_target.find('?');
    if (qpos == std::string::npos) {
      req.path = req.raw_target;
    } else {
      req.path = req.raw_target.substr(0, qpos);
      req.query = req.raw_target.substr(qpos + 1);
      for (const auto& pair : plat::split(req.query, '&')) {
        if (pair.empty()) continue;
        auto eq = pair.find('=');
        if (eq == std::string::npos) {
          req.query_params[url_decode(pair)] = "";
        } else {
          req.query_params[url_decode(pair.substr(0, eq))] = url_decode(pair.substr(eq + 1));
        }
      }
    }

    if (!is_safe_path(req.path)) {
      write_http_response(fd, Response::json(400, R"({"error":"invalid path"})"), false, true);
      return;
    }

    if (lines.size() - 1 > kMaxHeaders) {
      write_http_response(fd, Response::json(400, R"({"error":"too many headers"})"), false, true);
      return;
    }

    for (std::size_t i = 1; i < lines.size(); ++i) {
      std::string line = lines[i];
      if (!line.empty() && line.back() == '\r') line.pop_back();
      auto colon = line.find(':');
      if (colon == std::string::npos) continue;
      std::string k = plat::to_lower(plat::trim(line.substr(0, colon)));
      std::string v = plat::trim(line.substr(colon + 1));
      req.headers[k] = v;
    }

    std::size_t content_len = 0;
    if (auto cl = req.header("content-length"); !cl.empty()) {
      try {
        content_len = static_cast<std::size_t>(std::stoull(cl));
      } catch (...) {
        write_http_response(fd, Response::json(400, R"({"error":"invalid content-length"})"), false, true);
        return;
      }
      if (content_len > kMaxBodyBytes) {
        write_http_response(fd, Response::json(413, R"({"error":"payload too large"})"), false, true);
        return;
      }
    }

    while (buf.size() < content_len) {
#ifdef _WIN32
      int n = ::recv(static_cast<SOCKET>(fd), tmp, sizeof(tmp), 0);
#else
      ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
#endif
      if (n <= 0) return;
      buf.append(tmp, static_cast<std::size_t>(n));
    }
    if (content_len > 0) {
      req.body = buf.substr(0, content_len);
      buf.erase(0, content_len);
    }

    // Check WebSocket upgrade
    std::string upgrade = plat::to_lower(req.header("upgrade"));
    std::string conn = plat::to_lower(req.header("connection"));
    if (upgrade == "websocket" && conn.find("upgrade") != std::string::npos && ws_handler_) {
      std::string ws_key = req.header("sec-websocket-key");
      std::string ws_ver = req.header("sec-websocket-version");
      if (ws_key.empty() || ws_ver != "13") {
        write_http_response(fd, Response::json(400, R"({"error":"invalid websocket upgrade"})"), false, true);
        return;
      }
      if (ws_auth_) {
        std::string rej_status = "401 Unauthorized";
        std::string rej_msg = "unauthorized";
        if (!ws_auth_(req, rej_status, rej_msg)) {
          std::string raw = "HTTP/1.1 " + rej_status + "\r\nContent-Type: text/plain\r\n"
                            "Content-Length: " + std::to_string(rej_msg.size()) +
                            "\r\nConnection: close\r\n\r\n" + rej_msg;
          send_all(fd, raw.data(), raw.size());
          return;
        }
      }
      std::string accept_src = ws_key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
      auto sha1 = crypto::sha1_ws_only(accept_src);
      std::string accept_val = crypto::base64_encode(sha1.data(), sha1.size());
      std::string handshake =
          "HTTP/1.1 101 Switching Protocols\r\n"
          "Upgrade: websocket\r\n"
          "Connection: Upgrade\r\n"
          "Sec-WebSocket-Accept: " + accept_val + "\r\n\r\n";
      if (!send_all(fd, handshake.data(), handshake.size())) return;

      // Clear short read timeout for long-lived WS sessions (keep write timeout reasonable)
      plat::set_socket_timeouts(fd, 0, 30000);
      auto ws = std::make_shared<WebSocket>(fd);
      ws_handler_(ws, req);
      return;
    }

    bool close_conn = (conn.find("close") != std::string::npos) || rl[2] == "HTTP/1.0";
    Response resp = http_handler_ ? http_handler_(req) : Response::json(404, R"({"error":"not found"})");
    write_http_response(fd, resp, req.method == "HEAD", close_conn);
    if (close_conn) return;
  }
}

// ------------------------------------------------------------------ Client ---
static plat::socket_t connect_tcp(const std::string& host, int port, int timeout_ms) {
  struct addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  struct addrinfo* res = nullptr;
  std::string port_s = std::to_string(port);
  if (::getaddrinfo(host.c_str(), port_s.c_str(), &hints, &res) != 0) return plat::kInvalidSocket;

  plat::socket_t fd = plat::kInvalidSocket;
  for (auto* p = res; p != nullptr; p = p->ai_next) {
    fd = static_cast<plat::socket_t>(::socket(p->ai_family, p->ai_socktype, p->ai_protocol));
    if (fd == plat::kInvalidSocket) continue;
#ifndef _WIN32
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
#ifdef _WIN32
    u_long nb = 1;
    ioctlsocket(static_cast<SOCKET>(fd), FIONBIO, &nb);
    int r = ::connect(static_cast<SOCKET>(fd), p->ai_addr, static_cast<int>(p->ai_addrlen));
    if (r == 0) {
      nb = 0;
      ioctlsocket(static_cast<SOCKET>(fd), FIONBIO, &nb);
      break;
    }
    if (WSAGetLastError() == WSAEWOULDBLOCK) {
      fd_set wfds;
      FD_ZERO(&wfds);
      FD_SET(static_cast<SOCKET>(fd), &wfds);
      struct timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
      if (::select(0, nullptr, &wfds, nullptr, &tv) > 0) {
        int err = 0;
        int elen = sizeof(err);
        if (::getsockopt(static_cast<SOCKET>(fd), SOL_SOCKET, SO_ERROR,
                         reinterpret_cast<char*>(&err), &elen) == 0 && err == 0) {
          nb = 0;
          ioctlsocket(static_cast<SOCKET>(fd), FIONBIO, &nb);
          break;
        }
      }
    }
#else
    int flags = ::fcntl(fd, F_GETFL, 0);
    ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    int r = ::connect(fd, p->ai_addr, static_cast<socklen_t>(p->ai_addrlen));
    if (r == 0) {
      ::fcntl(fd, F_SETFL, flags);
      break;
    }
    if (errno == EINPROGRESS) {
      struct pollfd pfd{fd, POLLOUT, 0};
      if (::poll(&pfd, 1, timeout_ms) > 0) {
        int err = 0;
        socklen_t elen = sizeof(err);
        if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &elen) == 0 && err == 0) {
          ::fcntl(fd, F_SETFL, flags);
          break;
        }
      }
    }
#endif
    plat::close_socket(fd);
    fd = plat::kInvalidSocket;
  }
  ::freeaddrinfo(res);
  return fd;
}

bool tcp_probe(const std::string& host, int port, int timeout_ms) {
  auto fd = connect_tcp(host, port, timeout_ms);
  if (fd == plat::kInvalidSocket) return false;
  plat::close_socket(fd);
  return true;
}

ClientResponse local_http_request(const std::string& url,
                                  const std::string& method,
                                  const std::string& body,
                                  const std::string& content_type,
                                  int timeout_ms,
                                  bool loopback_only) {
  ClientResponse out;
  std::string host, path;
  int port = 80;
  if (!parse_url(url, host, port, path)) {
    out.error = "unsupported URL";
    return out;
  }
  if (loopback_only && !is_loopback_host(host)) {
    out.error = "non-loopback target refused";
    return out;
  }
  auto fd = connect_tcp(host, port, timeout_ms);
  if (fd == plat::kInvalidSocket) {
    out.error = "connection refused";
    return out;
  }
  plat::set_socket_timeouts(fd, timeout_ms, timeout_ms);
  std::ostringstream req;
  req << method << " " << path << " HTTP/1.1\r\n"
      << "Host: " << host << ":" << port << "\r\n"
      << "Connection: close\r\n";
  if (!body.empty()) {
    req << "Content-Type: " << content_type << "\r\n"
        << "Content-Length: " << body.size() << "\r\n";
  }
  req << "\r\n" << body;
  std::string raw_req = req.str();
  if (!send_all(fd, raw_req.data(), raw_req.size())) {
    plat::close_socket(fd);
    out.error = "send failed";
    return out;
  }

  std::string resp;
  char buf[4096];
  static constexpr std::size_t kMaxResp = 2 * 1024 * 1024;
  while (resp.size() < kMaxResp) {
#ifdef _WIN32
    int n = ::recv(static_cast<SOCKET>(fd), buf, sizeof(buf), 0);
#else
    ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
#endif
    if (n <= 0) break;
    resp.append(buf, static_cast<std::size_t>(n));
  }
  plat::close_socket(fd);

  auto sep = resp.find("\r\n\r\n");
  if (sep == std::string::npos) {
    out.error = "invalid HTTP response";
    return out;
  }
  std::string head = resp.substr(0, sep);
  std::string payload = resp.substr(sep + 4);
  auto first_line = head.substr(0, head.find("\r\n"));
  auto sp = first_line.find(' ');
  if (sp != std::string::npos) {
    try {
      out.status = std::stoi(first_line.substr(sp + 1));
    } catch (...) {}
  }

  // Decode chunked transfer encoding if present.
  std::string low_head = plat::to_lower(head);
  if (low_head.find("transfer-encoding: chunked") != std::string::npos) {
    std::string decoded;
    std::size_t pos = 0;
    while (pos < payload.size()) {
      auto crlf = payload.find("\r\n", pos);
      if (crlf == std::string::npos) break;
      std::size_t sz = 0;
      try {
        sz = static_cast<std::size_t>(std::stoull(payload.substr(pos, crlf - pos), nullptr, 16));
      } catch (...) {
        break;
      }
      if (sz == 0) break;
      pos = crlf + 2;
      if (pos + sz > payload.size()) {
        decoded.append(payload.data() + pos, payload.size() - pos);
        break;
      }
      decoded.append(payload.data() + pos, sz);
      pos += sz + 2;
    }
    out.body = std::move(decoded);
  } else {
    out.body = std::move(payload);
  }
  out.ok = (out.status >= 200 && out.status < 300);
  return out;
}

}  // namespace kalideck::http
