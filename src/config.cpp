#include "config.hpp"
#include "crypto.hpp"
#include "platform.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <sstream>

namespace kalideck {

namespace {

std::map<std::string, std::string> parse_env_file(const fs::path& path) {
  std::map<std::string, std::string> out;
  auto raw = plat::read_text_file(path, 256 * 1024);
  if (!raw) return out;
  for (const auto& line_raw : plat::split(*raw, '\n')) {
    std::string line = plat::trim(line_raw);
    if (line.empty() || line[0] == '#') continue;
    auto eq = line.find('=');
    if (eq == std::string::npos || eq == 0) continue;
    std::string key = plat::trim(line.substr(0, eq));
    bool valid_key = std::isalpha(static_cast<unsigned char>(key[0])) || key[0] == '_';
    for (char c : key) {
      if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') valid_key = false;
    }
    if (!valid_key) continue;
    std::string val = plat::trim(line.substr(eq + 1));
    if (val.size() >= 2 && ((val.front() == '"' && val.back() == '"') ||
                            (val.front() == '\'' && val.back() == '\''))) {
      val = val.substr(1, val.size() - 2);
    }
    out[key] = val;
  }
  return out;
}

fs::path discover_repo_root() {
  std::vector<fs::path> seeds;
  std::error_code ec;
  if (auto kh = plat::get_env("KALIDECK_HOME"); kh && !kh->empty()) {
    seeds.push_back(*kh);
  }
  seeds.push_back(fs::current_path(ec));
  auto exe = plat::executable_path();
  if (!exe.empty()) {
    seeds.push_back(exe.parent_path());
    seeds.push_back(exe.parent_path().parent_path());
  }
  auto home = plat::home_dir();
  if (!home.empty()) {
    seeds.push_back(home / "kalideck");
    seeds.push_back(home / ".local" / "share" / "kalideck");
  }
  for (const auto& seed : seeds) {
    fs::path cur = seed;
    for (int i = 0; i < 4; ++i) {
      if (plat::file_exists(cur / "kali-lab" / "catalog.json")) return cur;
      if (!cur.has_parent_path() || cur == cur.parent_path()) break;
      cur = cur.parent_path();
    }
  }
  return fs::current_path(ec);
}

std::string update_env_key(const std::string& content, const std::string& key,
                           const std::string& value, const std::string& comment = {}) {
  std::vector<std::string> lines = content.empty() ? std::vector<std::string>{} : plat::split(content, '\n');
  bool replaced = false;
  std::string out;
  for (const auto& line : lines) {
    std::string t = plat::trim(line);
    if (plat::starts_with(t, key + "=")) {
      if (!replaced) {
        out += key + "=" + value + "\n";
        replaced = true;
      }
      continue;
    }
    if (!line.empty() || !out.empty()) out += line + "\n";
  }
  if (!replaced) {
    if (!out.empty() && out.back() != '\n') out += "\n";
    if (!comment.empty()) out += "# " + comment + "\n";
    out += key + "=" + value + "\n";
  }
  return out;
}

}  // namespace

Config Config::load(const fs::path& explicit_env) {
  Config cfg;
  cfg.repo_root = discover_repo_root();
  cfg.deck_dir = cfg.repo_root / "kali-deck";
  if (!plat::file_exists(cfg.deck_dir)) {
    cfg.deck_dir = plat::home_dir() / ".config" / "kalideck";
  }
  cfg.env_file = explicit_env.empty() ? (cfg.deck_dir / ".env") : explicit_env;
  cfg.state_file = cfg.env_file.parent_path() / ".deck-state.json";
  cfg.catalog_file = cfg.repo_root / "kali-lab" / "catalog.json";
  cfg.llms_dir = cfg.repo_root / "llms";
  cfg.static_dir = cfg.deck_dir / "dist";

  auto env_map = parse_env_file(cfg.env_file);
  auto get = [&](const char* k, const std::string& def) -> std::string {
    if (auto pv = plat::get_env(k); pv && !pv->empty()) return *pv;
    auto it = env_map.find(k);
    if (it != env_map.end() && !it->second.empty()) return it->second;
    return def;
  };

  cfg.host = get("DECK_HOST", "127.0.0.1");
  try {
    int p = std::stoi(get("DECK_PORT", "8080"));
    if (p >= 1 && p <= 65535) cfg.port = p;
  } catch (...) {}

  std::string cont = get("KALI_CONTAINER", "kali-lab");
  if (is_valid_container_id(cont)) cfg.container = cont;

  std::string m = plat::to_lower(get("DECK_MODE", "auto"));
  if (m == "auto" || m == "docker" || m == "native") cfg.mode = m;

  cfg.password = get("DECK_PASSWORD", "");
  cfg.password_hash = get("DECK_PASSWORD_HASH", "");
  cfg.trust_proxy = get("DECK_TRUST_PROXY", "0") == "1";
  cfg.secure_cookie = get("DECK_SECURE_COOKIE", "0") == "1";
  cfg.ollama_url = get("OLLAMA_URL", "http://127.0.0.1:11434");
  cfg.llama_url = get("LLAMA_SERVER_URL", "http://127.0.0.1:8081");
  cfg.open_webui_url = get("OPEN_WEBUI_URL", "http://127.0.0.1:3000");

  if (auto s = get("KALIDECK_STATIC_DIR", ""); !s.empty()) cfg.static_dir = fs::path(s);
  if (auto s = get("KALIDECK_CATALOG", ""); !s.empty()) cfg.catalog_file = fs::path(s);
  if (auto s = get("KALIDECK_LLMS_DIR", ""); !s.empty()) cfg.llms_dir = fs::path(s);

  // Build service list dynamically: always include Kali Deck itself plus
  // optional standard lab services and anything in DECK_SERVICES (name:port,...).
  cfg.services.push_back({"deck", "Kali Deck", cfg.port, true, false});
  cfg.services.push_back({"ttyd", "kali-tui (ttyd)", 7681, false, true});
  cfg.services.push_back({"torbrowser", "Tor Browser", 5800, false, true});
  cfg.services.push_back({"openwebui", "Open WebUI", 3000, false, true});
  cfg.services.push_back({"ollama", "Ollama API", 11434, false, true});

  std::string extra = get("DECK_SERVICES", "");
  if (!extra.empty()) {
    for (const auto& entry : plat::split(extra, ',')) {
      auto kv = plat::split(plat::trim(entry), ':');
      if (kv.size() != 2) continue;
      int p = 0;
      try {
        p = std::stoi(kv[1]);
      } catch (...) {
        continue;
      }
      if (p < 1 || p > 65535) continue;
      std::string name = plat::trim(kv[0]);
      if (name.empty()) continue;
      std::string id = plat::to_lower(name);
      std::replace(id.begin(), id.end(), ' ', '-');
      cfg.services.push_back({id, name, p, false, true});
    }
  }
  return cfg;
}

bool Config::ensure_password() {
  if (!password_hash.empty() || !password.empty()) return true;
  std::string generated = crypto::random_base64url(18);
  if (generated.empty()) return false;
  password = generated;
  password_generated = true;
  std::string existing = plat::read_text_file(env_file, 256 * 1024).value_or("");
  // Store PBKDF2 hash in .env? Wait: README says `grep DECK_PASSWORD kali-deck/.env` works on first install.
  // Keep generated DECK_PASSWORD in 0600 .env so first-time users can read it, and support
  // `kalideck password hash` to migrate to DECK_PASSWORD_HASH (PBKDF2-HMAC-SHA256).
  std::string updated = update_env_key(existing, "DECK_PASSWORD", generated,
                                       "kali-deck generated password (mode 0600)");
  plat::write_secret_file(env_file, updated);
  return true;
}

bool Config::reset_password(const std::string& new_password, bool store_hashed) {
  if (new_password.size() < 8) return false;
  std::string existing = plat::read_text_file(env_file, 256 * 1024).value_or("");
  if (store_hashed) {
    std::string h = crypto::make_password_hash(new_password);
    if (h.empty()) return false;
    std::string updated;
    for (const auto& line : plat::split(existing, '\n')) {
      if (plat::starts_with(plat::trim(line), "DECK_PASSWORD=")) continue;
      if (!line.empty() || !updated.empty()) updated += line + "\n";
    }
    updated = update_env_key(updated, "DECK_PASSWORD_HASH", h, "PBKDF2-HMAC-SHA256 password hash");
    if (!plat::write_secret_file(env_file, updated)) return false;
    password.clear();
    password_hash = h;
    return true;
  }
  std::string updated = update_env_key(existing, "DECK_PASSWORD", new_password);
  if (!plat::write_secret_file(env_file, updated)) return false;
  password = new_password;
  password_hash.clear();
  return true;
}

bool Config::verify_password(const std::string& candidate) const {
  if (!password_hash.empty()) {
    return crypto::verify_password_hash(candidate, password_hash);
  }
  if (password.empty()) return false;
  return crypto::constant_time_eq(candidate, password);
}

Json Config::load_state() {
  std::lock_guard<std::mutex> lk(state_mu_);
  if (state_loaded_) return state_cache_;
  state_cache_ = Json::object();
  if (auto raw = plat::read_text_file(state_file, 64 * 1024)) {
    Json parsed;
    if (Json::parse(*raw, parsed) && parsed.is_object()) state_cache_ = std::move(parsed);
  }
  state_loaded_ = true;
  return state_cache_;
}

Json Config::save_state(const Json& patch) {
  std::lock_guard<std::mutex> lk(state_mu_);
  if (!state_loaded_) {
    state_cache_ = Json::object();
    if (auto raw = plat::read_text_file(state_file, 64 * 1024)) {
      Json parsed;
      if (Json::parse(*raw, parsed) && parsed.is_object()) state_cache_ = std::move(parsed);
    }
    state_loaded_ = true;
  }
  if (patch.is_object()) {
    for (const auto& [k, v] : patch.as_object()) state_cache_[k] = v;
  }
  plat::write_secret_file(state_file, state_cache_.dump(2) + "\n");
  return state_cache_;
}

bool Config::is_valid_container_id(std::string_view s) {
  if (s.empty() || s.size() > 128) return false;
  if (!std::isalnum(static_cast<unsigned char>(s[0]))) return false;
  for (char c : s) {
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '.' && c != '-') return false;
  }
  return true;
}

bool Config::is_valid_project_name(std::string_view s) {
  if (s.empty() || s.size() > 64) return false;
  if (!std::isalnum(static_cast<unsigned char>(s[0]))) return false;
  for (char c : s) {
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-' && c != '.') return false;
  }
  return true;
}

bool Config::is_valid_wg_name(std::string_view s) {
  if (s.size() < 4 || s.size() > 15) return false;  // Linux IFNAMSIZ-1 is 15
  if (!plat::starts_with(s, "wg-")) return false;
  for (char c : s) {
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '.' && c != '-') return false;
  }
  return true;
}

}  // namespace kalideck
