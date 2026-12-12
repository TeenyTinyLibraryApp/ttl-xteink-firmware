// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaRegistry.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstring>
#include <string_view>

#include "tta/TtaLimits.h"

namespace tta {
namespace {

uint32_t systemBytes(const std::string& id) {
  uint32_t total = 0;
  forEachEntry(
      appPath(id, "System"),
      [](HalFile& entry, std::string_view, void* sum) {
        *static_cast<uint32_t*>(sum) += entry.isDirectory() ? 0 : static_cast<uint32_t>(entry.size());
        return true;
      },
      &total);
  return total;
}

template <size_t N>
void copyText(char (&out)[N], const std::string& text) {
  const size_t n = std::min(text.size(), N - 1);
  std::memcpy(out, text.data(), n);
  out[n] = '\0';
}

}  // namespace

bool readFile(const std::string& path, const uint32_t maxBytes, std::unique_ptr<uint8_t[]>& data, uint32_t& size,
              const bool head) {
  HalFile file;
  if (!Storage.openFileForRead("TTA", path, file)) return false;
  const size_t length = head ? std::min<size_t>(file.size(), maxBytes) : file.size();
  if (length == 0 || length > maxBytes) return false;
  data = makeUniqueNoThrow<uint8_t[]>(length);
  if (!data || file.read(data.get(), length) != static_cast<int>(length)) return false;
  size = static_cast<uint32_t>(length);
  return true;
}

// A plain function pointer (not a template) so every caller shares one copy of the loop.
void forEachEntry(const std::string& path, const EntryVisitor visit, void* context) {
  HalFile dir = Storage.open(path.c_str());
  if (!dir || !dir.isDirectory()) return;
  char name[64];
  for (HalFile entry = dir.openNextFile(); entry; entry = dir.openNextFile()) {
    entry.getName(name, sizeof(name));
    if (!visit(entry, std::string_view(name), context)) return;
  }
}

bool readManifest(const std::string& id, Manifest& manifest) {
  std::unique_ptr<uint8_t[]> data;
  uint32_t size = 0;
  return readFile(appPath(id, "System", "app.json"), kMaxManifestBytes, data, size) &&
         parseManifest(std::string_view(reinterpret_cast<const char*>(data.get()), size), manifest) &&
         manifest.id == id;
}

std::vector<AppEntry> scanApps() {
  std::vector<AppEntry> apps;
  forEachEntry(
      kAppsRoot,
      [](HalFile& entry, const std::string_view name, void* context) {
        auto& list = *static_cast<std::vector<AppEntry>*>(context);
        if (!entry.isDirectory() || !isSafeAppId(name)) return true;  // also skips .pending
        const std::string id(name);
        Manifest manifest;
        if (!readManifest(id, manifest)) {
          LOG_INF("TTA", "skip %s: app.json missing or invalid", id.c_str());
          return true;
        }
        AppEntry app{};
        copyText(app.id, id);
        copyText(app.name, manifest.name);
        copyText(app.icon, manifest.icon);
        copyText(app.version, manifest.version);
        app.build = manifest.build;
        app.canFetch = (manifest.permissions & kPermFetch) != 0;
        app.status = appStatus(manifest, systemBytes(id));
        // Sorted insert by name (16 rows at most: cheaper in flash than std::sort).
        const auto at = std::find_if(list.begin(), list.end(),
                                     [&app](const AppEntry& other) { return std::strcmp(app.name, other.name) < 0; });
        list.insert(at, app);
        return list.size() < kMaxApps;
      },
      &apps);
  return apps;
}

const char* loadApp(const std::string& id, Manifest& manifest, std::unique_ptr<uint8_t[]>& code, uint32_t& codeSize) {
  if (!isSafeAppId(id) || !readManifest(id, manifest)) return "app.json missing or invalid";
  switch (appStatus(manifest, systemBytes(id))) {
    case AppStatus::TooBig:
      return "app is bigger than 64 KB";
    case AppStatus::NeedsUpdate:
      return "needs a firmware update";
    case AppStatus::Ok:
      break;
  }
  if (!readFile(appPath(id, "System", manifest.entry), kMaxModuleBytes, code, codeSize)) {
    return "app.wasm missing or too big";
  }
  return nullptr;
}

bool readIcon(const std::string& id, uint8_t* icon) {
  HalFile file;
  if (!isSafeAppId(id) || !Storage.openFileForRead("TTA", appPath(id, "System", "icon.bin"), file)) return false;
  return file.size() == kIconBytes && file.read(icon, kIconBytes) == static_cast<int>(kIconBytes);
}

uint8_t outFileCount(const std::string& id) {
  uint8_t count = 0;
  forEachEntry(
      appPath(id, "Out"),
      [](HalFile& entry, std::string_view, void* n) {
        auto& files = *static_cast<uint8_t*>(n);
        files += entry.isDirectory() ? 0 : 1;
        return files < UINT8_MAX;
      },
      &count);
  return count;
}

bool uninstallApp(const std::string& id) {
  if (!isSafeAppId(id)) return false;
  const std::string out = appPath(id, "Out");
  const std::string parked = pendingPath(id) + "/Out";
  if (Storage.exists(out.c_str())) {
    Storage.mkdir(pendingPath(id).c_str());
    if (!Storage.exists(parked.c_str())) {
      if (!Storage.rename(out.c_str(), parked.c_str())) return false;
    } else {
      std::vector<std::string> names;  // listed first: renaming while iterating a FAT folder can skip entries
      forEachEntry(
          out,
          // cppcheck-suppress constParameterReference ; must match EntryVisitor
          [](HalFile& entry, const std::string_view name, void* list) {
            if (!entry.isDirectory() && isSafeFileName(name))
              static_cast<std::vector<std::string>*>(list)->emplace_back(name);
            return true;
          },
          &names);
      const bool moved = std::all_of(names.begin(), names.end(), [&out, &parked](const std::string& name) {
        const std::string to = parked + "/" + name;
        Storage.remove(to.c_str());  // newest wins
        return Storage.rename((out + "/" + name).c_str(), to.c_str());
      });
      if (!moved) return false;
    }
  }
  const std::string folder = std::string(kAppsRoot) + id;
  const bool removed = Storage.removeDir(folder.c_str());
  LOG_INF("TTA", "uninstall %s: %s", id.c_str(), removed ? "ok" : "failed");
  return removed;
}

}  // namespace tta
