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
bool ttlMarkSystemFileDirty(const char* filename);
bool ttlMarkSystemFileUploaded(const char* filename);
bool ttlSystemFileIsUploaded(const char* filename);
std::vector<TtlSystemOutFile> ttlPendingSystemUploads();

bool ttlLoadNewsRead(std::vector<std::string>& filenames);
bool ttlSaveNewsRead(const std::vector<std::string>& filenames);
void ttlPruneStoredNewsRead(const std::vector<TtlNewsIndexEntry>& entries);
bool ttlSaveNewsResume(const TtlNewsResume& resume);
bool ttlLoadNewsResume(TtlNewsResume& resume);

// Mark the article completed, prune stale names, and pick the next News cursor.
TtlNewsResume ttlFinishNewsArticle(const std::string& bookPath);

// After a news sync runs out of heap mid-download, request one retry on the next News open.
bool ttlRequestNewsRetry();
bool ttlConsumeNewsRetry();

}  // namespace ttl
