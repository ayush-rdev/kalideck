#include "llms.hpp"
#include "http.hpp"
#include "platform.hpp"

#include <algorithm>
#include <filesystem>

namespace kalideck {

LlmManager::LlmManager(const Config& cfg) : cfg_(cfg) {}

Json LlmManager::status() const {
  Json out = Json::object();
  out["llmsDir"] = cfg_.llms_dir.string();
  out["llmsDirExists"] = plat::file_exists(cfg_.llms_dir);

  // 1. Detect Ollama on loopback
  Json ollama = Json::object();
  ollama["url"] = cfg_.ollama_url;
  ollama["binary"] = plat::find_in_path("ollama").has_value();
  auto ol_resp = http::local_http_request(cfg_.ollama_url + "/api/tags", "GET", "", "application/json", 800, true);
  ollama["up"] = ol_resp.ok;
  Json ol_models = Json::array();
  if (ol_resp.ok) {
    Json parsed;
    if (Json::parse(ol_resp.body, parsed)) {
      for (const auto& m : parsed.at("models").as_array()) {
        Json item = Json::object();
        item["name"] = m.at("name").as_string();
        item["size"] = m.at("size").as_int(0);
        ol_models.push_back(std::move(item));
      }
    }
  }
  ollama["models"] = std::move(ol_models);
  out["ollama"] = std::move(ollama);

  // 2. Detect llama.cpp server on loopback (never self-probe Kali Deck's own port)
  Json llama = Json::object();
  llama["url"] = cfg_.llama_url;
  llama["binary"] = plat::find_in_path("llama-server").has_value() || plat::find_in_path("llama-cli").has_value();
  auto ll_resp = http::local_http_request(cfg_.llama_url + "/v1/models", "GET", "", "application/json", 800, true);
  llama["up"] = ll_resp.ok;
  Json ll_models = Json::array();
  if (ll_resp.ok) {
    Json parsed;
    if (Json::parse(ll_resp.body, parsed)) {
      for (const auto& m : parsed.at("data").as_array()) {
        Json item = Json::object();
        item["name"] = m.at("id").as_string();
        ll_models.push_back(std::move(item));
      }
    }
  }
  llama["models"] = std::move(ll_models);
  out["llamaCpp"] = std::move(llama);

  // 3. Detect Open WebUI on loopback
  Json webui = Json::object();
  webui["url"] = cfg_.open_webui_url;
  auto ow_resp = http::local_http_request(cfg_.open_webui_url + "/health", "GET", "", "application/json", 600, true);
  webui["up"] = ow_resp.ok || ow_resp.status == 200 || ow_resp.status == 302;
  out["openWebUi"] = std::move(webui);

  // 4. Scan llms/models/ for local GGUF weights
  Json ggufs = Json::array();
  fs::path models_dir = cfg_.llms_dir / "models";
  std::error_code ec;
  if (fs::exists(models_dir, ec) && fs::is_directory(models_dir, ec)) {
    for (const auto& e : fs::directory_iterator(models_dir, ec)) {
      if (!e.is_regular_file(ec)) continue;
      std::string ext = plat::to_lower(e.path().extension().string());
      if (ext == ".gguf" || ext == ".bin" || ext == ".safetensors") {
        Json g = Json::object();
        g["name"] = e.path().filename().string();
        g["size"] = static_cast<std::int64_t>(e.file_size(ec));
        ggufs.push_back(std::move(g));
      }
    }
  }
  out["localModels"] = std::move(ggufs);

  // 5. Scan llms/docs and llms/prompts
  Json docs = Json::array();
  for (const char* name : {"llms.txt", "AGENTS.md", "api-reference.md", "tools-schema.md"}) {
    fs::path p = cfg_.llms_dir / name;
    if (plat::file_exists(p)) {
      Json d = Json::object();
      d["name"] = name;
      d["size"] = static_cast<std::int64_t>(fs::file_size(p, ec));
      docs.push_back(std::move(d));
    }
  }
  out["docs"] = std::move(docs);

  Json prompts = Json::array();
  fs::path pdir = cfg_.llms_dir / "prompts";
  if (fs::exists(pdir, ec) && fs::is_directory(pdir, ec)) {
    for (const auto& e : fs::directory_iterator(pdir, ec)) {
      if (!e.is_regular_file(ec)) continue;
      std::string ext = plat::to_lower(e.path().extension().string());
      if (ext != ".md" && ext != ".txt") continue;
      Json p = Json::object();
      p["name"] = e.path().filename().string();
      p["content"] = plat::read_text_file(e.path(), 16384).value_or("");
      prompts.push_back(std::move(p));
    }
  }
  out["prompts"] = std::move(prompts);
  return out;
}

Json LlmManager::read_doc(const std::string& name) const {
  // Strict allowlist — zero path traversal possible.
  std::string safe;
  if (name == "llms.txt" || name == "AGENTS.md" ||
      name == "api-reference.md" || name == "tools-schema.md") {
    safe = name;
  } else {
    return Json(nullptr);
  }
  auto text = plat::read_text_file(cfg_.llms_dir / safe, 256 * 1024);
  if (!text) return Json(nullptr);
  Json out = Json::object();
  out["name"] = safe;
  out["content"] = *text;
  return out;
}

Json LlmManager::chat(const std::string& provider, const std::string& model,
                      const std::string& prompt, const std::string& system_prompt) const {
  Json res = Json::object();
  if (prompt.empty() || prompt.size() > 32000) {
    res["ok"] = false;
    res["error"] = "prompt must be 1..32000 bytes";
    return res;
  }
  if (provider == "ollama") {
    Json req = Json::object();
    req["model"] = model;
    req["stream"] = false;
    Json msgs = Json::array();
    if (!system_prompt.empty()) {
      Json sm = Json::object();
      sm["role"] = "system";
      sm["content"] = system_prompt.substr(0, 8000);
      msgs.push_back(std::move(sm));
    }
    Json um = Json::object();
    um["role"] = "user";
    um["content"] = prompt;
    msgs.push_back(std::move(um));
    req["messages"] = std::move(msgs);
    auto resp = http::local_http_request(cfg_.ollama_url + "/api/chat", "POST", req.dump(),
                                         "application/json", 120000, true);
    if (!resp.ok) {
      res["ok"] = false;
      res["error"] = resp.error.empty() ? ("ollama HTTP " + std::to_string(resp.status)) : resp.error;
      return res;
    }
    Json parsed;
    if (!Json::parse(resp.body, parsed)) {
      res["ok"] = false;
      res["error"] = "invalid ollama response";
      return res;
    }
    res["ok"] = true;
    res["reply"] = parsed.at("message").at("content").as_string();
    res["model"] = model;
    return res;
  }

  if (provider == "llama") {
    Json req = Json::object();
    if (!model.empty()) req["model"] = model;
    req["stream"] = false;
    Json msgs = Json::array();
    if (!system_prompt.empty()) {
      Json sm = Json::object();
      sm["role"] = "system";
      sm["content"] = system_prompt.substr(0, 8000);
      msgs.push_back(std::move(sm));
    }
    Json um = Json::object();
    um["role"] = "user";
    um["content"] = prompt;
    msgs.push_back(std::move(um));
    req["messages"] = std::move(msgs);
    auto resp = http::local_http_request(cfg_.llama_url + "/v1/chat/completions", "POST", req.dump(),
                                         "application/json", 120000, true);
    if (!resp.ok) {
      res["ok"] = false;
      res["error"] = resp.error.empty() ? ("llama.cpp HTTP " + std::to_string(resp.status)) : resp.error;
      return res;
    }
    Json parsed;
    if (!Json::parse(resp.body, parsed)) {
      res["ok"] = false;
      res["error"] = "invalid llama.cpp response";
      return res;
    }
    const auto& choices = parsed.at("choices").as_array();
    res["ok"] = true;
    res["reply"] = choices.empty() ? "" : choices[0].at("message").at("content").as_string();
    res["model"] = model;
    return res;
  }

  res["ok"] = false;
  res["error"] = "unknown provider (expected ollama or llama)";
  return res;
}

}  // namespace kalideck
