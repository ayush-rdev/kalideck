#pragma once

#include "json.hpp"

#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace kalideck {

namespace fs = std::filesystem;

struct ServiceSpec {
  std::string id;
  std::string name;
  int port = 0;
  bool self = false;
  bool optional = true;
};

struct Config {
  std::string host = "127.0.0.1";
  int port = 8080;
  std::string container = "kali-lab";
  std::string mode = "auto";  // auto | docker | native
  std::string password;       // plaintext if configured via DECK_PASSWORD or generated
  std::string password_hash;  // pbkdf2-sha256$... if configured via DECK_PASSWORD_HASH
  bool password_generated = false;
  bool trust_proxy = false;   // only honor X-Forwarded-For from loopback when true
  bool secure_cookie = false; // force Secure attribute
  bool allow_shell_exec = true;
  std::int64_t session_ttl_ms = 7LL * 24 * 60 * 60 * 1000;
  std::int64_t session_idle_ms = 24LL * 60 * 60 * 1000;
  std::string ollama_url = "http://127.0.0.1:11434";
  std::string llama_url = "http://127.0.0.1:8081";
  std::string open_webui_url = "http://127.0.0.1:3000";
  std::vector<ServiceSpec> services;

  fs::path repo_root;
  fs::path deck_dir;
  fs::path env_file;
  fs::path state_file;
  fs::path catalog_file;
  fs::path llms_dir;
  fs::path static_dir;

  static Config load(const fs::path& explicit_env = {});
  bool ensure_password();
  bool reset_password(const std::string& new_password, bool store_hashed = false);
  bool verify_password(const std::string& candidate) const;

  Json load_state();
  Json save_state(const Json& patch);

  static bool is_valid_container_id(std::string_view s);
  static bool is_valid_project_name(std::string_view s);
  static bool is_valid_wg_name(std::string_view s);

  Config() = default;
  Config(const Config& o)
      : host(o.host), port(o.port), container(o.container), mode(o.mode),
        password(o.password), password_hash(o.password_hash),
        password_generated(o.password_generated), trust_proxy(o.trust_proxy),
        secure_cookie(o.secure_cookie), allow_shell_exec(o.allow_shell_exec),
        session_ttl_ms(o.session_ttl_ms), session_idle_ms(o.session_idle_ms),
        ollama_url(o.ollama_url), llama_url(o.llama_url), open_webui_url(o.open_webui_url),
        services(o.services), repo_root(o.repo_root), deck_dir(o.deck_dir),
        env_file(o.env_file), state_file(o.state_file), catalog_file(o.catalog_file),
        llms_dir(o.llms_dir), static_dir(o.static_dir),
        state_cache_(o.state_cache_), state_loaded_(o.state_loaded_) {}
  Config(Config&& o) noexcept : Config(static_cast<const Config&>(o)) {}
  Config& operator=(const Config& o) {
    if (this != &o) {
      host = o.host; port = o.port; container = o.container; mode = o.mode;
      password = o.password; password_hash = o.password_hash;
      password_generated = o.password_generated; trust_proxy = o.trust_proxy;
      secure_cookie = o.secure_cookie; allow_shell_exec = o.allow_shell_exec;
      session_ttl_ms = o.session_ttl_ms; session_idle_ms = o.session_idle_ms;
      ollama_url = o.ollama_url; llama_url = o.llama_url; open_webui_url = o.open_webui_url;
      services = o.services; repo_root = o.repo_root; deck_dir = o.deck_dir;
      env_file = o.env_file; state_file = o.state_file; catalog_file = o.catalog_file;
      llms_dir = o.llms_dir; static_dir = o.static_dir;
      state_cache_ = o.state_cache_; state_loaded_ = o.state_loaded_;
    }
    return *this;
  }
  Config& operator=(Config&& o) noexcept { return (*this = static_cast<const Config&>(o)); }

 private:
  mutable std::mutex state_mu_;
  Json state_cache_;
  bool state_loaded_ = false;
};

}  // namespace kalideck
