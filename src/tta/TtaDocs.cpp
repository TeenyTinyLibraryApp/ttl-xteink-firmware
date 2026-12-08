// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaDocs.h"

#include <HalStorage.h>

#include "tta/TtaLimits.h"
#include "tta/TtaRegistry.h"
#include "tta/engine/Engine.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSystemFiles.h"

namespace tta {

bool loadDocRead(const std::string& appId, std::vector<std::string>& filenames) {
  return ttl::ttlLoadNewsReadFile(appPath(appId, "Out", kReadListFile).c_str(), filenames);
}

bool saveDocRead(const std::string& appId, const std::vector<std::string>& filenames) {
  const std::string path = appPath(appId, "Out", kReadListFile);
  const std::string text = ttl::ttlFormatNewsRead(filenames);
  const bool exists = Storage.exists(path.c_str());
  if (!outWriteFits(static_cast<uint32_t>(text.size()), exists, outFileCount(appId))) return false;
  HalFile file = Storage.open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC);
  return file && file.write(reinterpret_cast<const uint8_t*>(text.data()), text.size()) == text.size();
}

bool markDocRead(const std::string& appId, const std::string_view filename) {
  std::vector<std::string> read;
  loadDocRead(appId, read);
  const size_t before = read.size();
  read = ttl::ttlMarkNewsRead(std::move(read), std::string(filename));
  if (read.size() == before) return true;  // already read: counted once
  engine::add(engine::kArticles);
  return saveDocRead(appId, read);
}

}  // namespace tta
