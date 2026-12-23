#pragma once

#include "auth.hpp"
#include "config.hpp"
#include "docker.hpp"
#include "http.hpp"
#include "jobs.hpp"
#include "llms.hpp"
#include "privacy.hpp"
#include "pty.hpp"
#include "system.hpp"
#include "tools.hpp"

#include <string>

namespace kalideck {

class DeckApp {
 public:
  explicit DeckApp(Config cfg);

  bool start();
  void stop();
  int bound_port() const { return server_.bound_port(); }
  const Config& config() const { return cfg_; }
  std::string effective_mode() const { return terminals_.effective_mode(); }

 private:
  http::Response handle_http(const http::Request& req);
  http::Response handle_api(const http::Request& req);
  http::Response serve_static(const http::Request& req);
  bool check_ws_auth(const http::Request& req, std::string& rej_status, std::string& rej_msg);
  void handle_ws(std::shared_ptr<http::WebSocket> ws, const http::Request& req);

  std::string client_ip(const http::Request& req) const;
  bool is_https_req(const http::Request& req) const;

  Config cfg_;
  AuthManager auth_;
  docker::Client docker_;
  JobManager jobs_;
  TerminalManager terminals_;
  SystemMonitor system_;
  ToolCatalog tools_;
  PrivacyManager privacy_;
  LlmManager llms_;
  http::Server server_;
};

}  // namespace kalideck
