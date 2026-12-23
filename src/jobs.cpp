#include "jobs.hpp"
#include "crypto.hpp"
#include "platform.hpp"

#include <algorithm>
#include <thread>

namespace kalideck {

namespace {
constexpr std::size_t kMaxLinesPerJob = 4000;
}  // namespace

void Job::add_abort(std::function<void()> fn) {
  bool already = false;
  {
    std::lock_guard<std::mutex> lk(mu);
    if (aborted.load()) already = true;
    else abort_fns.push_back(std::move(fn));
  }
  if (already) {
    try {
      fn();
    } catch (...) {}
  }
}

void Job::emit(const std::string& chunk) {
  if (chunk.empty()) return;
  std::vector<std::string> pushed;
  std::vector<std::shared_ptr<http::WebSocket>> targets;
  {
    std::lock_guard<std::mutex> lk(mu);
    auto parts = plat::split(chunk, '\n');
    if (!tail.empty()) {
      parts[0] = tail + parts[0];
      tail.clear();
    }
    bool ends_nl = (!chunk.empty() && chunk.back() == '\n');
    std::string last = parts.back();
    parts.pop_back();
    if (!ends_nl) {
      tail = std::move(last);
      if (parts.empty()) return;
    }
    for (auto& ln : parts) {
      // Strip trailing \r so xterm renders cleanly without extra blank resets
      if (!ln.empty() && ln.back() == '\r') ln.pop_back();
      lines.push_back(ln);
      pushed.push_back(std::move(ln));
    }
    if (lines.size() > kMaxLinesPerJob) {
      std::size_t cut = lines.size() - kMaxLinesPerJob;
      lines.erase(lines.begin(), lines.begin() + static_cast<std::ptrdiff_t>(cut));
      truncated += cut;
    }
    targets.assign(subs.begin(), subs.end());
  }
  if (pushed.empty() || targets.empty()) return;
  Json msg = Json::object();
  msg["t"] = "line";
  Json arr = Json::array();
  for (const auto& l : pushed) arr.push_back(l);
  msg["lines"] = std::move(arr);
  std::string raw = msg.dump();
  for (auto& ws : targets) {
    ws->send_text(raw);
  }
}

void Job::finish(const std::string& status_s, int code) {
  if (!tail.empty()) emit(tail + "\n");
  std::vector<std::shared_ptr<http::WebSocket>> targets;
  {
    std::lock_guard<std::mutex> lk(mu);
    status = status_s;
    exit_code = code;
    has_exit_code = true;
    ended_ms = plat::unix_ms();
    abort_fns.clear();
    targets.assign(subs.begin(), subs.end());
  }
  Json msg = Json::object();
  msg["t"] = "status";
  msg["status"] = status_s;
  msg["exitCode"] = code;
  std::string raw = msg.dump();
  for (auto& ws : targets) ws->send_text(raw);
}

void Job::abort() {
  std::vector<std::function<void()>> fns;
  {
    std::lock_guard<std::mutex> lk(mu);
    if (status != "running" || aborted.exchange(true)) return;
    fns.swap(abort_fns);
  }
  for (auto& fn : fns) {
    try {
      fn();
    } catch (...) {}
  }
}

Json Job::to_json(bool include_lines) const {
  std::lock_guard<std::mutex> lk(const_cast<std::mutex&>(mu));
  Json j = Json::object();
  j["id"] = id;
  j["kind"] = kind;
  j["title"] = title;
  j["status"] = status;
  j["exitCode"] = has_exit_code ? Json(exit_code) : Json(nullptr);
  j["createdAt"] = created_ms;
  j["truncated"] = static_cast<std::int64_t>(truncated);
  if (include_lines) {
    Json arr = Json::array();
    for (const auto& l : lines) arr.push_back(l);
    j["lines"] = std::move(arr);
  }
  return j;
}

std::shared_ptr<Job> JobManager::create(const std::string& kind, const std::string& title,
                                        bool follow, Runner runner) {
  auto job = std::make_shared<Job>();
  job->id = crypto::random_hex(8);
  job->kind = kind;
  job->title = title;
  job->follow = follow;
  job->created_ms = plat::unix_ms();
  {
    std::lock_guard<std::mutex> lk(mu_);
    jobs_[job->id] = job;
  }

  std::thread([this, job, runner = std::move(runner)]() {
    try {
      int code = runner(job);
      if (job->aborted.load()) job->finish("aborted", code == 0 ? 130 : code);
      else job->finish("done", code);
    } catch (const std::exception& e) {
      job->emit(std::string("\n[deck] job failed: ") + e.what() + "\n");
      job->finish("error", 1);
    } catch (...) {
      job->emit("\n[deck] job failed: unknown error\n");
      job->finish("error", 1);
    }
    std::lock_guard<std::mutex> lk(mu_);
    trim_locked();
  }).detach();

  return job;
}

std::shared_ptr<Job> JobManager::get(const std::string& id) const {
  std::lock_guard<std::mutex> lk(mu_);
  auto it = jobs_.find(id);
  return it == jobs_.end() ? nullptr : it->second;
}

bool JobManager::abort(const std::string& id) {
  auto job = get(id);
  if (!job) return false;
  job->abort();
  return true;
}

void JobManager::abort_all() {
  std::vector<std::shared_ptr<Job>> active;
  {
    std::lock_guard<std::mutex> lk(mu_);
    for (auto& [_, j] : jobs_) active.push_back(j);
  }
  for (auto& j : active) j->abort();
}

void JobManager::trim_locked() {
  if (jobs_.size() <= kMaxJobs) return;
  std::vector<std::shared_ptr<Job>> done;
  for (auto& [_, j] : jobs_) {
    std::lock_guard<std::mutex> jl(j->mu);
    if (j->status != "running" && j->subs.empty()) done.push_back(j);
  }
  std::sort(done.begin(), done.end(),
            [](const auto& a, const auto& b) { return a->created_ms < b->created_ms; });
  for (auto& victim : done) {
    if (jobs_.size() <= kMaxJobs) break;
    jobs_.erase(victim->id);
  }
}

void JobManager::attach_ws(std::shared_ptr<Job> job, std::shared_ptr<http::WebSocket> ws) {
  {
    std::lock_guard<std::mutex> lk(job->mu);
    job->subs.insert(ws);
    Json open = Json::object();
    open["t"] = "open";
    Json meta = Json::object();
    meta["id"] = job->id;
    meta["kind"] = job->kind;
    meta["title"] = job->title;
    meta["status"] = job->status;
    meta["createdAt"] = job->created_ms;
    meta["truncated"] = static_cast<std::int64_t>(job->truncated);
    open["job"] = std::move(meta);
    ws->send_text(open.dump());

    if (!job->lines.empty()) {
      Json replay = Json::object();
      replay["t"] = "line";
      Json arr = Json::array();
      for (const auto& l : job->lines) arr.push_back(l);
      replay["lines"] = std::move(arr);
      ws->send_text(replay.dump());
    }
    Json st = Json::object();
    st["t"] = "status";
    st["status"] = job->status;
    st["exitCode"] = job->has_exit_code ? Json(job->exit_code) : Json(nullptr);
    ws->send_text(st.dump());
  }

  std::string msg;
  bool is_bin = false;
  while (ws->read_message(msg, is_bin)) {
    if (!is_bin) {
      Json j;
      if (Json::parse(msg, j) && j.at("t").as_string() == "abort") {
        job->abort();
      }
    }
  }

  bool kill_follow = false;
  {
    std::lock_guard<std::mutex> lk(job->mu);
    job->subs.erase(ws);
    if (job->follow && job->subs.empty()) kill_follow = true;
  }
  if (kill_follow) job->abort();
}

}  // namespace kalideck
