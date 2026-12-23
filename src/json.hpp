#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace kalideck {

class Json {
 public:
  using Array = std::vector<Json>;
  using Object = std::map<std::string, Json>;
  using Storage = std::variant<std::nullptr_t, bool, std::int64_t, double, std::string, Array, Object>;

  Json() : v_(nullptr) {}
  Json(std::nullptr_t) : v_(nullptr) {}
  Json(bool b) : v_(b) {}
  Json(int n) : v_(static_cast<std::int64_t>(n)) {}
  Json(unsigned int n) : v_(static_cast<std::int64_t>(n)) {}
  Json(std::int64_t n) : v_(n) {}
  Json(double d) : v_(d) {}
  Json(const char* s) : v_(std::string(s ? s : "")) {}
  Json(std::string s) : v_(std::move(s)) {}
  Json(std::string_view sv) : v_(std::string(sv)) {}
  Json(Array a) : v_(std::move(a)) {}
  Json(Object o) : v_(std::move(o)) {}

  static Json object() { return Json(Object{}); }
  static Json array() { return Json(Array{}); }

  bool is_null() const { return std::holds_alternative<std::nullptr_t>(v_); }
  bool is_bool() const { return std::holds_alternative<bool>(v_); }
  bool is_int() const { return std::holds_alternative<std::int64_t>(v_); }
  bool is_double() const { return std::holds_alternative<double>(v_); }
  bool is_number() const { return is_int() || is_double(); }
  bool is_string() const { return std::holds_alternative<std::string>(v_); }
  bool is_array() const { return std::holds_alternative<Array>(v_); }
  bool is_object() const { return std::holds_alternative<Object>(v_); }

  bool as_bool(bool def = false) const { return is_bool() ? std::get<bool>(v_) : def; }
  std::int64_t as_int(std::int64_t def = 0) const {
    if (is_int()) return std::get<std::int64_t>(v_);
    if (is_double()) return static_cast<std::int64_t>(std::get<double>(v_));
    return def;
  }
  double as_double(double def = 0.0) const {
    if (is_double()) return std::get<double>(v_);
    if (is_int()) return static_cast<double>(std::get<std::int64_t>(v_));
    return def;
  }
  const std::string& as_string() const {
    static const std::string kEmpty;
    return is_string() ? std::get<std::string>(v_) : kEmpty;
  }
  std::string string_or(const std::string& def) const { return is_string() ? std::get<std::string>(v_) : def; }
  const Array& as_array() const {
    static const Array kEmpty;
    return is_array() ? std::get<Array>(v_) : kEmpty;
  }
  Array& as_array_mut() {
    if (!is_array()) v_ = Array{};
    return std::get<Array>(v_);
  }
  const Object& as_object() const {
    static const Object kEmpty;
    return is_object() ? std::get<Object>(v_) : kEmpty;
  }
  Object& as_object_mut() {
    if (!is_object()) v_ = Object{};
    return std::get<Object>(v_);
  }

  bool contains(const std::string& key) const {
    return is_object() && std::get<Object>(v_).count(key) > 0;
  }
  const Json& at(const std::string& key) const {
    static const Json kNull;
    if (!is_object()) return kNull;
    const auto& o = std::get<Object>(v_);
    auto it = o.find(key);
    return it == o.end() ? kNull : it->second;
  }
  Json& operator[](const std::string& key) {
    if (!is_object()) v_ = Object{};
    return std::get<Object>(v_)[key];
  }
  void push_back(Json item) { as_array_mut().push_back(std::move(item)); }

  std::string dump(int indent = -1) const;

  static bool parse(std::string_view input, Json& out, std::string* err = nullptr, int max_depth = 64);

 private:
  Storage v_;
};

}  // namespace kalideck
