// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <string>
#include <vector>

#include "ttl/TtlSyncCore.h"

// SD helpers for /TTL/System/In and /TTL/System/Out. Host-testable path and
// out-state rules live in TtlSyncCore.

namespace ttl {

struct TtlSystemOutFile {
  const char* filename;
  const char* path;
};

bool ttlEnsureSystemFolders();
void ttlMigrateLegacySystemFiles();
// Copies src to dest through dest + ".tmp", so a power cut never leaves a half file under dest.
bool ttlCopyFileAtomic(const char* src, const char* dest);
bool ttlMarkSystemFileDirty(const char* filename);
bool ttlMarkSystemFileUploaded(const char* filename);
bool ttlSystemFileIsUploaded(const char* filename);
std::vector<TtlSystemOutFile> ttlPendingSystemUploads();

bool ttlLoadNewsRead(std::vector<std::string>& filenames);
// Same format, any path (Teeny Tiny Apps keep their own read list in Out/).
bool ttlLoadNewsReadFile(const char* path, std::vector<std::string>& filenames);
bool ttlSaveNewsRead(const std::vector<std::string>& filenames);
void ttlPruneStoredNewsRead(const std::vector<TtlNewsIndexEntry>& entries);
bool ttlSaveNewsResume(const TtlNewsResume& resume);
bool ttlLoadNewsResume(TtlNewsResume& resume);

// Mark the article completed, prune stale names, and pick the next News cursor.
TtlNewsResume ttlFinishNewsArticle(const std::string& bookPath);

// The reader's Back button: same cursor logic, but the article stays unread.
TtlNewsResume ttlBackFromNewsArticle(const std::string& bookPath);

// Articles the retention sweep deleted that the portal may still list (news-expired.txt).
bool ttlLoadNewsExpired(std::vector<std::string>& filenames);
bool ttlSaveNewsExpired(const std::vector<std::string>& filenames);

// Deletes articles older than keepDays (stamped by first arrival, news-seen.tsv)
// and rewrites the index. Does nothing without a trustworthy wall clock;
// allowNetworkTime lets it try one SNTP sync first (Wi-Fi must be up). Returns
// the number of articles removed.
int ttlSweepNewsRetention(int keepDays, bool allowNetworkTime);

// Streams /TTL/System/In/news-index.tsv line by line (bounded buffers, no whole-file string).
// Returns false and leaves `entries` empty when the file cannot be read or heap runs low;
// never aborts on out-of-memory.
bool ttlLoadNewsIndex(std::vector<TtlNewsIndexEntry>& entries);
// Same TSV, any path (an app's In/ index). Missing file = empty and true.
bool ttlLoadNewsIndexFile(const char* path, std::vector<TtlNewsIndexEntry>& entries);
// True when the largest free 8-bit heap block is at least `bytes` (always true off-device).
bool ttlHeapHasRoom(size_t bytes);

// After a news sync runs out of heap mid-download, schedule a resume on the next News open
// (the refresh ends in a silent restart, so the heap is fresh). Capped at kNewsMaxAutoRetries
// in a row; a complete run or a user-started refresh resets the count.
bool ttlRequestNewsRetry();
bool ttlConsumeNewsRetry();
void ttlResetNewsRetry();

// Source logos: /TTL/System/News/Logos/<sourceId>.bmp plus codes.tsv (sourceId -> version code).
bool ttlEnsureNewsLogoFolder();
std::vector<TtlNewsLogoCode> ttlLoadNewsLogoCodes();
bool ttlSaveNewsLogoCodes(const std::vector<TtlNewsLogoCode>& codes);

}  // namespace ttl
