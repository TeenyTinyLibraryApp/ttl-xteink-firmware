// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>

namespace ttl {

// Jobs TtlSyncActivity starts with (TtlSyncActivity::kJob*).
inline constexpr uint8_t kSyncJobOneSync = 1;
inline constexpr uint8_t kSyncJobFirmwareCheck = 2;
inline constexpr uint8_t kSyncJobUpload = 3;
inline constexpr uint8_t kSyncJobPair = 4;
// Updating one TTA app (its update alert or Settings > Apps > Update): the apps leg only, which installs
// the pinned build. Never books, feed apps (News, Blogs, Magazine) or reading state.
inline constexpr uint8_t kSyncJobAppUpdate = 5;

enum class TtlSyncWork : uint8_t { OneSync, FirmwareCheck, Upload, Pair, AppUpdate };

constexpr TtlSyncWork ttlWorkForJob(const uint8_t job) {
  switch (job) {
    case kSyncJobFirmwareCheck:
      return TtlSyncWork::FirmwareCheck;
    case kSyncJobUpload:
      return TtlSyncWork::Upload;
    case kSyncJobPair:
      return TtlSyncWork::Pair;
    case kSyncJobAppUpdate:
      return TtlSyncWork::AppUpdate;
    default:
      return TtlSyncWork::OneSync;
  }
}

}  // namespace ttl
