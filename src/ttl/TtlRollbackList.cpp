// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlRollbackList.h"

#include <algorithm>
#include <cctype>
#include <cstdint>

namespace ttl {
namespace {

// Small recursive-descent reader over the manifest text; skips values it does not need.
class Reader {
 public:
  explicit Reader(const std::string& in) : in_(in) {}

  bool versions(std::vector<TtlRollbackVersion>& out) {
    if (in_.size() >= 3 && static_cast<unsigned char>(in_[0]) == 0xEF && static_cast<unsigned char>(in_[1]) == 0xBB &&
        static_cast<unsigned char>(in_[2]) == 0xBF) {
      i_ = 3;
    }
    if (!consume('{')) return false;
    if (consume('}')) return finish();
    while (true) {
      std::string key;
      if (!string(key) || !consume(':')) return false;
      if (key == "versions") {
        if (!versionArray(out)) return false;
      } else if (!skipValue(0)) {
        return false;
      }
      if (consume('}')) return finish();
      if (!consume(',')) return false;
    }
  }

 private:
  const std::string& in_;
  size_t i_ = 0;

  void ws() {
    while (i_ < in_.size() && (in_[i_] == ' ' || in_[i_] == '\t' || in_[i_] == '\n' || in_[i_] == '\r')) ++i_;
  }
  bool consume(char c) {
    ws();
    if (i_ < in_.size() && in_[i_] == c) {
      ++i_;
      return true;
    }
    return false;
  }
  bool finish() {
    ws();
    return i_ == in_.size();
  }
  bool literal(const char* word) {
    ws();
    size_t n = 0;
    while (word[n] != '\0') ++n;
    if (in_.compare(i_, n, word) != 0) return false;
    i_ += n;
    return true;
  }
  bool string(std::string& out) {
    ws();
    if (i_ >= in_.size() || in_[i_] != '"') return false;
    ++i_;
    out.clear();
    while (i_ < in_.size()) {
      const char c = in_[i_++];
      if (c == '"') return true;
      if (c != '\\') {
        out.push_back(c);
        continue;
      }
      if (i_ >= in_.size()) return false;
      const char e = in_[i_++];
      switch (e) {
        case '"':
        case '\\':
        case '/':
          out.push_back(e);
          break;
        case 'n':
          out.push_back('\n');
          break;
        case 't':
          out.push_back('\t');
          break;
        case 'r':
          out.push_back('\r');
          break;
        case 'b':
        case 'f':
          break;
        case 'u':
          if (i_ + 4 > in_.size()) return false;
          i_ += 4;  // labels and dates are ASCII; skip the code point
          out.push_back('?');
          break;
        default:
          return false;
      }
    }
    return false;
  }
  bool number(uint64_t& out) {
    ws();
    const size_t start = i_;
    out = 0;
    while (i_ < in_.size() && in_[i_] >= '0' && in_[i_] <= '9') {
      if (out > (UINT64_MAX - 9) / 10) return false;
      out = out * 10 + static_cast<uint64_t>(in_[i_] - '0');
      ++i_;
    }
    if (i_ == start) return false;
    // A fractional or exponent part is not a byte size, but is valid JSON: consume it and mark unusable.
    if (i_ < in_.size() && (in_[i_] == '.' || in_[i_] == 'e' || in_[i_] == 'E')) {
      ++i_;
      while (i_ < in_.size() &&
             (std::isdigit(static_cast<unsigned char>(in_[i_])) || in_[i_] == '+' || in_[i_] == '-')) {
        ++i_;
      }
      out = 0;
    }
    return true;
  }
  bool skipValue(int depth) {
    if (depth > 8) return false;
    ws();
    if (i_ >= in_.size()) return false;
    const char c = in_[i_];
    if (c == '"') {
      std::string tmp;
      return string(tmp);
    }
    if (c == '{' || c == '[') {
      const char close = c == '{' ? '}' : ']';
      ++i_;
      if (consume(close)) return true;
      while (true) {
        if (c == '{') {
          std::string key;
          if (!string(key) || !consume(':')) return false;
        }
        if (!skipValue(depth + 1)) return false;
        if (consume(close)) return true;
        if (!consume(',')) return false;
      }
    }
    if (c == 't') return literal("true");
    if (c == 'f') return literal("false");
    if (c == 'n') return literal("null");
    if (c == '-') ++i_;
    uint64_t tmp = 0;
    return number(tmp);
  }
  bool versionObject(TtlRollbackVersion& v) {
    if (!consume('{')) return false;
    if (consume('}')) return true;
    while (true) {
      std::string key;
      if (!string(key) || !consume(':')) return false;
      if (key == "version" || key == "label" || key == "date" || key == "url" || key == "sha256") {
        std::string value;
        if (!string(value)) return false;
        if (key == "version")
          v.version = std::move(value);
        else if (key == "label")
          v.label = std::move(value);
        else if (key == "date")
          v.date = std::move(value);
        else if (key == "url")
          v.url = std::move(value);
        else
          v.sha256 = std::move(value);
      } else if (key == "size") {
        if (!number(v.size)) return false;
      } else if (!skipValue(1)) {
        return false;
      }
      if (consume('}')) return true;
      if (!consume(',')) return false;
    }
  }
  bool versionArray(std::vector<TtlRollbackVersion>& out) {
    ws();
    if (literal("null")) return true;
    if (!consume('[')) return false;
    if (consume(']')) return true;
    while (true) {
      TtlRollbackVersion v;
      if (!versionObject(v)) return false;
      if (out.size() < kMaxRollbackVersions) out.push_back(std::move(v));
      if (consume(']')) return true;
      if (!consume(',')) return false;
    }
  }
};

bool hexSha(const std::string& s) {
  return s.size() == 64 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
}

std::string bare(std::string v) {
  while (!v.empty() && v.front() == ' ') v.erase(v.begin());
  while (!v.empty() && v.back() == ' ') v.pop_back();
  if (v.size() > 1 && (v[0] == 'v' || v[0] == 'V') && std::isdigit(static_cast<unsigned char>(v[1]))) v.erase(0, 1);
  return v;
}

}  // namespace

bool ttlParseRollbackVersions(const std::string& json, const std::string& currentVersion,
                              std::vector<TtlRollbackVersion>& out, std::string& error) {
  out.clear();
  std::vector<TtlRollbackVersion> parsed;
  Reader reader(json);
  if (!reader.versions(parsed)) {
    error = "Bad update info";
    return false;
  }
  const std::string current = bare(currentVersion);
  for (auto& v : parsed) {
    v.version = bare(v.version);
    if (v.version.empty() || v.version.size() > 32 || v.version == current) continue;
    if (v.url.rfind("https://", 0) != 0 && v.url.rfind("http://", 0) != 0) continue;
    if (!hexSha(v.sha256) || v.size == 0) continue;
    const bool duplicate =
        std::any_of(out.begin(), out.end(), [&](const TtlRollbackVersion& e) { return e.version == v.version; });
    if (!duplicate) out.push_back(std::move(v));
  }
  error.clear();
  return true;
}

}  // namespace ttl
