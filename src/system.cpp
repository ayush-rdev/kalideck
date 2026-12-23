#include "system.hpp"
#include "http.hpp"
#include "platform.hpp"

#include <algorithm>
#include <cmath>
#include <future>
#include <sstream>

#ifdef _WIN32
  #include <windows.h>
#else
  #include <sys/statvfs.h>
#endif

namespace kalideck {

SystemMonitor::SystemMonitor(const Config& cfg, const docker::Client& docker)
    : cfg_(cfg), docker_(docker) {
  // Seed initial CPU and network baselines so the first snapshot isn't 0%/0 B/s.
  read_cpu();
  read_net();
}

Json SystemMonitor::read_cpu() {
  std::lock_guard<std::mutex> lk(mu_);
  Json out = Json::object();
  out["cores"] = plat::cpu_cores();
  Json load_arr = Json::array();

#ifdef _WIN32
  FILETIME idle_t{}, kernel_t{}, user_t{};
  if (GetSystemTimes(&idle_t, &kernel_t, &user_t)) {
    auto to64 = [](FILETIME ft) {
      return (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    };
    CpuCoreTimes cur{to64(idle_t), to64(kernel_t) + to64(user_t)};
    std::int64_t now = plat::steady_ms();
    if (!has_prev_cpu_ || now - prev_cpu_ms_ > 400) {
      if (has_prev_cpu_ && cur.total > prev_agg_.total) {
        std::uint64_t dt = cur.total - prev_agg_.total;
        std::uint64_t di = cur.idle - prev_agg_.idle;
        last_cpu_pct_ = static_cast<int>(std::clamp(100.0 * (1.0 - double(di) / double(dt)), 0.0, 100.0));
      }
      prev_agg_ = cur;
      prev_cpu_ms_ = now;
      has_prev_cpu_ = true;
    }
  }
  load_arr.push_back(0.0);
  load_arr.push_back(0.0);
  load_arr.push_back(0.0);
#else
  // Linux & Termux: /proc/stat (may be denied on modern Android SELinux -> graceful 0 fallback)
  if (auto raw = plat::read_text_file("/proc/stat", 65536)) {
    CpuCoreTimes agg;
    std::vector<CpuCoreTimes> cores;
    bool got_agg = false;
    for (const auto& line : plat::split(*raw, '\n')) {
      if (!plat::starts_with(line, "cpu")) continue;
      std::istringstream iss(line);
      std::string label;
      iss >> label;
      std::uint64_t vals[10]{};
      int count = 0;
      while (count < 10 && (iss >> vals[count])) ++count;
      if (count < 4) continue;
      std::uint64_t idle = vals[3] + vals[4];
      std::uint64_t total = 0;
      for (int i = 0; i < count; ++i) total += vals[i];
      if (label == "cpu") {
        agg = {idle, total};
        got_agg = true;
      } else if (label.size() > 3 && std::isdigit(static_cast<unsigned char>(label[3]))) {
        cores.push_back({idle, total});
      }
    }
    if (got_agg) {
      std::int64_t now = plat::steady_ms();
      if (!has_prev_cpu_ || now - prev_cpu_ms_ > 400) {
        if (has_prev_cpu_ && agg.total > prev_agg_.total) {
          std::uint64_t dt = agg.total - prev_agg_.total;
          std::uint64_t di = agg.idle - prev_agg_.idle;
          last_cpu_pct_ = static_cast<int>(std::clamp(std::lround(100.0 * (1.0 - double(di) / double(dt))), 0L, 100L));
          last_per_core_.clear();
          last_per_core_.reserve(cores.size());
          for (std::size_t i = 0; i < cores.size(); ++i) {
            CpuCoreTimes p = i < prev_cores_.size() ? prev_cores_[i] : cores[i];
            std::uint64_t ct = cores[i].total > p.total ? cores[i].total - p.total : 0;
            std::uint64_t ci = cores[i].idle > p.idle ? cores[i].idle - p.idle : 0;
            int pct = ct > 0 ? static_cast<int>(std::clamp(std::lround(100.0 * (1.0 - double(ci) / double(ct))), 0L, 100L)) : 0;
            last_per_core_.push_back(pct);
          }
        }
        prev_agg_ = agg;
        prev_cores_ = std::move(cores);
        prev_cpu_ms_ = now;
        has_prev_cpu_ = true;
      }
    }
  }
  double l1 = 0, l5 = 0, l15 = 0;
  if (auto la = plat::read_text_file("/proc/loadavg", 256)) {
    std::istringstream iss(*la);
    iss >> l1 >> l5 >> l15;
  }
  load_arr.push_back(l1);
  load_arr.push_back(l5);
  load_arr.push_back(l15);
#endif

  out["pct"] = last_cpu_pct_;
  Json pc = Json::array();
  for (int v : last_per_core_) pc.push_back(v);
  out["perCore"] = std::move(pc);
  out["load"] = std::move(load_arr);
  return out;
}

Json SystemMonitor::read_mem() const {
  Json out = Json::object();
  std::uint64_t total = 0, free_b = 0, avail = 0, buffers = 0, cached = 0;
  std::uint64_t swap_total = 0, swap_free = 0;

#ifdef _WIN32
  MEMORYSTATUSEX ms{};
  ms.dwLength = sizeof(ms);
  if (GlobalMemoryStatusEx(&ms)) {
    total = ms.ullTotalPhys;
    avail = ms.ullAvailPhys;
    free_b = ms.ullAvailPhys;
    swap_total = ms.ullTotalPageFile > ms.ullTotalPhys ? ms.ullTotalPageFile - ms.ullTotalPhys : 0;
    swap_free = ms.ullAvailPageFile > ms.ullAvailPhys ? ms.ullAvailPageFile - ms.ullAvailPhys : 0;
  }
#else
  if (auto raw = plat::read_text_file("/proc/meminfo", 32768)) {
    for (const auto& line : plat::split(*raw, '\n')) {
      std::istringstream iss(line);
      std::string key;
      std::uint64_t val = 0;
      if (!(iss >> key >> val)) continue;
      std::uint64_t bytes = val * 1024;
      if (key == "MemTotal:") total = bytes;
      else if (key == "MemFree:") free_b = bytes;
      else if (key == "MemAvailable:") avail = bytes;
      else if (key == "Buffers:") buffers = bytes;
      else if (key == "Cached:") cached = bytes;
      else if (key == "SwapTotal:") swap_total = bytes;
      else if (key == "SwapFree:") swap_free = bytes;
    }
  }
  if (avail == 0) avail = free_b + buffers + cached;
#endif

  out["total"] = static_cast<std::int64_t>(total);
  out["free"] = static_cast<std::int64_t>(free_b);
  out["available"] = static_cast<std::int64_t>(avail);
  out["buffers"] = static_cast<std::int64_t>(buffers);
  out["cached"] = static_cast<std::int64_t>(cached);
  out["swapTotal"] = static_cast<std::int64_t>(swap_total);
  out["swapFree"] = static_cast<std::int64_t>(swap_free);
  return out;
}

Json SystemMonitor::read_disks() const {
  Json arr = Json::array();
#ifdef _WIN32
  ULARGE_INTEGER avail{}, total{}, free_b{};
  if (GetDiskFreeSpaceExA("C:\\", &avail, &total, &free_b) && total.QuadPart > 0) {
    std::uint64_t used = total.QuadPart - free_b.QuadPart;
    Json d = Json::object();
    d["path"] = "C:\\";
    d["total"] = static_cast<std::int64_t>(total.QuadPart);
    d["used"] = static_cast<std::int64_t>(used);
    d["avail"] = static_cast<std::int64_t>(avail.QuadPart);
    d["pct"] = static_cast<int>(std::lround(100.0 * double(used) / double(total.QuadPart)));
    arr.push_back(std::move(d));
  }
#else
  std::vector<std::string> paths;
  if (plat::is_termux()) {
    paths.push_back(plat::get_env_or("HOME", "/data/data/com.termux/files/home"));
  } else {
    paths.push_back("/");
    std::string home = plat::home_dir().string();
    if (!home.empty() && home != "/") paths.push_back(home);
  }
  std::uint64_t seen_fsid = 0;
  for (const auto& p : paths) {
    struct statvfs st{};
    if (::statvfs(p.c_str(), &st) != 0 || st.f_blocks == 0) continue;
    // Deduplicate identical mount points (e.g. / and /home on same btrfs/ext4 volume).
    if (seen_fsid != 0 && static_cast<std::uint64_t>(st.f_fsid) == seen_fsid && p != "/") continue;
    seen_fsid = static_cast<std::uint64_t>(st.f_fsid);
    std::uint64_t bsize = st.f_frsize > 0 ? st.f_frsize : st.f_bsize;
    std::uint64_t total = static_cast<std::uint64_t>(st.f_blocks) * bsize;
    std::uint64_t free_b = static_cast<std::uint64_t>(st.f_bfree) * bsize;
    std::uint64_t avail = static_cast<std::uint64_t>(st.f_bavail) * bsize;
    std::uint64_t used = total > free_b ? total - free_b : 0;
    Json d = Json::object();
    d["path"] = p;
    d["total"] = static_cast<std::int64_t>(total);
    d["used"] = static_cast<std::int64_t>(used);
    d["avail"] = static_cast<std::int64_t>(avail);
    d["pct"] = total > 0 ? static_cast<int>(std::lround(100.0 * double(used) / double(total))) : 0;
    arr.push_back(std::move(d));
  }
#endif
  return arr;
}

Json SystemMonitor::read_net() {
  std::lock_guard<std::mutex> lk(mu_);
  std::uint64_t rx = 0, tx = 0;
#ifndef _WIN32
  if (auto raw = plat::read_text_file("/proc/net/dev", 65536)) {
    auto lines = plat::split(*raw, '\n');
    for (std::size_t i = 2; i < lines.size(); ++i) {
      auto colon = lines[i].find(':');
      if (colon == std::string::npos) continue;
      std::string iface = plat::trim(lines[i].substr(0, colon));
      if (iface == "lo" || plat::starts_with(iface, "veth") || plat::starts_with(iface, "br-"))
        continue;
      std::istringstream iss(lines[i].substr(colon + 1));
      std::uint64_t f[16]{};
      int n = 0;
      while (n < 16 && (iss >> f[n])) ++n;
      if (n >= 9) {
        rx += f[0];
        tx += f[8];
      }
    }
  }
#endif
  std::int64_t now = plat::steady_ms();
  if (!has_prev_net_ || now - prev_net_ms_ > 800) {
    if (has_prev_net_ && now > prev_net_ms_) {
      double dt = double(now - prev_net_ms_) / 1000.0;
      std::int64_t drx = rx >= prev_rx_ ? static_cast<std::int64_t>(rx - prev_rx_) : 0;
      std::int64_t dtx = tx >= prev_tx_ ? static_cast<std::int64_t>(tx - prev_tx_) : 0;
      last_rx_rate_ = static_cast<std::int64_t>(double(drx) / dt);
      last_tx_rate_ = static_cast<std::int64_t>(double(dtx) / dt);
    }
    prev_rx_ = rx;
    prev_tx_ = tx;
    prev_net_ms_ = now;
    has_prev_net_ = true;
  }
  Json out = Json::object();
  out["rx"] = static_cast<std::int64_t>(rx);
  out["tx"] = static_cast<std::int64_t>(tx);
  out["rxRate"] = last_rx_rate_;
  out["txRate"] = last_tx_rate_;
  return out;
}

Json SystemMonitor::docker_summary() {
  std::int64_t now = plat::steady_ms();
  {
    std::lock_guard<std::mutex> lk(mu_);
    if (!docker_cache_.is_null() && now - docker_cache_ms_ < 5000) return docker_cache_;
  }
  Json out = Json::object();
  if (!docker_.socket_available()) {
    out["available"] = false;
    out["total"] = 0;
    out["running"] = 0;
    out["stopped"] = 0;
    out["unhealthy"] = 0;
  } else {
    auto list = docker_.containers(true);
    int running = 0, unhealthy = 0;
    for (const auto& c : list.as_array()) {
      if (c.at("State").as_string() == "running") ++running;
      if (c.at("Status").as_string().find("(unhealthy)") != std::string::npos) ++unhealthy;
    }
    int total = static_cast<int>(list.as_array().size());
    out["available"] = true;
    out["total"] = total;
    out["running"] = running;
    out["stopped"] = total - running;
    out["unhealthy"] = unhealthy;
  }
  std::lock_guard<std::mutex> lk(mu_);
  docker_cache_ = out;
  docker_cache_ms_ = now;
  return out;
}

Json SystemMonitor::service_health(bool refresh) {
  std::int64_t now = plat::steady_ms();
  {
    std::lock_guard<std::mutex> lk(mu_);
    if (!refresh && svc_cache_ms_ > 0 && now - svc_cache_ms_ < 12000) return svc_cache_;
  }
  std::vector<std::future<std::pair<std::string, Json>>> futs;
  for (const auto& s : cfg_.services) {
    futs.push_back(std::async(std::launch::async, [s]() {
      Json st = Json::object();
      if (s.self) {
        st["up"] = true;
        st["ms"] = 0;
        st["code"] = 200;
      } else {
        std::int64_t t0 = plat::steady_ms();
        bool up = http::tcp_probe("127.0.0.1", s.port, 350);
        st["up"] = up;
        st["ms"] = up ? Json(static_cast<std::int64_t>(plat::steady_ms() - t0)) : Json(nullptr);
        st["code"] = Json(nullptr);
      }
      return std::make_pair(s.id, std::move(st));
    }));
  }
  Json map = Json::object();
  for (auto& f : futs) {
    auto [id, st] = f.get();
    map[id] = std::move(st);
  }
  std::lock_guard<std::mutex> lk(mu_);
  svc_cache_ = map;
  svc_cache_ms_ = now;
  return map;
}

Json SystemMonitor::snapshot(bool refresh_services, const std::string& active_mode) {
  Json services = service_health(refresh_services);
  Json info = Json::array();
  for (const auto& s : cfg_.services) {
    // Keep self + any configured service that is currently up (avoids clutter from unused optional stacks).
    bool up = services.at(s.id).at("up").as_bool(false);
    if (!s.self && s.optional && !up) continue;
    Json item = Json::object();
    item["id"] = s.id;
    item["name"] = s.name;
    item["port"] = s.port;
    item["self"] = s.self;
    item["up"] = up;
    info.push_back(std::move(item));
  }

  Json host = Json::object();
  host["hostname"] = plat::hostname();
  host["kernel"] = plat::kernel_release();
  host["arch"] = plat::arch_name();
  host["os"] = plat::os_name();
  host["termux"] = plat::is_termux();
  host["wsl"] = plat::is_wsl();
  host["mode"] = active_mode;
  host["container"] = cfg_.container;
  host["uptime"] = plat::uptime_seconds();
  host["user"] = plat::current_user();

  Json out = Json::object();
  out["ts"] = plat::unix_ms();
  out["host"] = std::move(host);
  out["cpu"] = read_cpu();
  out["mem"] = read_mem();
  out["disks"] = read_disks();
  out["net"] = read_net();
  out["docker"] = docker_summary();
  out["services"] = std::move(services);
  out["servicesInfo"] = std::move(info);
  return out;
}

}  // namespace kalideck
