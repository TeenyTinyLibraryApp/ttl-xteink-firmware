// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "tta/engine/EngineCore.h"

// Cross-device reading state and Skip-current-item, pure part (host-tested). No SD, no network:
// TtlReadingState.cpp owns the files and the portal call.
namespace ttl {

// One portal day: "YYYY-MM-DD" plus the counters summed across the user's devices.
struct RemoteDay {
  std::string day;
  uint32_t readingSeconds = 0;
  uint32_t pages = 0;
  uint32_t articles = 0;
};

// Days since 1970 for "YYYY-MM-DD"; -1 when malformed.
int32_t dayFromYmd(const std::string& day);
// "YYYY-MM-DD" for local days since 1970.
std::string ymdText(int32_t days);

// Other devices' share of each day = merged total - this device's own count (never below 0), so the
// device's own counters stay separate and repeated syncs never double-count. 'local' is this device's
// day ring; 'out' gets one record per merged day inside the ring (today - kDays + 1 .. today).
void othersShare(const std::vector<RemoteDay>& merged, const tta::engine::DayRecord* local, size_t localCount,
                 uint16_t today, std::vector<tta::engine::DayRecord>& out);

// Local ring + other devices' share, per day (records indexed by day % count, like days.bin).
void combineDays(const tta::engine::DayRecord* local, const tta::engine::DayRecord* others, size_t count,
                 std::vector<tta::engine::DayRecord>& out);

// The portal's newest Continue Reading record.
struct ContinueState {
  std::string fileName;  // SD path, e.g. /TTL/Books/Folder/Title.epub
  std::string title;
  std::string author;
  uint16_t chapter = 0;
  uint16_t page = 0;
  uint8_t progressPct = 0;
  int64_t updatedAt = 0;  // epoch seconds
};

// True when the remote record is newer than the local one and names a file.
bool remoteContinueNewer(const ContinueState& remote, int64_t localUpdatedAt);

// Skip current item while syncing. The screen sets 'requested'; the download loop folds it into the abort flag
// together with Cancel (Cancel wins), and takes it once per item.
struct SkipItemState {
  bool requested = false;
  int skipped = 0;
  void request() { requested = true; }
  // Abort the current download? Cancel or a pending skip.
  bool abortDownload(bool cancel) const { return cancel || requested; }
  // After the current item's download stopped: true when it was a skip (not a cancel); clears the request.
  bool takeSkip(bool cancel);
};

}  // namespace ttl
