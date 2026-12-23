#pragma once

#include "http.hpp"
#include "json.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace kalideck {

struct Job {
  std::string id;
  std::string kind;
  std::string title;
  bool follow = false;
  std::string status = "running";  // running | done | aborted | error
  int exit_code = 0;
  bool has_exit_code = false;
  std::vector<std::string> lines;
  std::string tail;
  std::size_t truncated = 0;
  std::int64_t created_ms = 0;
  std::int64_t ended_ms = 0;
  std::atomic<bool> aborted{false};

  std::mutex mu;
  std::unordered_set<std::shared_ptr<http::WebSocket>> subs;
  std::vector<std::function<void()>> abort_fns;

  void add_abort(std::function<void()> fn);
  void emit(const std::string& chunk);
  void finish(const std::string& status_s, int code);
  void abort();
  Json to_json(bool include_lines) const;
};

class JobManager {
 public:
  using Runner = std::function<int(std::shared_ptr<Job>)>;

  std::shared_ptr<Job> create(const std::string& kind, const std::string& title, bool follow, Runner runner);
  std::shared_ptr<Job> get(const std::string& id) const;
  void attach_ws(std::shared_ptr<Job> job, std::shared_ptr<http::WebSocket> ws);
  bool abort(const std::string& id);
  void abort_all();

 private:
  static constexpr std::size_t kMaxJobs = 60;
  void trim_locked();

  mutable std::mutex mu_;
  std::unordered_map<std::string, std::shared_ptr<Job>> jobs_;
};

}  // namespace kalideck
