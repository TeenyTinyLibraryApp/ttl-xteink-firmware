// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlNewsMirror.h"

#if TTA_ENABLED

#include <HalStorage.h>
#include <Logging.h>

#include <string>
#include <vector>

#include "tta/TtaLimits.h"
#include "tta/TtaRegistry.h"
#include "tta/TtaSyncPlan.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSystemFiles.h"

namespace {

bool sizeOf(const std::string& path, uint64_t& size) {
  HalFile file;
  if (!Storage.openFileForRead("TTL", path.c_str(), file)) return false;
  size = file.fileSize64();
  file.close();
  return true;
}

bool collectNews(HalFile& entry, const std::string_view name, void* context) {
  const std::string file(name);
  if (entry.isDirectory() || !ttl::ttlIsNewsFilename(file)) return true;
  static_cast<std::vector<tta::SizedFile>*>(context)->push_back({file, entry.fileSize64()});
  return true;
}

std::vector<tta::SizedFile> listNews(const std::string& dir) {
  std::vector<tta::SizedFile> files;
  tta::forEachEntry(dir, collectNews, &files);
  return files;
}

}  // namespace

int ttlMirrorNewsToApp() {
  const std::string appId = tta::kNewsAppId;
  if (!Storage.exists(tta::appPath(appId, "System", "app.json").c_str())) return 0;
  const std::string inDir = tta::appPath(appId, "In");
  if (!Storage.exists(inDir.c_str()) && !Storage.mkdir(inDir.c_str())) return 0;

  std::vector<ttl::TtlNewsIndexEntry> index;
  if (!ttl::ttlLoadNewsIndex(index)) return 0;
  std::vector<tta::SizedFile> wanted;
  for (const auto& entry : index) {
    uint64_t size = 0;
    if (tta::isSafeFileName(entry.filename) && sizeOf(std::string(ttl::kNewsDirectory) + "/" + entry.filename, size)) {
      wanted.push_back({entry.filename, size});
    }
  }
  const tta::NewsMirrorPlan plan = tta::planNewsMirror(wanted, listNews(inDir));

  int copied = 0;
  for (const std::string& name : plan.copy) {
    if (ttl::ttlCopyFileAtomic((std::string(ttl::kNewsDirectory) + "/" + name).c_str(), (inDir + "/" + name).c_str())) {
      ++copied;
    } else {
      LOG_ERR("TTL", "News mirror: could not copy %s", name.c_str());
    }
  }
  if (!ttl::ttlCopyFileAtomic(ttl::kNewsIndexPath, (inDir + "/news-index.tsv").c_str())) {
    LOG_ERR("TTL", "News mirror: could not copy the index");
  }
  for (const std::string& name : plan.remove) Storage.remove((inDir + "/" + name).c_str());
  LOG_INF("TTL", "News mirror: %d copied, %d removed", copied, static_cast<int>(plan.remove.size()));
  return copied;
}

#endif  // TTA_ENABLED
