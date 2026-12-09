// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <string>
#include <vector>

#include "tta/TtaSyncPlan.h"
#include "ttl/TtlSyncCore.h"

// SD helpers for /TTL/System/In and /TTL/System/Out. Host-testable path and
// out-state rules live in TtlSyncCore.

namespace ttl {

struct TtlSystemOutFile {
  const char* filename;
  const char* path;
};

bool ttlEnsureSystemFolders();
// Boot: moves old file locations into place (the sync log).
void ttlMigrateLegacySystemFiles();
// Copies src to dest through dest + ".tmp", so a power cut never leaves a half file under dest.
bool ttlCopyFileAtomic(const char* src, const char* dest);
bool ttlMarkSystemFileDirty(const char* filename);
bool ttlMarkSystemFileUploaded(const char* filename);
bool ttlSystemFileIsUploaded(const char* filename);
std::vector<TtlSystemOutFile> ttlPendingSystemUploads();

// Same format, any path (Teeny Tiny Apps keep their own read list in Out/).
bool ttlLoadDocReadFile(const char* path, std::vector<std::string>& filenames);

// Same TSV, any path (an app's In/ index). Missing file = empty and true.
bool ttlLoadDocIndexFile(const char* path, std::vector<TtlDocIndexEntry>& entries);
// True when the largest free 8-bit heap block is at least `bytes` (always true off-device).
bool ttlHeapHasRoom(size_t bytes);

// After an app fetch run runs out of heap mid-download, schedule a resume on the next app open
// (the refresh ends in a silent restart, so the heap is fresh). Capped at kFetchMaxAutoRetries
// in a row; a complete run or a user-started refresh resets the count.
bool ttlRequestFetchRetry();
bool ttlConsumeFetchRetry();
void ttlResetFetchRetry();
bool ttlSetFetchApp(const std::string& appId);
std::string ttlFetchApp();  // empty when none (or not a safe app id)

// Update alerts: the last sync's offers (only those newer than what is installed) minus ignored versions.
bool ttlSaveUpdates(const std::vector<TtlUpdate>& updates);
std::vector<TtlUpdate> ttlPendingUpdates();
const TtlUpdate* ttlFindUpdate(const std::vector<TtlUpdate>& updates, char kind, const std::string& id = "");
bool ttlIgnoreUpdate(const TtlUpdate& update);
// RAM-cached: whether a firmware ('F') or app ('A') update is pending, so Home renders without SD reads.
bool ttlHasPendingUpdate(char kind);
std::vector<tta::AppPin> ttlLoadPins();
bool ttlSavePins(const std::vector<tta::AppPin>& pins);
bool ttlPinApp(const std::string& id, uint32_t build);  // the next sync installs that offered build

}  // namespace ttl
