// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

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

}  // namespace tta
