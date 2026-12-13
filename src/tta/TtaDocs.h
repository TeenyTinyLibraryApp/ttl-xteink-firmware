// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The read list of a list-view app (host API v2): Out/read.txt, one article file name per line,
// the same format as News' read list. Firmware-written when the reader reaches the end of an
// article, so the wasm app never handles file names. Respects the Out/ quota.
namespace tta {

inline constexpr const char* kReadListFile = "read.txt";

bool loadDocRead(const std::string& appId, std::vector<std::string>& filenames);
bool saveDocRead(const std::string& appId, const std::vector<std::string>& filenames);
bool markDocRead(const std::string& appId, std::string_view filename);

// The app's article the reader closed last: Out/_open.txt, "<file>\t<percent 0..100>\n", firmware-written (never
// uploaded: "_" names stay on the device). The app continues it on its Home box while it is part-read.
inline constexpr const char* kOpenDocFile = "_open.txt";
struct OpenDoc {
  std::string file;
  uint8_t percent = 0;  // 1..99 = part-read, else 0
};
bool loadOpenDoc(const std::string& appId, OpenDoc& out);
// The reader closed the document at path at percent; only app In/ documents are noted.
void noteDocClosed(const std::string& path, int percent);

}  // namespace tta
