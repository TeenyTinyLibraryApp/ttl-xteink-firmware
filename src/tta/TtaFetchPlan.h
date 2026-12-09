// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Host API v4 fetch queue (permission "net.fetch"): pure rules, no SD or network, unit-tested.
// The app writes Out/_fetch.tsv, one tab-separated line each:
//   G <portal path> <In name> <expected bytes|0> <max bytes|0> <flags> [<caption> <logo> <lang> <before> <big> <after>]
//   P <In name prefix>  after a complete run, In/ files with this prefix that no G line names are deleted
//   T <heading>         the header of the card screen (default: the app's name)
// flags: '-' none, 'a' always fetch (replaces the file), 'b' must be a BMP. A G line with a caption or
// text shows the firmware's fetch card while it downloads; <logo> is an In/ file drawn above the caption.
namespace tta {

struct FetchLine {
  char kind = 0;     // 'G', 'P' or 'T'
  std::string path;  // G: portal path, "/api/..."
  std::string name;  // G: In/ file; P: prefix; T: heading
  uint64_t expect = 0;
  uint32_t maxBytes = 0;
  bool always = false;
  bool bmp = false;
  std::string caption;
  std::string logo;
  std::string lang;
  std::string before;
  std::string big;
  std::string after;
  bool hasCard() const { return !caption.empty() || !before.empty() || !big.empty() || !after.empty(); }
};

// tta_on_fetch(stage, status): status of the queue that just ran (stage 0 = before Wi-Fi, no queue yet).
enum FetchStatus : int32_t { kFetchComplete = 0, kFetchLowMemory = 1, kFetchCancelled = 2, kFetchFailed = 3 };
// tta_on_fetch return: bit 0 = run Out/_fetch.tsv next; bits 8..15 (stage 0) = script font to preload.
inline constexpr int32_t kFetchRun = 1;
inline constexpr int32_t kFetchScriptTamil = 1;
constexpr int32_t fetchScript(const int32_t result) { return (result >> 8) & 0xff; }

// Portal-relative: "/api/" + printable ASCII, at most 256 bytes, no "..", "//", spaces or '\'.
bool isSafePortalPath(std::string_view path);
// One queue line; false for a bad or unknown line (the runner skips it). Max bytes 0 or above the
// engine cap become kMaxFetchFileBytes.
bool parseFetchLine(std::string_view line, FetchLine& out);
// The P rule: `name` starts with one of `prefixes` and is not in `keep`.
bool fetchPrunes(std::string_view name, const std::vector<std::string>& prefixes, const std::vector<std::string>& keep);
// The card's text as one line (before, big, after joined by spaces) for the sync log.
std::string fetchTitle(const FetchLine& line);

}  // namespace tta
