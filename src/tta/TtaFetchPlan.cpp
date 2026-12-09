// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaFetchPlan.h"

#include <algorithm>

#include "tta/TtaLimits.h"

namespace tta {
namespace {

constexpr size_t kFields = 12;

size_t splitTabs(std::string_view line, std::string_view* fields) {
  size_t n = 0;
  while (n < kFields) {
    const size_t tab = line.find('\t');
    fields[n++] = line.substr(0, tab);
    if (tab == std::string_view::npos) break;
    line.remove_prefix(tab + 1);
  }
  return n;
}

bool parseNumber(const std::string_view text, uint64_t& value) {
  value = 0;
  if (text.empty() || text.size() > 12) return false;
  for (const char c : text) {
    if (c < '0' || c > '9') return false;
    value = value * 10 + static_cast<uint64_t>(c - '0');
  }
  return true;
}

void join(std::string& out, const std::string& part) {
  if (part.empty()) return;
  if (!out.empty()) out += ' ';
  out += part;
}

}  // namespace

bool isSafePortalPath(const std::string_view path) {
  constexpr std::string_view kApi = "/api/";
  if (path.size() <= kApi.size() || path.size() > 256 || path.compare(0, kApi.size(), kApi) != 0) return false;
  if (path.find("..") != std::string_view::npos || path.find("//") != std::string_view::npos) return false;
  return std::all_of(path.begin(), path.end(), [](const char c) { return c > ' ' && c < 0x7f && c != '\\'; });
}

bool parseFetchLine(std::string_view line, FetchLine& out) {
  out = FetchLine{};
  while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.remove_suffix(1);
  std::string_view f[kFields];
  const size_t n = splitTabs(line, f);
  if (n == 2 && (f[0] == "P" || f[0] == "T")) {
    if (f[0] == "P" ? !isSafeFileName(f[1]) : f[1].empty() || f[1].size() > 32) return false;
    out.kind = f[0][0];
    out.name.assign(f[1]);
    return true;
  }
  uint64_t expect = 0;
  uint64_t maxBytes = 0;
  if (n < 6 || f[0] != "G" || !isSafePortalPath(f[1]) || !isSafeFileName(f[2]) || !parseNumber(f[3], expect) ||
      !parseNumber(f[4], maxBytes)) {
    return false;
  }
  if (n >= kFields && !f[7].empty() && !isSafeFileName(f[7])) return false;
  out.kind = 'G';
  out.path.assign(f[1]);
  out.name.assign(f[2]);
  out.expect = expect;
  out.maxBytes = maxBytes == 0 || maxBytes > kMaxFetchFileBytes ? kMaxFetchFileBytes : static_cast<uint32_t>(maxBytes);
  out.always = f[5].find('a') != std::string_view::npos;
  out.bmp = f[5].find('b') != std::string_view::npos;
  if (n >= kFields) {
    out.caption.assign(f[6]);
    out.logo.assign(f[7]);
    out.lang.assign(f[8]);
    out.before.assign(f[9]);
    out.big.assign(f[10]);
    out.after.assign(f[11]);
  }
  return true;
}

bool fetchPrunes(const std::string_view name, const std::vector<std::string>& prefixes,
                 const std::vector<std::string>& keep) {
  const bool matches = std::any_of(prefixes.begin(), prefixes.end(), [name](const std::string& prefix) {
    return name.size() >= prefix.size() && name.compare(0, prefix.size(), prefix) == 0;
  });
  return matches && std::find(keep.begin(), keep.end(), name) == keep.end();
}

std::string fetchTitle(const FetchLine& line) {
  std::string title;
  join(title, line.before);
  join(title, line.big);
  join(title, line.after);
  return title;
}

}  // namespace tta
