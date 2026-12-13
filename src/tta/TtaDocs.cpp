// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaDocs.h"

#include <HalStorage.h>

#include <memory>
#include <string>
#include <string_view>

#include "tta/TtaLimits.h"
#include "tta/TtaRegistry.h"
#include "tta/engine/Engine.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSystemFiles.h"

namespace tta {

bool loadDocRead(const std::string& appId, std::vector<std::string>& filenames) {
  return ttl::ttlLoadDocReadFile(appPath(appId, "Out", kReadListFile).c_str(), filenames);
}

namespace {

// Replaces the app's Out/<name> with text within the Out/ quota.
bool writeOut(const std::string& appId, const char* name, const std::string& text) {
  const std::string path = appPath(appId, "Out", name);
  const bool exists = Storage.exists(path.c_str());
  if (!outWriteFits(static_cast<uint32_t>(text.size()), exists, outFileCount(appId))) return false;
  HalFile file = Storage.open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC);
  return file && file.write(reinterpret_cast<const uint8_t*>(text.data()), text.size()) == text.size();
}

}  // namespace

bool saveDocRead(const std::string& appId, const std::vector<std::string>& filenames) {
  return writeOut(appId, kReadListFile, ttl::ttlFormatDocRead(filenames));
}

bool loadOpenDoc(const std::string& appId, OpenDoc& out) {
  std::unique_ptr<uint8_t[]> data;
  uint32_t size = 0;
  if (!readFile(appPath(appId, "Out", kOpenDocFile), 64, data, size, /*head=*/true)) return false;
  const std::string_view text(reinterpret_cast<const char*>(data.get()), size);
  const size_t tab = text.find('\t');
  if (tab == std::string_view::npos || tab == 0) return false;
  int percent = 0;
  for (size_t i = tab + 1; i < text.size() && text[i] >= '0' && text[i] <= '9' && percent < 1000; ++i)
    percent = percent * 10 + (text[i] - '0');
  out.file.assign(text.substr(0, tab));
  out.percent = static_cast<uint8_t>(percent > 0 && percent < 100 ? percent : 0);
  return true;
}

void noteDocClosed(const std::string& path, const int percent) {
  const DocRef doc = docOfInPath(path);
  if (doc.appId.empty()) return;
  std::string text(doc.file);
  text.append("\t").append(std::to_string(percent < 0 ? 0 : percent > 100 ? 100 : percent)).append("\n");
  writeOut(std::string(doc.appId), kOpenDocFile, text);
}

bool markDocRead(const std::string& appId, const std::string_view filename) {
  std::vector<std::string> read;
  loadDocRead(appId, read);
  const size_t before = read.size();
  read = ttl::ttlMarkDocRead(std::move(read), std::string(filename));
  if (read.size() == before) return true;  // already read: counted once
  engine::add(engine::kArticles);
  return saveDocRead(appId, read);
}

}  // namespace tta
