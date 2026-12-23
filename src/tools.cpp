#include "tools.hpp"
#include "platform.hpp"

#include <algorithm>
#include <cctype>
#include <future>
#ifndef _WIN32
  #include <unistd.h>
#endif

namespace kalideck {

namespace {

std::optional<fs::path> find_tool_bin(const std::string& bin) {
  if (bin.empty()) return std::nullopt;
  if (auto p = plat::find_in_path(bin)) return p;
  fs::path home = plat::home_dir();
  if (!home.empty()) {
    std::vector<fs::path> dirs = {
        home / ".local" / "bin",
        home / "go" / "bin",
        home / ".cargo" / "bin",
        home / ".local" / "share" / "kalideck" / "bin",
    };
    for (const auto& d : dirs) {
      fs::path cand = d / bin;
#ifdef _WIN32
      std::error_code ec;
      if (fs::is_regular_file(cand, ec)) return cand;
#else
      if (::access(cand.c_str(), X_OK) == 0) return cand;
#endif
    }
  }
  return std::nullopt;
}

std::string toolchain_install_hint(const std::string& kind) {
  bool termux = plat::is_termux() && plat::find_in_path("pkg").has_value();
  bool apt = plat::find_in_path("apt-get").has_value();
  bool pac = plat::find_in_path("pacman").has_value();
  bool dnf = plat::find_in_path("dnf").has_value();
  bool brew = plat::find_in_path("brew").has_value();
  if (kind == "go") {
    if (termux) return "pkg install golang";
    if (pac) return "sudo pacman -S go";
    if (apt) return "sudo apt install golang-go";
    if (dnf) return "sudo dnf install golang";
    if (brew) return "brew install go";
  } else if (kind == "pipx") {
    if (termux) return "pkg install python && pip install pipx";
    if (pac) return "sudo pacman -S python-pipx";
    if (apt) return "sudo apt install pipx";
    if (dnf) return "sudo dnf install pipx";
    if (brew) return "brew install pipx";
  } else if (kind == "cargo") {
    if (termux) return "pkg install rust";
    if (pac) return "sudo pacman -S rust";
    if (apt) return "sudo apt install cargo";
    if (dnf) return "sudo dnf install cargo";
    if (brew) return "brew install rust";
  } else if (kind == "gem") {
    if (termux) return "pkg install ruby";
    if (pac) return "sudo pacman -S ruby";
    if (apt) return "sudo apt install ruby-full";
    if (dnf) return "sudo dnf install ruby";
    if (brew) return "brew install ruby";
  } else if (kind == "git") {
    if (termux) return "pkg install git";
    if (pac) return "sudo pacman -S git";
    if (apt) return "sudo apt install git";
    if (dnf) return "sudo dnf install git";
    if (brew) return "brew install git";
  }
  return "";
}

std::string strip_sudo_n(const std::vector<std::string>& argv) {
  std::string out;
  for (std::size_t i = 0; i < argv.size(); ++i) {
    if (i == 1 && argv[0] == "sudo" && argv[i] == "-n") continue;
    if (!out.empty()) out += ' ';
    out += argv[i];
  }
  return out;
}

}  // namespace

ToolCatalog::ToolCatalog(const Config& cfg, const docker::Client& docker)
    : cfg_(cfg), docker_(docker) {
  load();
}

bool ToolCatalog::is_valid_tool_id(std::string_view s) {
  if (s.empty() || s.size() > 64) return false;
  for (char c : s) {
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_' && c != '.') return false;
  }
  return true;
}

bool ToolCatalog::is_safe_pkg_spec(std::string_view s) {
  if (s.empty() || s.size() > 200) return false;
  for (char c : s) {
    if (std::isalnum(static_cast<unsigned char>(c)) ||
        c == '-' || c == '_' || c == '.' || c == '/' || c == ':' || c == '@' || c == '+' || c == '=') {
      continue;
    }
    return false;
  }
  return true;
}

bool ToolCatalog::is_safe_git_url(std::string_view s) {
  if (!plat::starts_with(s, "https://") || s.size() > 220) return false;
  for (char c : s) {
    if (std::isalnum(static_cast<unsigned char>(c)) ||
        c == '-' || c == '_' || c == '.' || c == '/' || c == ':') {
      continue;
    }
    return false;
  }
  return true;
}

bool ToolCatalog::is_safe_loot_name(std::string_view s) {
  if (s.empty() || s.size() > 80) return false;
  if (s[0] == '.') return false;
  if (s.find("..") != std::string_view::npos) return false;
  for (char c : s) {
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_' && c != '.') return false;
  }
  return true;
}

bool ToolCatalog::load(std::string* err) {
  std::lock_guard<std::mutex> lk(mu_);
  auto raw = plat::read_text_file(cfg_.catalog_file, 2 * 1024 * 1024);
  if (!raw) {
    if (err) *err = "cannot read catalog: " + cfg_.catalog_file.string();
    return false;
  }
  Json doc;
  std::string jerr;
  if (!Json::parse(*raw, doc, &jerr) || !doc.is_object()) {
    if (err) *err = "invalid catalog JSON: " + jerr;
    return false;
  }

  categories_.clear();
  for (const auto& c : doc.at("categories").as_array()) {
    categories_.push_back({c.at("id").as_string(), c.at("name").as_string()});
  }
  tools_.clear();
  for (const auto& t : doc.at("tools").as_array()) {
    ToolEntry e;
    e.id = t.at("id").as_string();
    e.name = t.at("name").as_string();
    e.cat = t.at("cat").as_string();
    e.bin = t.at("bin").as_string();
    e.desc = t.at("desc").as_string();
    e.kind = t.at("kind").as_string();
    e.spec = t.at("spec").as_string();
    e.dest = t.at("dest").as_string();
    if (t.contains("pkg") && t.at("pkg").is_object()) {
      for (const auto& [mgr, pkg] : t.at("pkg").as_object()) {
        e.pkg_map[mgr] = pkg.as_string();
      }
    }
    for (const auto& dp : t.at("detect_paths").as_array()) {
      e.detect_paths.push_back(dp.as_string());
    }
    e.raw = t;
    tools_.push_back(std::move(e));
  }
  std::sort(tools_.begin(), tools_.end(), [](const ToolEntry& a, const ToolEntry& b) {
    return plat::to_lower(a.name) < plat::to_lower(b.name);
  });
  loaded_ = true;
  return true;
}

const ToolEntry* ToolCatalog::find(const std::string& id) const {
  std::lock_guard<std::mutex> lk(mu_);
  for (const auto& t : tools_) {
    if (t.id == id) return &t;
  }
  return nullptr;
}

std::string ToolCatalog::resolve_pkg_name(const ToolEntry& tool, const std::string& manager) const {
  auto it = tool.pkg_map.find(manager);
  if (it != tool.pkg_map.end() && is_safe_pkg_spec(it->second)) return it->second;
  return tool.spec;
}

bool ToolCatalog::is_installed_native(const ToolEntry& t) const {
  if (!t.detect_paths.empty()) {
    for (const auto& p : t.detect_paths) {
      if (plat::file_exists(p)) return true;
    }
    // Also check user-space native clone location for git-based wordlists/tools.
    fs::path local_clone = plat::home_dir() / ".local" / "share" / "kalideck" / "tools" / t.id;
    if (plat::file_exists(local_clone)) return true;
    return false;
  }
  if (t.bin.empty()) return false;
  return find_tool_bin(t.bin).has_value();
}

std::string ToolCatalog::version_native(const ToolEntry& t, bool* exec_ok) const {
  if (exec_ok) *exec_ok = false;
  if (t.bin.empty()) return "";
  auto exe = find_tool_bin(t.bin);
  if (!exe) {
    if (!t.detect_paths.empty() && is_installed_native(t)) {
      if (exec_ok) *exec_ok = true;
      return "data directory present";
    }
    return "";
  }
  // Never spawn heavy GUI apps during automated smoke checks.
  if (t.bin == "ghidra" || t.bin == "zaproxy" || t.bin == "burpsuite") {
    if (exec_ok) *exec_ok = true;
    return "GUI binary executable";
  }
  std::vector<const char*> flags = {"--version", "-V", "-version", "-v", "--help", "-h"};
  if (t.bin == "socat") flags = {"-V"};
  else if (t.bin == "auditctl") flags = {"-v"};
  else if (t.bin == "aircrack-ng") flags = {"--help"};
  else if (t.bin == "whois") flags = {"--version"};

  std::string fallback_line;
  for (const char* flag : flags) {
    auto r = plat::run_process({exe->string(), flag}, 3000, std::nullopt, {}, nullptr, nullptr, 8192);
    if (r.timed_out) continue;
    std::string first_line;
    for (const auto& ln : plat::split(r.output, '\n')) {
      std::string s = plat::trim(ln);
      if (!s.empty()) {
        first_line = s.substr(0, 90);
        break;
      }
    }
    std::string low = plat::to_lower(r.output);
    bool broken_loader = low.find("error while loading shared libraries") != std::string::npos ||
                         low.find("modulenotfounderror:") != std::string::npos ||
                         low.find("importerror:") != std::string::npos ||
                         low.find("syntaxerror:") != std::string::npos ||
                         low.find("cannot execute binary file") != std::string::npos;
    if (broken_loader) {
      if (exec_ok) *exec_ok = false;
      return first_line.empty() ? "runtime error" : first_line;
    }
    bool bad_flag = low.find("unrecognized option") != std::string::npos ||
                    low.find("unknown option") != std::string::npos ||
                    low.find("invalid option") != std::string::npos ||
                    low.find("you must be root") != std::string::npos;
    if (bad_flag) {
      if (fallback_line.empty() && !first_line.empty()) fallback_line = first_line;
      continue;
    }
    if (r.exit_code == 0 || !first_line.empty()) {
      if (exec_ok) *exec_ok = true;
      return first_line.empty() ? "ok" : first_line;
    }
  }
  if (!fallback_line.empty()) {
    if (exec_ok) *exec_ok = true;
    return fallback_line;
  }
  if (exec_ok) *exec_ok = false;
  return "no output";
}

std::map<std::string, bool> ToolCatalog::probe_status(bool refresh, std::string* err_out) {
  std::string mode = (cfg_.mode == "docker") ? "docker"
                     : (cfg_.mode == "native") ? "native"
                     : (docker_.container_running() ? "docker" : "native");
  std::int64_t now = plat::steady_ms();
  {
    std::lock_guard<std::mutex> lk(mu_);
    std::int64_t ttl = (mode == "native") ? 15000 : 90000;
    if (!refresh && !status_cache_.empty() && status_mode_ == mode && (now - status_ts_ms_) < ttl) {
      return status_cache_;
    }
  }

  std::map<std::string, bool> map;
  if (mode == "docker") {
    static const char* kProbePy =
        "import sys, json\n"
        "sys.path.insert(0, '/opt/kalitools')\n"
        "import kalitools\n"
        "cat = kalitools.load_catalog()\n"
        "print(json.dumps({t['id']: bool(kalitools.is_installed(t)) for t in cat['tools']}))\n";
    auto r = docker_.exec_run({"python3", "-c", kProbePy}, "", "", {}, false, 120, 40, 30000);
    std::string json_line;
    for (const auto& ln : plat::split(r.output, '\n')) {
      std::string t = plat::trim(ln);
      if (plat::starts_with(t, "{")) json_line = t;
    }
    Json parsed;
    if (r.exit_code == 0 && !json_line.empty() && Json::parse(json_line, parsed) && parsed.is_object()) {
      for (const auto& [k, v] : parsed.as_object()) map[k] = v.as_bool(false);
    } else {
      if (err_out) *err_out = r.error.empty() ? "container tool probe failed" : r.error;
    }
  } else {
    std::lock_guard<std::mutex> lk(mu_);
    for (const auto& t : tools_) map[t.id] = is_installed_native(t);
  }

  std::lock_guard<std::mutex> lk(mu_);
  if (!map.empty() || mode == "native") {
    status_cache_ = map;
    status_ts_ms_ = now;
    status_mode_ = mode;
  }
  return map;
}

Json ToolCatalog::catalog_with_status(bool refresh) {
  std::string err;
  auto map = probe_status(refresh, &err);
  std::string mode;
  {
    std::lock_guard<std::mutex> lk(mu_);
    mode = status_mode_;
  }
  Json cats = Json::array();
  Json tools_arr = Json::array();
  {
    std::lock_guard<std::mutex> lk(mu_);
    for (const auto& c : categories_) {
      int total = 0, installed = 0;
      for (const auto& t : tools_) {
        if (t.cat != c.id) continue;
        ++total;
        auto it = map.find(t.id);
        if (it != map.end() && it->second) ++installed;
      }
      Json cj = Json::object();
      cj["id"] = c.id;
      cj["name"] = c.name;
      cj["total"] = total;
      cj["installed"] = installed;
      cats.push_back(std::move(cj));
    }
    for (const auto& t : tools_) {
      Json tj = t.raw;
      auto it = map.find(t.id);
      tj["installed"] = (it != map.end() && it->second);
      if (mode == "native") {
        bool tty = false;
        std::string icmd = native_install_command(t, &tty);
        tj["installCmd"] = icmd;
        tj["installNeedsTty"] = tty;
      } else {
        tj["installCmd"] = "";
        tj["installNeedsTty"] = false;
      }
      tools_arr.push_back(std::move(tj));
    }
  }
  Json out = Json::object();
  out["categories"] = std::move(cats);
  out["tools"] = std::move(tools_arr);
  out["mode"] = mode;
  out["statusAt"] = plat::unix_ms();
  out["statusError"] = err.empty() ? Json(nullptr) : Json(err);
  return out;
}

Json ToolCatalog::tool_info(const std::string& id, bool refresh) {
  const ToolEntry* t = find(id);
  if (!t) return Json(nullptr);
  std::string mode = (cfg_.mode == "docker") ? "docker"
                     : (cfg_.mode == "native") ? "native"
                     : (docker_.container_running() ? "docker" : "native");
  bool inst = false;
  std::string ver;
  if (mode == "docker") {
    static const char* kVerPy =
        "import sys, json\n"
        "sys.path.insert(0, '/opt/kalitools')\n"
        "import kalitools\n"
        "by = kalitools.tools_by_id(kalitools.load_catalog())\n"
        "t = by[sys.argv[1]]\n"
        "ok = bool(kalitools.is_installed(t))\n"
        "print(json.dumps({'installed': ok, 'version': kalitools.version_of(t) if ok else ''}))\n";
    auto r = docker_.exec_run({"python3", "-c", kVerPy, id}, "", "", {}, false, 120, 40, 20000);
    for (const auto& ln : plat::split(r.output, '\n')) {
      std::string s = plat::trim(ln);
      if (plat::starts_with(s, "{")) {
        Json j;
        if (Json::parse(s, j)) {
          inst = j.at("installed").as_bool(false);
          ver = j.at("version").as_string();
        }
      }
    }
  } else {
    (void)refresh;
    inst = is_installed_native(*t);
    if (inst) ver = version_native(*t);
  }
  Json out = Json::object();
  out["tool"] = t->raw;
  out["installed"] = inst;
  out["version"] = ver;
  out["mode"] = mode;
  return out;
}

Json ToolCatalog::cached_smoke() const {
  std::lock_guard<std::mutex> lk(mu_);
  return smoke_cache_.is_null() ? Json::object() : smoke_cache_;
}

Json ToolCatalog::smoke_test(bool refresh) {
  auto status_map = probe_status(refresh);
  std::string mode = (cfg_.mode == "docker") ? "docker"
                     : (cfg_.mode == "native") ? "native"
                     : (docker_.container_running() ? "docker" : "native");
  std::vector<ToolEntry> installed_tools;
  {
    std::lock_guard<std::mutex> lk(mu_);
    for (const auto& t : tools_) {
      if (status_map[t.id]) installed_tools.push_back(t);
    }
  }

  Json results = Json::array();
  int ok_cnt = 0, broken_cnt = 0;

  if (mode == "docker") {
    static const char* kSmokePy =
        "import sys, json, subprocess, shutil, time\n"
        "sys.path.insert(0, '/opt/kalitools')\n"
        "import kalitools\n"
        "cat = kalitools.load_catalog()\n"
        "out = []\n"
        "for t in cat['tools']:\n"
        "  if not kalitools.is_installed(t): continue\n"
        "  exe = shutil.which(t.get('bin') or '')\n"
        "  t0 = time.monotonic()\n"
        "  ok, ver = False, ''\n"
        "  if not exe and t.get('detect_paths'):\n"
        "    ok, ver = True, 'data dir present'\n"
        "  elif exe:\n"
        "    for fl in ('--version', '-version', '-V', '--help', '-h'):\n"
        "      try:\n"
        "        p = subprocess.run([exe, fl], capture_output=True, text=True, timeout=3)\n"
        "        txt = (p.stdout or p.stderr or '').strip()\n"
        "        low = txt.lower()\n"
        "        if 'modulenotfounderror:' in low or 'importerror:' in low or 'error while loading shared libraries' in low:\n"
        "          ver = txt.splitlines()[0][:80] if txt else 'runtime error'; break\n"
        "        if p.returncode == 0 or txt:\n"
        "          ok = True; ver = txt.splitlines()[0][:80] if txt else 'ok'; break\n"
        "      except Exception: continue\n"
        "  out.append({'id': t['id'], 'name': t['name'], 'bin': t.get('bin',''), 'path': exe or '', 'ok': ok, 'status': 'ok' if ok else 'broken', 'ms': int((time.monotonic()-t0)*1000), 'version': ver})\n"
        "print(json.dumps(out))\n";
    auto r = docker_.exec_run({"python3", "-c", kSmokePy}, "", "", {}, false, 160, 40, 120000);
    for (const auto& ln : plat::split(r.output, '\n')) {
      std::string s = plat::trim(ln);
      if (plat::starts_with(s, "[")) {
        Json parsed;
        if (Json::parse(s, parsed) && parsed.is_array()) {
          for (const auto& item : parsed.as_array()) {
            if (item.at("ok").as_bool(false)) ++ok_cnt;
            else ++broken_cnt;
            results.push_back(item);
          }
        }
      }
    }
  } else {
    // Run parallel worker pool (batch of 6) for ultra-fast native smoke testing.
    std::size_t idx = 0;
    while (idx < installed_tools.size()) {
      std::size_t end = std::min(idx + 6, installed_tools.size());
      std::vector<std::future<Json>> futs;
      for (std::size_t i = idx; i < end; ++i) {
        ToolEntry t = installed_tools[i];
        futs.push_back(std::async(std::launch::async, [this, t]() {
          std::int64_t t0 = plat::steady_ms();
          bool exec_ok = false;
          std::string ver = version_native(t, &exec_ok);
          auto exe = find_tool_bin(t.bin);
          Json item = Json::object();
          item["id"] = t.id;
          item["name"] = t.name;
          item["bin"] = t.bin;
          item["path"] = exe ? exe->string() : "";
          item["ok"] = exec_ok;
          item["status"] = exec_ok ? "ok" : "broken";
          item["ms"] = static_cast<std::int64_t>(plat::steady_ms() - t0);
          item["version"] = ver;
          return item;
        }));
      }
      for (auto& f : futs) {
        Json item = f.get();
        if (item.at("ok").as_bool(false)) ++ok_cnt;
        else ++broken_cnt;
        results.push_back(std::move(item));
      }
      idx = end;
    }
  }

  Json out = Json::object();
  out["mode"] = mode;
  out["ts"] = plat::unix_ms();
  out["installed"] = static_cast<std::int64_t>(installed_tools.size());
  out["ok"] = ok_cnt;
  out["broken"] = broken_cnt;
  out["results"] = std::move(results);
  {
    std::lock_guard<std::mutex> lk(mu_);
    smoke_cache_ = out;
  }
  return out;
}

std::vector<std::string> ToolCatalog::build_native_install_argv(const ToolEntry& tool) const {
  if (tool.kind == "apt") {
    if (plat::is_termux() && plat::find_in_path("pkg")) {
      std::string spec = resolve_pkg_name(tool, "termux");
      if (is_safe_pkg_spec(spec)) return {"pkg", "install", "-y", spec};
      return {};
    }
    if (plat::find_in_path("apt-get")) {
      if (!is_safe_pkg_spec(tool.spec)) return {};
      if (plat::is_root()) return {"apt-get", "install", "-y", "--no-install-recommends", tool.spec};
      return {"sudo", "-n", "apt-get", "install", "-y", "--no-install-recommends", tool.spec};
    }
    if (plat::find_in_path("pacman")) {
      std::string spec = resolve_pkg_name(tool, "pacman");
      if (!is_safe_pkg_spec(spec)) return {};
      if (plat::is_root()) return {"pacman", "-S", "--noconfirm", "--needed", spec};
      return {"sudo", "-n", "pacman", "-S", "--noconfirm", "--needed", spec};
    }
    if (plat::find_in_path("dnf")) {
      std::string spec = resolve_pkg_name(tool, "dnf");
      if (!is_safe_pkg_spec(spec)) return {};
      if (plat::is_root()) return {"dnf", "install", "-y", spec};
      return {"sudo", "-n", "dnf", "install", "-y", spec};
    }
    if (plat::find_in_path("brew")) {
      std::string spec = resolve_pkg_name(tool, "brew");
      if (!is_safe_pkg_spec(spec)) return {};
      return {"brew", "install", spec};
    }
    return {};
  }
  if (tool.kind == "go") {
    auto go_bin = find_tool_bin("go");
    if (!is_safe_pkg_spec(tool.spec) || !go_bin) return {};
    return {go_bin->string(), "install", tool.spec};
  }
  if (tool.kind == "pipx") {
    auto pipx_bin = find_tool_bin("pipx");
    if (!is_safe_pkg_spec(tool.spec) || !pipx_bin) return {};
    return {pipx_bin->string(), "install", "--force", tool.spec};
  }
  if (tool.kind == "pip") {
    if (!is_safe_pkg_spec(tool.spec)) return {};
    if (auto p3 = find_tool_bin("pip3")) {
      return {p3->string(), "install", "--user", tool.spec};
    }
    return {};
  }
  if (tool.kind == "cargo") {
    auto cargo_bin = find_tool_bin("cargo");
    if (!is_safe_pkg_spec(tool.spec) || !cargo_bin) return {};
    return {cargo_bin->string(), "install", tool.spec};
  }
  if (tool.kind == "gem") {
    auto gem_bin = find_tool_bin("gem");
    if (!is_safe_pkg_spec(tool.spec) || !gem_bin) return {};
    return {gem_bin->string(), "install", "--no-document", tool.spec};
  }
  if (tool.kind == "git") {
    if (!is_safe_git_url(tool.spec) || !plat::find_in_path("git")) return {};
    fs::path dest = (plat::is_root() && !tool.dest.empty())
                        ? fs::path(tool.dest)
                        : (plat::home_dir() / ".local" / "share" / "kalideck" / "tools" / tool.id);
    std::error_code ec;
    fs::create_directories(dest.parent_path(), ec);
    return {"git", "clone", "--depth", "1", tool.spec, dest.string()};
  }
  return {};
}

std::string ToolCatalog::native_install_command(const ToolEntry& tool, bool* needs_tty) const {
  if (needs_tty) *needs_tty = false;
  if (tool.kind == "apt") {
    if (plat::is_termux() && plat::find_in_path("pkg")) {
      std::string spec = resolve_pkg_name(tool, "termux");
      return is_safe_pkg_spec(spec) ? ("pkg install -y " + spec) : "";
    }
    if (plat::find_in_path("apt-get")) {
      if (!is_safe_pkg_spec(tool.spec)) return "";
      if (needs_tty) *needs_tty = !plat::is_root();
      return (plat::is_root() ? "" : "sudo ") + std::string("apt-get install -y --no-install-recommends ") + tool.spec;
    }
    if (plat::find_in_path("pacman")) {
      std::string spec = resolve_pkg_name(tool, "pacman");
      if (!is_safe_pkg_spec(spec)) return "";
      if (needs_tty) *needs_tty = !plat::is_root();
      if (plat::find_in_path("yay")) {
        return "pacman -Si " + spec + " >/dev/null 2>&1 && " +
               (plat::is_root() ? "" : "sudo ") + "pacman -S --needed " + spec +
               " || yay -S --needed " + spec;
      }
      if (plat::find_in_path("paru")) {
        return "pacman -Si " + spec + " >/dev/null 2>&1 && " +
               (plat::is_root() ? "" : "sudo ") + "pacman -S --needed " + spec +
               " || paru -S --needed " + spec;
      }
      return (plat::is_root() ? "" : "sudo ") + std::string("pacman -S --needed ") + spec;
    }
    if (plat::find_in_path("dnf")) {
      std::string spec = resolve_pkg_name(tool, "dnf");
      if (!is_safe_pkg_spec(spec)) return "";
      if (needs_tty) *needs_tty = !plat::is_root();
      return (plat::is_root() ? "" : "sudo ") + std::string("dnf install -y ") + spec;
    }
    if (plat::find_in_path("brew")) {
      std::string spec = resolve_pkg_name(tool, "brew");
      return is_safe_pkg_spec(spec) ? ("brew install " + spec) : "";
    }
    return "";
  }
  if (tool.kind == "go") {
    if (!is_safe_pkg_spec(tool.spec)) return "";
    if (find_tool_bin("go")) return "GOBIN=\"$HOME/.local/bin\" go install " + tool.spec;
    std::string hint = toolchain_install_hint("go");
    if (!hint.empty()) {
      if (needs_tty) *needs_tty = (hint.find("sudo ") == 0);
      return hint + " && GOBIN=\"$HOME/.local/bin\" go install " + tool.spec;
    }
    return "";
  }
  if (tool.kind == "pipx") {
    if (!is_safe_pkg_spec(tool.spec)) return "";
    if (find_tool_bin("pipx")) return "pipx install --force " + tool.spec;
    return "";  // Automated isolated venv fallback runs non-interactively without sudo.
  }
  if (tool.kind == "cargo") {
    if (!is_safe_pkg_spec(tool.spec)) return "";
    if (find_tool_bin("cargo")) return "cargo install " + tool.spec;
    std::string hint = toolchain_install_hint("cargo");
    if (!hint.empty()) {
      if (needs_tty) *needs_tty = (hint.find("sudo ") == 0);
      return hint + " && cargo install " + tool.spec;
    }
    return "";
  }
  if (tool.kind == "git") {
    if (!is_safe_git_url(tool.spec)) return "";
    return "git clone --depth 1 " + tool.spec + " \"$HOME/.local/share/kalideck/tools/" + tool.id + "\"";
  }
  return "";
}

int ToolCatalog::install_tools(const std::vector<std::string>& ids,
                               std::function<void(const std::string&)> on_chunk,
                               std::function<bool()> is_aborted) {
  std::vector<ToolEntry> valid;
  for (const auto& id : ids) {
    if (!is_valid_tool_id(id)) continue;
    if (const ToolEntry* t = find(id)) valid.push_back(*t);
  }
  if (valid.empty()) {
    if (on_chunk) on_chunk("[deck] no valid tool IDs provided\n");
    return 2;
  }

  std::string mode = (cfg_.mode == "docker") ? "docker"
                     : (cfg_.mode == "native") ? "native"
                     : (docker_.container_running() ? "docker" : "native");
  if (mode == "docker") {
    std::vector<std::string> cmd = {"kalitools", "install"};
    std::string summary;
    for (const auto& t : valid) {
      cmd.push_back(t.id);
      if (!summary.empty()) summary += ", ";
      summary += t.id;
    }
    if (on_chunk) on_chunk("[deck] docker install: " + summary + "\n");
    auto r = docker_.exec_run(cmd, "", "", {}, false, 140, 40, 30 * 60 * 1000, on_chunk, is_aborted);
    probe_status(true);
    return r.exit_code;
  }

  int overall = 0;
  for (const auto& t : valid) {
    if (is_aborted && is_aborted()) return 130;
    if (is_installed_native(t)) {
      if (on_chunk) on_chunk("[=] " + t.name + " already installed\n");
      continue;
    }
    auto argv = build_native_install_argv(t);
    if (argv.empty() && t.kind == "pipx" && is_safe_pkg_spec(t.spec)) {
      if (auto py = find_tool_bin("python3")) {
        fs::path home = plat::home_dir();
        fs::path venv_dir = home / ".local" / "share" / "kalideck" / "venvs" / t.id;
        fs::path local_bin = home / ".local" / "bin";
        std::error_code ec;
        fs::create_directories(venv_dir.parent_path(), ec);
        fs::create_directories(local_bin, ec);
        if (on_chunk) {
          on_chunk("[*] pipx not found; installing " + t.name + " into isolated venv " + venv_dir.string() + "\n");
        }
        auto vr = plat::run_process({py->string(), "-m", "venv", venv_dir.string()},
                                    120000, std::nullopt, {}, on_chunk, is_aborted);
        if (vr.exit_code != 0) {
          if (on_chunk) on_chunk("[x] failed to create venv for " + t.name + "\n");
          overall = 1;
          continue;
        }
        fs::path venv_pip = venv_dir / "bin" / "pip";
        auto ir = plat::run_process({venv_pip.string(), "install", "--upgrade", t.spec},
                                    15 * 60 * 1000, std::nullopt, {}, on_chunk, is_aborted);
        if (ir.exit_code != 0) {
          if (on_chunk) on_chunk("[x] pip install failed for " + t.name + " (exit " + std::to_string(ir.exit_code) + ")\n");
          overall = 1;
          continue;
        }
        if (!t.bin.empty()) {
          fs::path src_bin = venv_dir / "bin" / t.bin;
          fs::path dst_bin = local_bin / t.bin;
          if (plat::file_exists(src_bin)) {
            fs::remove(dst_bin, ec);
            fs::create_symlink(src_bin, dst_bin, ec);
            if (on_chunk) {
              if (!ec) on_chunk("[ok] linked " + dst_bin.string() + " -> " + src_bin.string() + "\n");
              else on_chunk("[!] installed in venv, but could not symlink " + dst_bin.string() + "\n");
            }
          }
        }
        if (on_chunk) on_chunk("[ok] " + t.name + " installed via isolated python venv\n");
        continue;
      }
    }
    if (argv.empty()) {
      if (on_chunk) {
        std::string hint = toolchain_install_hint(t.kind);
        if (t.kind == "script") {
          on_chunk("[!] " + t.name + " uses a container build script.\n"
                   "    Start the kali-lab Docker container, or install the upstream release manually.\n");
        } else if (!hint.empty()) {
          on_chunk("[!] " + t.name + " requires the `" + t.kind + "` toolchain, which is not installed yet.\n"
                   "    Install it once in §02 Terminal:\n"
                   "      " + hint + "\n"
                   "    Then click Install again.\n");
          if (t.kind == "go") {
            on_chunk("    (Or directly after installing Go: GOBIN=\"$HOME/.local/bin\" go install " + t.spec + ")\n");
          }
        } else {
          on_chunk("[!] " + t.name + " (" + t.kind + "): missing prerequisite on " +
                   plat::os_name() + ". Start kali-lab container or install manually:\n    " + t.spec + "\n");
        }
      }
      overall = 1;
      continue;
    }
    std::vector<std::pair<std::string, std::string>> env;
    if (t.kind == "go") {
      fs::path local_bin = plat::home_dir() / ".local" / "bin";
      std::error_code ec;
      fs::create_directories(local_bin, ec);
      env.push_back({"GOBIN", local_bin.string()});
    }
    if (t.kind == "apt" && plat::find_in_path("pacman")) {
      std::string spec = resolve_pkg_name(t, "pacman");
      if (is_safe_pkg_spec(spec)) {
        auto chk = plat::run_process({"pacman", "-Si", spec}, 5000, std::nullopt, {}, nullptr, is_aborted, 4096);
        if (chk.exit_code != 0) {
          std::string aur = plat::find_in_path("yay") ? "yay"
                            : (plat::find_in_path("paru") ? "paru" : "");
          if (on_chunk) {
            on_chunk("[!] '" + spec + "' is not in official pacman repos.\n");
            if (!aur.empty()) {
              on_chunk("    Install interactively via AUR in §02 Terminal:\n      " + aur + " -S --needed " + spec + "\n");
            } else {
              on_chunk("    Install an AUR helper (yay/paru) or start the kali-lab container.\n");
            }
          }
          overall = 1;
          continue;
        }
      }
    }
    if (on_chunk) {
      std::string line = "$";
      for (const auto& [k, v] : env) line += " " + k + "=" + v;
      for (const auto& a : argv) line += " " + a;
      on_chunk(line + "\n");
    }
    auto r = plat::run_process(argv, 15 * 60 * 1000, std::nullopt, env, on_chunk, is_aborted);
    if (r.exit_code != 0) {
      if (on_chunk) {
        on_chunk("[x] " + t.name + " exited with code " + std::to_string(r.exit_code) + "\n");
        if (!argv.empty() && argv[0] == "sudo" &&
            (r.output.find("password is required") != std::string::npos ||
             r.output.find("a password") != std::string::npos)) {
          std::string icmd = native_install_command(t);
          on_chunk("[i] Sudo requires a password. Run this interactively in §02 Terminal:\n      " +
                   (icmd.empty() ? strip_sudo_n(argv) : icmd) + "\n");
        }
      }
      overall = 1;
    } else {
      if (on_chunk) on_chunk("[ok] " + t.name + " installed\n");
    }
  }
  probe_status(true);
  return overall;
}

}  // namespace kalideck
