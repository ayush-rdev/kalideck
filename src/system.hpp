#pragma once

#include "config.hpp"
#include "docker.hpp"
#include "json.hpp"

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace kalideck {

struct CpuCoreTimes {
  std::uint64_t idle = 0;
  std::uint64_t total = 0;
};

class SystemMonitor {
 public:
  SystemMonitor(const Config& cfg, const docker::Client& docker);

  Json snapshot(bool refresh_services = false, const std::string& active_mode = "native");
  Json service_health(bool refresh = false);

 private:
  Json read_cpu();
  Json read_mem() const;
  Json read_disks() const;
  Json read_net();
  Json docker_summary();

  const Config& cfg_;
  const docker::Client& docker_;

  std::mutex mu_;
  bool has_prev_cpu_ = false;
  std::int64_t prev_cpu_ms_ = 0;
  CpuCoreTimes prev_agg_;
  std::vector<CpuCoreTimes> prev_cores_;
  int last_cpu_pct_ = 0;
  std::vector<int> last_per_core_;

  bool has_prev_net_ = false;
  std::int64_t prev_net_ms_ = 0;
  std::uint64_t prev_rx_ = 0;
  std::uint64_t prev_tx_ = 0;
  std::int64_t last_rx_rate_ = 0;
  std::int64_t last_tx_rate_ = 0;

  std::int64_t svc_cache_ms_ = 0;
  Json svc_cache_ = Json::object();
  std::int64_t docker_cache_ms_ = 0;
  Json docker_cache_;
};

}  // namespace kalideck
