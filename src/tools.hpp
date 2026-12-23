#pragma once

#include "config.hpp"
#include "docker.hpp"
#include "json.hpp"

#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace kalideck {

struct ToolEntry {
  std::string id;
  std::string name;
  std::string cat;
  std::string bin;
  std::string desc;
  std::string kind;
  std::string spec;
  std::string dest;
  std::map<std::string, std::string> pkg_map;  // pacman, dnf, termux, brew
  std::vector<std::string> detect_paths;
  Json raw;
};

struct CategoryEntry {
  std::string id;
  std::string name;
};

class ToolCatalog {
 public:
  ToolCatalog(const Config& cfg, const docker::Client& docker);

  bool load(std::string* err = nullptr);
  const std::vector<ToolEntry>& tools() const { return tools_; }
  const std::vector<CategoryEntry>& categories() const { return categories_; }
  const ToolEntry* find(const std::string& id) const;

  // Detects installed status across all catalog tools (fast native PATH scan or container probe).
  std::map<std::string, bool> probe_status(bool refresh = false, std::string* err_out = nullptr);
  Json catalog_with_status(bool refresh = false);
  Json tool_info(const std::string& id, bool refresh = false);

  // Live parallel smoke-test verifying installed binaries actually execute cleanly.
  Json smoke_test(bool refresh = false);
  Json cached_smoke() const;

  // Builds safe argv command for native installation (no shell injection).
  std::vector<std::string> build_native_install_argv(const ToolEntry& tool) const;
  // Human-readable shell command for interactive Terminal fallback (with needs_tty flag).
  std::string native_install_command(const ToolEntry& tool, bool* needs_tty = nullptr) const;

  // Installs validated tool IDs in docker or native mode.
  int install_tools(const std::vector<std::string>& ids,
                    std::function<void(const std::string&)> on_chunk,
                    std::function<bool()> is_aborted);

  bool is_installed_native(const ToolEntry& t) const;
  std::string version_native(const ToolEntry& t, bool* exec_ok = nullptr) const;
  std::string resolve_pkg_name(const ToolEntry& tool, const std::string& manager) const;

  // Validates a tool ID allowlist (alnum, '-', '_', '.').
  static bool is_valid_tool_id(std::string_view s);
  // Validates a package spec for apt/pip/go/cargo/gem/pkg/pacman/dnf/brew.
  static bool is_safe_pkg_spec(std::string_view s);
  // Validates HTTPS git repo URL for safe native git clone.
  static bool is_safe_git_url(std::string_view s);
  // Validates loot filename (no slashes, no '..', safe ASCII).
  static bool is_safe_loot_name(std::string_view s);

 private:
  const Config& cfg_;
  const docker::Client& docker_;
  mutable std::mutex mu_;
  bool loaded_ = false;
  std::vector<CategoryEntry> categories_;
  std::vector<ToolEntry> tools_;
  std::int64_t status_ts_ms_ = 0;
  std::map<std::string, bool> status_cache_;
  std::string status_mode_;
  Json smoke_cache_;
};

}  // namespace kalideck
