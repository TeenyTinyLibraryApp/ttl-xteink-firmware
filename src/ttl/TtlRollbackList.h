// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ttl {

// One entry of latest.json "versions" (TTL 0.20.0 rollback list).
struct TtlRollbackVersion {
  std::string version;
  std::string label;
  std::string date;  // as published, e.g. "2026-12-27" or "Dec 27"
  std::string url;
  std::string sha256;
  uint64_t size = 0;
};

inline constexpr size_t kMaxRollbackVersions = 8;

// Reads the "versions" array of a firmware latest.json. Backwards compatible: a manifest without
// "versions" succeeds with an empty list. Entries missing a version, url, sha256 or size, or failing the
// same checks as the top-level manifest, are skipped. Entries equal to currentVersion are dropped.
// Returns false only when the JSON itself is malformed.
bool ttlParseRollbackVersions(const std::string& json, const std::string& currentVersion,
                              std::vector<TtlRollbackVersion>& out, std::string& error);

}  // namespace ttl
