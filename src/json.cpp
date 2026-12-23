#include "json.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace kalideck {

namespace {

void append_escaped(std::string& out, std::string_view s) {
  out.push_back('"');
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  out.push_back('"');
}

void dump_value(const Json& j, std::string& out, int indent, int level) {
  if (j.is_null()) {
    out += "null";
  } else if (j.is_bool()) {
    out += j.as_bool() ? "true" : "false";
  } else if (j.is_int()) {
    out += std::to_string(j.as_int());
  } else if (j.is_double()) {
    double d = j.as_double();
    if (!std::isfinite(d)) {
      out += "null";
    } else {
      char buf[64];
      std::snprintf(buf, sizeof(buf), "%.15g", d);
      out += buf;
    }
  } else if (j.is_string()) {
    append_escaped(out, j.as_string());
  } else if (j.is_array()) {
    const auto& a = j.as_array();
    if (a.empty()) {
      out += "[]";
      return;
    }
    out.push_back('[');
    for (std::size_t i = 0; i < a.size(); ++i) {
      if (i > 0) out.push_back(',');
      if (indent >= 0) {
        out.push_back('\n');
        out.append(static_cast<std::size_t>((level + 1) * indent), ' ');
      }
      dump_value(a[i], out, indent, level + 1);
    }
    if (indent >= 0) {
      out.push_back('\n');
      out.append(static_cast<std::size_t>(level * indent), ' ');
    }
    out.push_back(']');
  } else if (j.is_object()) {
    const auto& o = j.as_object();
    if (o.empty()) {
      out += "{}";
      return;
    }
    out.push_back('{');
    bool first = true;
    for (const auto& [k, v] : o) {
      if (!first) out.push_back(',');
      first = false;
      if (indent >= 0) {
        out.push_back('\n');
        out.append(static_cast<std::size_t>((level + 1) * indent), ' ');
      }
      append_escaped(out, k);
      out.push_back(':');
      if (indent >= 0) out.push_back(' ');
      dump_value(v, out, indent, level + 1);
    }
    if (indent >= 0) {
      out.push_back('\n');
      out.append(static_cast<std::size_t>(level * indent), ' ');
    }
    out.push_back('}');
  }
}

void append_utf8(std::string& out, std::uint32_t cp) {
  if (cp <= 0x7f) {
    out.push_back(static_cast<char>(cp));
  } else if (cp <= 0x7ff) {
    out.push_back(static_cast<char>(0xc0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
  } else if (cp <= 0xffff) {
    out.push_back(static_cast<char>(0xe0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
  } else {
    out.push_back(static_cast<char>(0xf0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
  }
}

class Parser {
 public:
  Parser(std::string_view s, int max_depth) : s_(s), max_depth_(max_depth) {}

  bool run(Json& out, std::string* err) {
    skip_ws();
    if (!parse_value(out, 0)) {
      if (err) *err = err_;
      return false;
    }
    skip_ws();
    if (pos_ != s_.size()) {
      if (err) *err = "trailing characters";
      return false;
    }
    return true;
  }

 private:
  std::string_view s_;
  std::size_t pos_ = 0;
  int max_depth_;
  std::string err_;

  bool fail(const std::string& msg) {
    if (err_.empty()) err_ = msg + " at offset " + std::to_string(pos_);
    return false;
  }

  void skip_ws() {
    while (pos_ < s_.size()) {
      char c = s_[pos_];
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos_;
      else break;
    }
  }

  bool consume_literal(std::string_view lit) {
    if (s_.substr(pos_, lit.size()) == lit) {
      pos_ += lit.size();
      return true;
    }
    return false;
  }

  bool parse_hex4(std::uint32_t& out) {
    if (pos_ + 4 > s_.size()) return fail("truncated unicode escape");
    out = 0;
    for (int i = 0; i < 4; ++i) {
      char c = s_[pos_++];
      out <<= 4;
      if (c >= '0' && c <= '9') out |= static_cast<std::uint32_t>(c - '0');
      else if (c >= 'a' && c <= 'f') out |= static_cast<std::uint32_t>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') out |= static_cast<std::uint32_t>(c - 'A' + 10);
      else return fail("invalid unicode escape");
    }
    return true;
  }

  bool parse_string(std::string& out) {
    if (pos_ >= s_.size() || s_[pos_] != '"') return fail("expected string");
    ++pos_;
    out.clear();
    while (pos_ < s_.size()) {
      unsigned char c = static_cast<unsigned char>(s_[pos_++]);
      if (c == '"') return true;
      if (c < 0x20) return fail("unescaped control character");
      if (c != '\\') {
        out.push_back(static_cast<char>(c));
        continue;
      }
      if (pos_ >= s_.size()) return fail("truncated escape");
      char esc = s_[pos_++];
      switch (esc) {
        case '"': out.push_back('"'); break;
        case '\\': out.push_back('\\'); break;
        case '/': out.push_back('/'); break;
        case 'b': out.push_back('\b'); break;
        case 'f': out.push_back('\f'); break;
        case 'n': out.push_back('\n'); break;
        case 'r': out.push_back('\r'); break;
        case 't': out.push_back('\t'); break;
        case 'u': {
          std::uint32_t cp = 0;
          if (!parse_hex4(cp)) return false;
          if (cp >= 0xd800 && cp <= 0xdbff) {
            if (pos_ + 2 <= s_.size() && s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
              pos_ += 2;
              std::uint32_t low = 0;
              if (!parse_hex4(low)) return false;
              if (low >= 0xdc00 && low <= 0xdfff) {
                cp = 0x10000 + (((cp - 0xd800) << 10) | (low - 0xdc00));
              }
            }
          }
          append_utf8(out, cp);
          break;
        }
        default: return fail("invalid escape sequence");
      }
    }
    return fail("unterminated string");
  }

  bool parse_number(Json& out) {
    std::size_t start = pos_;
    if (s_[pos_] == '-') ++pos_;
    if (pos_ >= s_.size()) return fail("invalid number");
    if (s_[pos_] == '0') {
      ++pos_;
    } else if (std::isdigit(static_cast<unsigned char>(s_[pos_]))) {
      while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
    } else {
      return fail("invalid number");
    }
    bool is_float = false;
    if (pos_ < s_.size() && s_[pos_] == '.') {
      is_float = true;
      ++pos_;
      if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_])))
        return fail("invalid fraction");
      while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
    }
    if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
      is_float = true;
      ++pos_;
      if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
      if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_])))
        return fail("invalid exponent");
      while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
    }
    std::string tok(s_.substr(start, pos_ - start));
    if (!is_float) {
      char* end = nullptr;
      errno = 0;
      long long v = std::strtoll(tok.c_str(), &end, 10);
      if (errno == 0 && end && *end == '\0') {
        out = Json(static_cast<std::int64_t>(v));
        return true;
      }
    }
    char* end = nullptr;
    double d = std::strtod(tok.c_str(), &end);
    if (!end || *end != '\0' || !std::isfinite(d)) return fail("number out of range");
    out = Json(d);
    return true;
  }

  bool parse_value(Json& out, int depth) {
    if (depth > max_depth_) return fail("max nesting depth exceeded");
    if (pos_ >= s_.size()) return fail("unexpected end of input");
    char c = s_[pos_];
    if (c == 'n') {
      if (!consume_literal("null")) return fail("invalid literal");
      out = Json(nullptr);
      return true;
    }
    if (c == 't') {
      if (!consume_literal("true")) return fail("invalid literal");
      out = Json(true);
      return true;
    }
    if (c == 'f') {
      if (!consume_literal("false")) return fail("invalid literal");
      out = Json(false);
      return true;
    }
    if (c == '"') {
      std::string str;
      if (!parse_string(str)) return false;
      out = Json(std::move(str));
      return true;
    }
    if (c == '[') {
      ++pos_;
      Json arr = Json::array();
      skip_ws();
      if (pos_ < s_.size() && s_[pos_] == ']') {
        ++pos_;
        out = std::move(arr);
        return true;
      }
      for (;;) {
        skip_ws();
        Json item;
        if (!parse_value(item, depth + 1)) return false;
        arr.push_back(std::move(item));
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == ',') {
          ++pos_;
          continue;
        }
        if (pos_ < s_.size() && s_[pos_] == ']') {
          ++pos_;
          out = std::move(arr);
          return true;
        }
        return fail("expected ',' or ']'");
      }
    }
    if (c == '{') {
      ++pos_;
      Json obj = Json::object();
      skip_ws();
      if (pos_ < s_.size() && s_[pos_] == '}') {
        ++pos_;
        out = std::move(obj);
        return true;
      }
      for (;;) {
        skip_ws();
        std::string key;
        if (!parse_string(key)) return false;
        skip_ws();
        if (pos_ >= s_.size() || s_[pos_] != ':') return fail("expected ':'");
        ++pos_;
        skip_ws();
        Json val;
        if (!parse_value(val, depth + 1)) return false;
        obj[key] = std::move(val);
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == ',') {
          ++pos_;
          continue;
        }
        if (pos_ < s_.size() && s_[pos_] == '}') {
          ++pos_;
          out = std::move(obj);
          return true;
        }
        return fail("expected ',' or '}'");
      }
    }
    if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
      return parse_number(out);
    }
    return fail("unexpected token");
  }
};

}  // namespace

std::string Json::dump(int indent) const {
  std::string out;
  dump_value(*this, out, indent, 0);
  return out;
}

bool Json::parse(std::string_view input, Json& out, std::string* err, int max_depth) {
  static constexpr std::size_t kMaxBytes = 8 * 1024 * 1024;
  if (input.size() > kMaxBytes) {
    if (err) *err = "JSON payload too large";
    return false;
  }
  Parser p(input, max_depth);
  return p.run(out, err);
}

}  // namespace kalideck
