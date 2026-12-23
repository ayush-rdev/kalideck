#pragma once

#include "config.hpp"
#include "json.hpp"

#include <string>

namespace kalideck {

class LlmManager {
 public:
  explicit LlmManager(const Config& cfg);

  Json status() const;
  Json read_doc(const std::string& name) const;
  Json chat(const std::string& provider, const std::string& model,
            const std::string& prompt, const std::string& system_prompt) const;

 private:
  const Config& cfg_;
};

}  // namespace kalideck
