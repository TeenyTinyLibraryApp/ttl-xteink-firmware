// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaInstaller.h"

#include <HalStorage.h>
#include <Logging.h>
#include <ZipFile.h>
#include <mbedtls/sha256.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string_view>
#include <vector>

#include "tta/TtaLimits.h"
#include "tta/TtaRegistry.h"
#include "tta/TtaSwap.h"
#include "ttl/TtlSystemFiles.h"

#ifndef TTA_FAULT_INJECT
#define TTA_FAULT_INJECT 0
#endif

namespace tta {
namespace {

constexpr size_t kChunkBytes = 512;
// Inflate needs its state (~11 KB) plus the output when a member is read in one go, or the state plus a
// 32 KB window when it is streamed. Modules under 32 KB (every app so far) take the one-shot path.
constexpr uint32_t kInflateStateBytes = 12 * 1024;
constexpr uint32_t kInflateWindowBytes = 32 * 1024;
constexpr uint8_t kMaxInboxFiles = 8;
constexpr const char* kPackageExt = ".tta";

std::string appsFile(const char* name) { return std::string(kAppsRoot) + name; }
std::string inboxFile(const std::string_view name) { return appsFile(kInboxDir) + "/" + std::string(name); }

// SwapFs over the SD card.
class HalSwapFs final : public SwapFs {
 public:
  bool exists(const std::string_view id, const char* name) override { return Storage.exists(path(id, name).c_str()); }
  bool rename(const std::string_view id, const char* from, const char* to) override {
    return Storage.rename(path(id, from).c_str(), path(id, to).c_str());
  }
  bool removeDir(const std::string_view id, const char* name) override {
    return Storage.removeDir(path(id, name).c_str());
  }
  bool setJournal(const std::string_view id) override {
    HalFile file;
    if (!Storage.openFileForWrite("TTA", appsFile(kSwapJournal), file)) return false;
    const bool written = file.write(id.data(), id.size()) == id.size();
    return file.close() && written;
  }
  bool clearJournal() override {
    const std::string journalPath = appsFile(kSwapJournal);
    return !Storage.exists(journalPath.c_str()) || Storage.remove(journalPath.c_str());
  }
  bool journal(std::string& id) override {
    if (!Storage.exists(appsFile(kSwapJournal).c_str())) return false;
    if (!Storage.readFileToString("TTA", appsFile(kSwapJournal), 32, id)) id.clear();  // empty = unusable id
    return true;
  }

 private:
  static std::string path(const std::string_view id, const char* name) { return appPath(id, name); }
};

#if TTA_FAULT_INJECT
// Simulator only (not in the device build): the "power" dies before mutation N of the swap. N comes
// from Apps/.inbox/.cut (one-shot). Everything after the cut is a no-op, as if the process were gone.
class CutFs final : public SwapFs {
 public:
  CutFs(SwapFs& inner, const int dieAt) : inner_(inner), dieAt_(dieAt) {}
  bool dead() const { return dead_; }
  bool exists(const std::string_view id, const char* name) override { return inner_.exists(id, name); }
  bool journal(std::string& id) override { return inner_.journal(id); }
  bool rename(const std::string_view id, const char* from, const char* to) override {
    return alive() && inner_.rename(id, from, to);
  }
  bool removeDir(const std::string_view id, const char* name) override { return alive() && inner_.removeDir(id, name); }
  bool setJournal(const std::string_view id) override { return alive() && inner_.setJournal(id); }
  bool clearJournal() override { return alive() && inner_.clearJournal(); }

 private:
  bool alive() {
    if (!dead_ && ops_++ == dieAt_) {
      dead_ = true;
      LOG_INF("TTA", "simulated power cut before swap step %d", dieAt_);
    }
    return !dead_;
  }
  SwapFs& inner_;
  const int dieAt_;
  int ops_ = 0;
  bool dead_ = false;
};

int cutStep() {
  const std::string cutPath = inboxFile(".cut");
  std::string text;
  if (!Storage.exists(cutPath.c_str()) || !Storage.readFileToString("TTA", cutPath, 8, text)) return -1;
  Storage.remove(cutPath.c_str());  // one-shot
  return std::atoi(text.c_str());
}
#endif

// Streams a package member into a file while hashing and counting it. Refuses to grow past `cap`.
class ModuleSink final : public Print {
 public:
  ModuleSink(HalFile& file, const uint32_t cap) : file_(file), cap_(cap) {
    mbedtls_sha256_init(&sha_);
    mbedtls_sha256_starts(&sha_, 0);
  }
  ~ModuleSink() override { mbedtls_sha256_free(&sha_); }
  size_t write(const uint8_t byte) override { return write(&byte, 1); }
  size_t write(const uint8_t* data, const size_t size) override {
    if (bytes_ + size > cap_) {
      tooBig_ = true;
      return 0;
    }
    if (file_.write(data, size) != size) {
      writeFailed_ = true;
      return 0;
    }
    if (headBytes_ < sizeof(head_)) {
      const size_t n = std::min(size, sizeof(head_) - headBytes_);
      std::memcpy(head_ + headBytes_, data, n);
      headBytes_ += n;
    }
    mbedtls_sha256_update(&sha_, data, size);
    bytes_ += static_cast<uint32_t>(size);
    return size;
  }
  void finish(uint8_t (&digest)[32]) { mbedtls_sha256_finish(&sha_, digest); }
  uint32_t bytes() const { return bytes_; }
  bool tooBig() const { return tooBig_; }
  bool writeFailed() const { return writeFailed_; }
  const uint8_t* head() const { return head_; }
  size_t headBytes() const { return headBytes_; }

 private:
  HalFile& file_;
  const uint32_t cap_;
  mbedtls_sha256_context sha_{};
  uint32_t bytes_ = 0;
  uint8_t head_[8] = {};
  size_t headBytes_ = 0;
  bool tooBig_ = false;
  bool writeFailed_ = false;
};

enum class Inflated : uint8_t { Ok, Bad, NoMemory };

// The module into the sink: one-shot when the heap has room for it, else streamed through the window.
Inflated inflateModule(ZipFile& zip, const std::string& name, const size_t size, ModuleSink& sink) {
  if (size < kInflateWindowBytes && ttl::ttlHeapHasRoom(size + kInflateStateBytes)) {
    size_t got = 0;
    const std::unique_ptr<uint8_t, decltype(&free)> data(zip.readFileToMemory(name.c_str(), &got), &free);
    return data && got == size && sink.write(data.get(), size) == size ? Inflated::Ok : Inflated::Bad;
  }
  if (!ttl::ttlHeapHasRoom(kInflateWindowBytes)) return Inflated::NoMemory;
  return zip.readFileToStream(name.c_str(), sink, kChunkBytes) ? Inflated::Ok : Inflated::Bad;
}

// Zip members: "app.json" / "<entry>", or both under "System/". Counts entries (capped).
struct Members {
  uint8_t entries = 0;
  bool flat = false;    // app.json at the top
  bool nested = false;  // System/app.json
};

InstallError readManifestMember(ZipFile& zip, const Members& members, std::unique_ptr<uint8_t, decltype(&free)>& json,
                                size_t& jsonBytes, std::string& prefix) {
  prefix = members.flat ? "" : "System/";
  const std::string name = prefix + "app.json";
  size_t size = 0;
  if (!zip.getInflatedFileSize(name.c_str(), &size)) return InstallError::BadPackage;
  if (size == 0 || size > kMaxManifestBytes) return InstallError::TooBig;
  json.reset(zip.readFileToMemory(name.c_str(), &jsonBytes));
  return json ? InstallError::None : InstallError::BadPackage;
}

InstallError writeAll(const std::string& path, const uint8_t* data, const size_t size) {
  HalFile file;
  if (!Storage.openFileForWrite("TTA", path, file)) return InstallError::WriteFailed;
  const bool written = file.write(data, size) == size;
  return file.close() && written ? InstallError::None : InstallError::WriteFailed;
}

void copyText(char* out, const size_t capacity, const std::string& text) {
  const size_t n = std::min(text.size(), capacity - 1);
  std::memcpy(out, text.data(), n);
  out[n] = '\0';
}

}  // namespace

InstallResult installPackage(const InstallRequest& request) {
  InstallResult result;
  const auto fail = [&result](const InstallError error) {
    result.error = error;
    LOG_INF("TTA", "install failed: %s", installErrorText(error));
    return result;
  };

  // 1. The file: present, within the cap, and the checksum the caller expects.
  {
    HalFile file;
    if (!Storage.openFileForRead("TTA", request.path, file) || file.size() == 0) return fail(InstallError::NotFound);
    if (file.size() > kMaxPackageBytes) return fail(InstallError::TooBig);
  }
  uint8_t digest[32];
  if (!hashFile(request.path, digest)) return fail(InstallError::NotFound);
  if (const InstallError error = checkPackageSha(request.expectedSha256, digest); error != InstallError::None) {
    return fail(error);
  }

  // 2. The manifest, read from the zip into memory (one-shot inflate).
  if (!ttl::ttlHeapHasRoom(kInflateStateBytes)) return fail(InstallError::NoMemory);
  const std::string packagePath(request.path);  // ZipFile keeps a reference
  ZipFile zip(packagePath);
  Members members;
  const bool listed = zip.enumerateFilePaths([&members](const std::string_view name) {
    ++members.entries;
    members.flat = members.flat || name == "app.json";
    members.nested = members.nested || name == "System/app.json";
  });
  if (!listed || members.entries > kMaxPackageEntries || (!members.flat && !members.nested)) {
    return fail(InstallError::BadPackage);
  }
  std::unique_ptr<uint8_t, decltype(&free)> json(nullptr, &free);
  size_t jsonBytes = 0;
  std::string prefix;
  if (const InstallError error = readManifestMember(zip, members, json, jsonBytes, prefix);
      error != InstallError::None) {
    return fail(error);
  }
  Manifest manifest;
  if (!parseManifest(std::string_view(reinterpret_cast<const char*>(json.get()), jsonBytes), manifest)) {
    return fail(InstallError::BadManifest);
  }
  const std::string id = manifest.id;

  // 3. Rules against what is installed.
  Manifest current;
  InstalledApp installed;
  installed.present = readManifest(id, current);
  installed.build = current.build;
  if (const InstallError error = checkManifest(manifest, installed, request.force); error != InstallError::None) {
    return fail(error);
  }
  if (!installed.present && scanApps().size() >= kMaxApps) return fail(InstallError::Full);

  // 4. Stage: System.new gets app.json and the module; any failure removes it and the journal.
  HalSwapFs hal;
  SwapFs* fs = &hal;
#if TTA_FAULT_INJECT
  const int cut = cutStep();
  CutFs cutFs(hal, cut);
  if (cut >= 0) fs = &cutFs;
  const auto interrupted = [&]() { return cut >= 0 && cutFs.dead(); };
#else
  const auto interrupted = []() { return false; };
#endif
  Storage.mkdir(kAppsRoot);
  if (!beginSwap(*fs, id)) return fail(interrupted() ? InstallError::Interrupted : InstallError::WriteFailed);
  const auto abortWith = [&](const InstallError error) {
    abortSwap(*fs, id);
    return fail(interrupted() ? InstallError::Interrupted : error);
  };
  Storage.mkdir(appPath(id, kStageDir).c_str());
  if (const InstallError error = writeAll(appPath(id, kStageDir, "app.json"), json.get(), jsonBytes);
      error != InstallError::None) {
    return abortWith(error);
  }
  json.reset();

  const std::string entryName = prefix + manifest.entry;
  size_t moduleSize = 0;
  if (!zip.getInflatedFileSize(entryName.c_str(), &moduleSize)) return abortWith(InstallError::BadPackage);
  if (moduleSize == 0 || moduleSize > kMaxModuleBytes) return abortWith(InstallError::TooBig);
  HalFile module;
  if (!Storage.openFileForWrite("TTA", appPath(id, kStageDir, manifest.entry), module)) {
    return abortWith(InstallError::WriteFailed);
  }
  ModuleSink sink(module, kMaxModuleBytes);
  const Inflated inflated = inflateModule(zip, entryName, moduleSize, sink);
  const bool closed = module.close();
  if (inflated == Inflated::NoMemory) return abortWith(InstallError::NoMemory);
  if (sink.tooBig()) return abortWith(InstallError::TooBig);
  if (sink.writeFailed() || !closed) return abortWith(InstallError::WriteFailed);
  if (inflated != Inflated::Ok) return abortWith(InstallError::BadPackage);
  uint8_t moduleDigest[32];
  sink.finish(moduleDigest);
  if (const InstallError error = checkModule(manifest, static_cast<uint32_t>(jsonBytes), sink.bytes(), sink.head(),
                                             sink.headBytes(), moduleDigest);
      error != InstallError::None) {
    return abortWith(error);
  }
  // Optional tile icon (core 7): exactly kIconBytes, anything else is ignored like on older cores.
  const std::string iconName = prefix + "icon.bin";
  size_t iconSize = 0;
  if (zip.getInflatedFileSize(iconName.c_str(), &iconSize) && iconSize == kIconBytes) {
    size_t iconRead = 0;
    const std::unique_ptr<uint8_t, decltype(&free)> icon(zip.readFileToMemory(iconName.c_str(), &iconRead), &free);
    if (icon && iconRead == kIconBytes) {
      if (const InstallError error = writeAll(appPath(id, kStageDir, "icon.bin"), icon.get(), iconRead);
          error != InstallError::None) {
        return abortWith(error);
      }
    }
  }

  // 5. Swap. The old version stays until the new one is in place.
  if (!commitSwap(*fs, id)) return fail(interrupted() ? InstallError::Interrupted : InstallError::WriteFailed);
  result.updated = installed.present;
  copyText(result.id, sizeof(result.id), id);
  copyText(result.version, sizeof(result.version), manifest.version);
  LOG_INF("TTA", "%s %s %s", installed.present ? "updated" : "installed", result.id, result.version);
  return result;
}

bool recoverInstall() {
  HalSwapFs fs;
  return recoverSwap(fs);
}

namespace {

bool hasPackageExt(const std::string_view name) {
  const std::string_view ext(kPackageExt);
  return name.size() > ext.size() && isSafeFileName(name) &&
         name.compare(name.size() - ext.size(), ext.size(), ext) == 0;
}

std::vector<std::string> inboxNames() {
  std::vector<std::string> names;
  forEachEntry(
      appsFile(kInboxDir),
      [](HalFile& entry, const std::string_view name, void* list) {
        auto& found = *static_cast<std::vector<std::string>*>(list);
        if (!entry.isDirectory() && hasPackageExt(name)) found.emplace_back(name);
        return found.size() < kMaxInboxFiles;
      },
      &names);
  std::sort(names.begin(), names.end());
  return names;
}

// "<name>.sha256" next to the package: 64 hex digits (anything after them is ignored). A sidecar that
// exists but is unreadable counts as a bad value, so a damaged checksum never lets a package through.
bool readSidecar(const std::string& packagePath, std::string& hex) {
  const std::string sidecar = packagePath + ".sha256";
  if (!Storage.exists(sidecar.c_str())) return false;
  if (!Storage.readFileToString("TTA", sidecar, 96, hex)) hex = "?";
  if (hex.size() > 64) hex.resize(64);
  return true;
}

}  // namespace

uint8_t inboxCount() { return static_cast<uint8_t>(inboxNames().size()); }

InboxReport installInbox() {
  InboxReport report;
  for (const std::string& name : inboxNames()) {
    const std::string path = inboxFile(name);
    std::string hex;
    InstallRequest request{path.c_str()};
    if (readSidecar(path, hex)) request.expectedSha256 = hex.c_str();
    const InstallResult result = installPackage(request);
    if (result.error == InstallError::None) {
      ++report.installed;
      Storage.remove(path.c_str());
      Storage.remove((path + ".sha256").c_str());
      report.message = std::string(result.updated ? "Updated " : "Installed ") + result.id + " " + result.version;
      continue;
    }
    report.message = std::string(installErrorText(result.error)) + " - " + name;
    if (result.error == InstallError::Interrupted) break;  // leave the file for a retry
    ++report.rejected;
    const std::string rejected = path + ".rejected";
    Storage.remove(rejected.c_str());
    Storage.rename(path.c_str(), rejected.c_str());
    Storage.remove((path + ".sha256").c_str());  // the sidecar only belonged to this package
  }
  return report;
}

// sha256 of a whole file, read in small chunks.
bool hashFile(const std::string& path, uint8_t (&digest)[32]) {
  HalFile file;
  if (!Storage.openFileForRead("TTA", path, file)) return false;
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  uint8_t chunk[256];
  for (int n = file.read(chunk, sizeof(chunk)); n > 0; n = file.read(chunk, sizeof(chunk))) {
    mbedtls_sha256_update(&sha, chunk, static_cast<size_t>(n));
  }
  mbedtls_sha256_finish(&sha, digest);
  mbedtls_sha256_free(&sha);
  return true;
}

}  // namespace tta
