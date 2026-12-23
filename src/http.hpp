#pragma once

#include "platform.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace kalideck::http {

struct Request {
  std::string method;
  std::string raw_target;
  std::string path;
  std::string query;
  std::map<std::string, std::string> headers;  // lowercased keys
  std::unordered_map<std::string, std::string> query_params;
  std::string body;
  std::string peer_ip;

  std::string header(std::string_view key, const std::string& def = "") const;
  std::string param(const std::string& key, const std::string& def = "") const;
};

struct Response {
  int status = 200;
  std::string content_type = "application/json; charset=utf-8";
  std::string body;
  std::vector<std::pair<std::string, std::string>> headers;
  bool skip_security_headers = false;

  void set_header(const std::string& k, const std::string& v) { headers.emplace_back(k, v); }
  static Response json(int code, const std::string& json_body);
  static Response text(int code, const std::string& body, const std::string& mime = "text/plain; charset=utf-8");
  static Response binary(int code, const unsigned char* data, std::size_t len, const std::string& mime);
};

class WebSocket {
 public:
  explicit WebSocket(plat::socket_t fd);
  ~WebSocket();
  WebSocket(const WebSocket&) = delete;
  WebSocket& operator=(const WebSocket&) = delete;

  bool send_text(std::string_view msg);
  bool send_binary(const unsigned char* data, std::size_t len);
  bool send_binary(std::string_view data);
  bool send_pong(std::string_view payload);
  void close(std::uint16_t code = 1000, std::string_view reason = "");
  bool is_open() const { return open_.load(); }

  // Called by server loop: reads one message (handles masking, fragmentation, ping).
  // Returns false on close/error.
  bool read_message(std::string& out_data, bool& out_binary);

 private:
  bool send_frame(unsigned char opcode, const unsigned char* data, std::size_t len);
  bool read_exact(unsigned char* dst, std::size_t len);

  plat::socket_t fd_;
  std::mutex send_mu_;
  std::atomic<bool> open_{true};
};

using HttpHandler = std::function<Response(const Request&)>;
using WsAuthCheck = std::function<bool(const Request&, std::string& reject_status, std::string& reject_msg)>;
using WsHandler = std::function<void(std::shared_ptr<WebSocket>, const Request&)>;

class Server {
 public:
  Server(std::string host, int port);
  ~Server();

  void set_http_handler(HttpHandler h) { http_handler_ = std::move(h); }
  void set_ws_handlers(WsAuthCheck auth, WsHandler handler) {
    ws_auth_ = std::move(auth);
    ws_handler_ = std::move(handler);
  }

  bool start();
  void stop();
  int bound_port() const { return port_; }
  std::string bound_host() const { return host_; }

  static std::string url_decode(std::string_view s);
  static bool is_safe_path(std::string_view path);

 private:
  void accept_loop();
  void handle_client(plat::socket_t fd, std::string peer_ip);
  void write_http_response(plat::socket_t fd, const Response& resp, bool head_only, bool close_conn);

  std::string host_;
  int port_;
  plat::socket_t listen_fd_ = plat::kInvalidSocket;
  std::atomic<bool> running_{false};
  std::atomic<int> active_conns_{0};
  std::thread accept_thread_;

  HttpHandler http_handler_;
  WsAuthCheck ws_auth_;
  WsHandler ws_handler_;
};

// Lightweight loopback HTTP GET/POST client for local probes (Ollama/llama.cpp/health).
struct ClientResponse {
  bool ok = false;
  int status = 0;
  std::string body;
  std::string error;
};

ClientResponse local_http_request(const std::string& url,
                                  const std::string& method = "GET",
                                  const std::string& body = "",
                                  const std::string& content_type = "application/json",
                                  int timeout_ms = 2000,
                                  bool loopback_only = true);

bool tcp_probe(const std::string& host, int port, int timeout_ms = 500);

}  // namespace kalideck::http
