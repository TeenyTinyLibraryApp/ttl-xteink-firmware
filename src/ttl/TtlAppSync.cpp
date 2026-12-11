// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlAppSync.h"

#if TTA_ENABLED

#include <HalStorage.h>

#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

#include "CrossPointSettings.h"
#include "apps/AppPrefs.h"
#include "network/HttpDownloader.h"
#include "tta/TtaInstaller.h"
#include "tta/TtaLimits.h"
#include "tta/TtaManifest.h"
#include "tta/TtaRegistry.h"
#include "tta/TtaSyncPlan.h"
#include "tta/engine/Engine.h"
#include "tta/engine/EngineCore.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncNet.h"
#include "ttl/TtlSyncStore.h"
#include "ttl/TtlSystemFiles.h"
#include "util/Timezones.h"

using namespace ttlsync;

namespace {

constexpr size_t kMaxListBytes = 8 * 1024;

struct Sync {
  const TtlSyncCallbacks& callbacks;
  const std::string& token;
  const std::string server;
  TtlAppSyncResult result;
  std::vector<tta::ReportApp> failures;  // build filled in at report time

  std::vector<HttpDownloader::Header> headers() const {
    return {{"Authorization", "Bearer " + token}, {"X-Firmware-Version", ttl::kVersionNumber}};
  }
  void fail(const std::string& id, const std::string& text) {
    ++result.failed;
    failures.push_back({id, 0, text});
    logLine("app " + id + ": " + text);
  }
  bool stop() {
    result.cancelled = result.cancelled || stopRequested(callbacks);
    return result.cancelled || result.unauthorized;
  }
};

struct NameList {
  bool directories;
  std::vector<std::string> names;
};

// Names of the folders (or files) in `path`, listed first so deleting while walking is safe.
std::vector<std::string> listNames(const std::string& path, const bool directories) {
  NameList list{directories, {}};
  tta::forEachEntry(
      path,
      [](HalFile& entry, const std::string_view name, void* context) {
        auto& found = *static_cast<NameList*>(context);
        if (entry.isDirectory() == found.directories) found.names.emplace_back(name);
        return found.names.size() < 64;
      },
      &list);
  return list.names;
}

uint32_t localBuild(const std::vector<tta::AppEntry>& installed, const std::string& id) {
  const auto it =
      std::find_if(installed.begin(), installed.end(), [&id](const tta::AppEntry& app) { return id == app.id; });
  return it == installed.end() ? 0 : it->build;
}

void install(Sync& sync, const tta::WantedApp& wanted, const int index, const int total) {
  if (!waitForHeap(sync.callbacks)) return sync.fail(wanted.id, "Low memory " + heapHint());
  notify(sync.callbacks, TtlSyncPhase::Download, index, total, wanted.id);
  const std::string path = tta::downloadPath(wanted.id);
  Storage.mkdir(tta::kAppsRoot);
  Storage.mkdir((std::string(tta::kAppsRoot) + tta::kDownloadDir).c_str());
  const auto downloaded = HttpDownloader::downloadToFile(
      tta::appDownloadUrl(sync.server, wanted.id, wanted.build), path,
      [&](const size_t got, const size_t expected) {
        if (sync.callbacks.onProgress != nullptr) sync.callbacks.onProgress(got, expected, sync.callbacks.ctx);
        pump(sync.callbacks);
      },
      sync.callbacks.cancel, "", "", sync.headers(), false);
  if (downloaded == HttpDownloader::UNAUTHORIZED) sync.result.unauthorized = true;
  if (downloaded == HttpDownloader::ABORTED) sync.result.cancelled = true;
  if (downloaded != HttpDownloader::OK) {
    Storage.remove(path.c_str());
    if (!sync.stop()) sync.fail(wanted.id, "Download failed");
    return;
  }
  // The installer hashes the whole file against the list's sha256 (the portal's X-TTA-Sha256) first.
  const tta::InstallResult installed = tta::installPackage({path.c_str(), wanted.sha256.c_str(), false});
  Storage.remove(path.c_str());
  if (installed.error == tta::InstallError::None) {
    ++sync.result.changed;
    logLine(std::string(installed.updated ? "app updated " : "app installed ") + installed.id + " " +
            installed.version);
  } else if (installed.error != tta::InstallError::NotNewer) {
    std::string text = tta::installErrorText(installed.error);
    if (installed.error == tta::InstallError::NoMemory) text += " " + heapHint();  // free and largest block
    sync.fail(wanted.id, text);
  }
}

void uninstall(Sync& sync, const tta::WantedApp& wanted, apps::AppPrefs& prefs) {
  if (tta::uninstallApp(wanted.id)) {
    apps::forgetApp(prefs, wanted.id, /*markRemoved=*/false);  // pin and badge go with the app
    ++sync.result.changed;
    logLine("app removed " + wanted.id);
  } else {
    sync.fail(wanted.id, "Could not remove");
  }
}

// PUT one Out file. 401/403 marks the token bad.
bool putOut(Sync& sync, const std::string& id, const std::string& name, const std::string& path) {
  std::string reply;
  int status = 0;
  const bool sent =
      HttpDownloader::putFile(tta::appOutUrl(sync.server, id, name), path, sync.headers(), reply, &status);
  sync.result.unauthorized = sync.result.unauthorized || status == 401 || status == 403;
  if (!sent) logLine("app " + id + ": Out " + name + " not sent (" + std::to_string(status) + ")");
  return sent;
}

// Every parked Out file goes up once; a file is deleted only after the portal answered 2xx.
void uploadParkedOut(Sync& sync) {
  const std::string root = std::string(tta::kAppsRoot) + tta::kPendingDir;
  for (const std::string& id : listNames(root, true)) {
    if (!tta::isSafeAppId(id)) continue;
    const std::string folder = tta::pendingPath(id);
    bool keep = false;
    for (const std::string& name : listNames(folder + "/Out", false)) {
      if (tta::isLocalOutName(name)) continue;
      if (sync.stop() || !waitForHeap(sync.callbacks)) {
        keep = true;
        break;
      }
      const std::string path = folder + "/Out/" + name;
      if (!tta::isSafeFileName(name) || putOut(sync, id, name, path)) {
        Storage.remove(path.c_str());
      } else {
        keep = true;
      }
    }
    if (!keep) Storage.removeDir(folder.c_str());
  }
}

// "<id>/<name>\t<value>" lines on the SD card: what the generic sync last sent (Out hashes) or got
// (In sha256s). Small (<= 16 apps x 8 files), loaded once per sync.
class Ledger {
 public:
  explicit Ledger(const char* path) : path_(path) {
    std::string text;
    if (!Storage.readFileToString("TTL", path_, 16 * 1024, text)) return;
    size_t start = 0;
    while (start < text.size()) {
      const size_t end = std::min(text.find('\n', start), text.size());
      const size_t tab = text.find('\t', start);
      if (tab < end) rows_.emplace_back(text.substr(start, tab - start), text.substr(tab + 1, end - tab - 1));
      start = end + 1;
    }
  }
  const std::string* get(const std::string& key) const {
    const auto it = find(key);
    return it == rows_.end() ? nullptr : &it->second;
  }
  void set(const std::string& key, std::string value) {
    const auto it = find(key);
    if (it != rows_.end() && it->second == value) return;
    if (it != rows_.end()) {
      it->second = std::move(value);
    } else {
      rows_.emplace_back(key, std::move(value));
    }
    dirty_ = true;
  }
  // Keys of one app ("<id>/..."), for dropping files the portal no longer lists.
  std::vector<std::string> keysOf(const std::string& id) const {
    std::vector<std::string> keys;
    for (const auto& row : rows_) {
      if (row.first.compare(0, id.size() + 1, id + "/") == 0) keys.push_back(row.first);
    }
    return keys;
  }
  void erase(const std::string& key) {
    const auto it = find(key);
    if (it == rows_.end()) return;
    rows_.erase(it);
    dirty_ = true;
  }
  void save() const {
    if (!dirty_) return;
    std::string text;
    for (const auto& row : rows_) text += row.first + "\t" + row.second + "\n";
    Storage.mkdir("/TTL/System/Engine");
    HalFile file = Storage.open(path_, O_WRONLY | O_CREAT | O_TRUNC);
    if (file) file.write(reinterpret_cast<const uint8_t*>(text.data()), text.size());
  }

 private:
  using Rows = std::vector<std::pair<std::string, std::string>>;
  Rows::const_iterator find(const std::string& key) const {
    return std::find_if(rows_.begin(), rows_.end(), [&key](const auto& row) { return row.first == key; });
  }
  Rows::iterator find(const std::string& key) {
    return std::find_if(rows_.begin(), rows_.end(), [&key](const auto& row) { return row.first == key; });
  }
  const char* path_;
  Rows rows_;
  bool dirty_ = false;
};

// FNV-1a of a file's bytes and size, as hex: "changed since the last upload" without a copy.
std::string fileHash(const std::string& path) {
  HalFile file;
  if (!Storage.openFileForRead("TTL", path, file)) return {};
  uint8_t chunk[256];
  uint32_t hash = 2166136261u;
  for (int n = file.read(chunk, sizeof(chunk)); n > 0; n = file.read(chunk, sizeof(chunk))) {
    hash = tta::engine::fnv1a(chunk, static_cast<size_t>(n), hash);
  }
  return std::to_string(hash) + ":" + std::to_string(file.size());
}

// Out/ files of installed apps with "out.write" that changed since they were last sent.
void uploadAppOut(Sync& sync) {
  Ledger sent("/TTL/System/Engine/out.tsv");
  for (const tta::AppEntry& app : tta::scanApps()) {
    tta::Manifest manifest;
    if (!tta::readManifest(app.id, manifest) || (manifest.permissions & tta::kPermOutWrite) == 0) continue;
    for (const std::string& name : listNames(tta::appPath(app.id, "Out"), false)) {
      if (tta::isLocalOutName(name)) continue;  // "_" files stay on the device
      if (sync.stop() || !waitForHeap(sync.callbacks)) return sent.save();
      if (!tta::isSafeFileName(name)) continue;
      const std::string path = tta::appPath(app.id, "Out", name);
      const std::string key = std::string(app.id) + "/" + name;
      const std::string hash = fileHash(path);
      const std::string* last = sent.get(key);
      if (!hash.empty() && (!last || *last != hash) && putOut(sync, app.id, name, path)) sent.set(key, hash);
    }
  }
  sent.save();
}

bool sameDigest(const std::string& path, const std::string& hex) {
  uint8_t want[32];
  uint8_t got[32];
  return tta::parseHexDigest(hex, want) && tta::hashFile(path, got) && std::memcmp(want, got, sizeof(want)) == 0;
}

// Generic In delivery: the portal's In/ files for each installed app, sha256-checked. Only files this
// path delivered are ever removed (the ledger), so In/ files written by other code are left alone.
void pullAppIn(Sync& sync, const std::vector<tta::WantedApp>& wanted) {
  Ledger got("/TTL/System/Engine/in.tsv");
  for (const tta::WantedApp& app : wanted) {
    if (app.uninstall || !app.hasIn || !Storage.exists(tta::appPath(app.id, "System").c_str())) continue;
    Storage.mkdir(tta::appPath(app.id, "In").c_str());
    for (const tta::InFile& file : app.in) {
      if (sync.stop() || !waitForHeap(sync.callbacks)) return got.save();
      const std::string key = app.id + "/" + file.name;
      const std::string path = tta::appPath(app.id, "In", file.name);
      const std::string* last = got.get(key);
      if (last && *last == file.sha256 && Storage.exists(path.c_str())) continue;
      const std::string part = path + ".part";
      const auto result = HttpDownloader::downloadToFile(tta::appInUrl(sync.server, app.id, file.name), part, nullptr,
                                                         sync.callbacks.cancel, "", "", sync.headers(), false);
      sync.result.unauthorized = sync.result.unauthorized || result == HttpDownloader::UNAUTHORIZED;
      if (result == HttpDownloader::OK && sameDigest(part, file.sha256)) {
        Storage.remove(path.c_str());
        if (Storage.rename(part.c_str(), path.c_str())) got.set(key, file.sha256);
      } else {
        logLine("app " + app.id + ": In " + file.name + " failed");
      }
      Storage.remove(part.c_str());
    }
    for (const std::string& key : got.keysOf(app.id)) {
      const std::string name = key.substr(app.id.size() + 1);
      const bool listed =
          std::any_of(app.in.begin(), app.in.end(), [&name](const tta::InFile& f) { return f.name == name; });
      if (listed) continue;
      Storage.remove(tta::appPath(app.id, "In", name).c_str());
      got.erase(key);
    }
  }
  got.save();
}

// The account's UTC offset fills CrossPoint's timezone setting once, while the user never chose one
// (on boards without an RTC the setting is not shown on the device). Same clock everyone reads.
// Keeps only offers newer than what is on the device, so a finished update stops alerting at once.
void saveUpdates(const tta::Updates& offered, const std::vector<tta::AppEntry>& installed) {
  std::vector<ttl::TtlUpdate> updates;
  if (!offered.firmwareVersion.empty()) updates.push_back({'F', "", 0, offered.firmwareVersion, offered.firmwareNotes});
  for (const tta::AppOffer& offer : offered.apps) {
    const uint32_t local = localBuild(installed, offer.id);
    if (local > 0 && offer.build > local) updates.push_back({'A', offer.id, offer.build, offer.version, offer.notes});
  }
  ttl::ttlSaveUpdates(updates);
}

void applyTimezone(const int32_t tzMinutes) {
  if (tzMinutes == tta::kNoTimezone || SETTINGS.clockTimezone < timezones::count()) return;
  const TimezoneInfo* table = timezones::table();
  for (size_t i = 0; i < timezones::count(); ++i) {
    if (table[i].stdOffsetQ * 15 != tzMinutes) continue;
    SETTINGS.clockTimezone = static_cast<uint8_t>(i);
    SETTINGS.saveToFile();
    timezones::applyToClock();
    logLine("timezone " + std::string(table[i].name));
    return;
  }
}

// Device Removes the portal still lists for install: reported as removed, so the portal stops asking.
void report(Sync& sync, const std::vector<tta::WantedApp>& wanted, const apps::AppPrefs& prefs) {
  const std::vector<tta::AppEntry> installed = tta::scanApps();
  std::vector<tta::ReportApp> removed;
  for (const apps::AppPref& pref : prefs) {
    if (pref.removed && tta::wantsInstall(wanted, pref.id)) removed.push_back({pref.id, 0, "", true});
  }
  bool stale = !removed.empty();
  for (const tta::WantedApp& app : wanted) {
    const bool failed = std::any_of(sync.failures.begin(), sync.failures.end(),
                                    [&app](const tta::ReportApp& failure) { return failure.id == app.id; });
    stale = stale || tta::serverIsStale(app, localBuild(installed, app.id), failed);
  }
  if (!stale) return;
  std::vector<tta::ReportApp> rows(installed.size());
  std::transform(installed.begin(), installed.end(), rows.begin(),
                 [](const tta::AppEntry& app) { return tta::ReportApp{app.id, app.build, ""}; });
  for (const tta::ReportApp& failure : sync.failures) {
    const auto it =
        std::find_if(rows.begin(), rows.end(), [&failure](const tta::ReportApp& row) { return row.id == failure.id; });
    if (it != rows.end()) {
      it->error = failure.error;
    } else {
      rows.push_back(failure);
    }
  }
  rows.insert(rows.end(), removed.begin(), removed.end());
  if (!waitForHeap(sync.callbacks)) return logLine("apps: report skipped, low memory");
  std::string reply;
  int status = 0;
  HttpDownloader::postBody(tta::appReportUrl(sync.server), tta::buildReportJson(rows), "application/json",
                           sync.headers(), reply, &status);
  sync.result.unauthorized = sync.result.unauthorized || status == 401 || status == 403;
  if (status < 200 || status >= 300) logLine("apps: report failed (" + std::to_string(status) + ")");
}

}  // namespace

TtlAppSyncResult ttlRunAppSync(const TtlSyncCallbacks& callbacks, const std::string& token) {
  Sync sync{callbacks, token, TTL_STORE.serverUrl(), {}, {}};
  if (!waitForHeap(callbacks)) {
    logLine("apps: skipped, low memory " + heapHint());
    return sync.result;
  }
  const std::string leftovers = std::string(tta::kAppsRoot) + tta::kDownloadDir;
  if (Storage.exists(leftovers.c_str())) Storage.removeDir(leftovers.c_str());

  std::string payload;
  int status = 0;
  const ManifestFetch fetched = fetchManifest(tta::appListUrl(sync.server), token, payload, status, kMaxListBytes);
  std::vector<tta::WantedApp> wanted;
  apps::AppPrefs prefs = apps::loadPrefs();
  const std::string prefsBefore = apps::formatPrefs(prefs);
  tta::Updates offered;
  int32_t tzMinutes = tta::kNoTimezone;
  if (fetched == ManifestFetch::Unauthorized) {
    sync.result.unauthorized = true;
  } else if (fetched != ManifestFetch::Ok || !tta::parseWantedApps(payload, wanted, &tzMinutes, &offered)) {
    ++sync.result.failed;
    logLine("apps: list failed (" + std::to_string(status) + ")");
  } else {
    std::vector<tta::AppPin> pins = ttl::ttlLoadPins();
    if (!pins.empty() && tta::applyPins(wanted, offered, pins)) ttl::ttlSavePins(pins);
    std::vector<tta::AppEntry> installed = tta::scanApps();
    std::vector<const tta::WantedApp*> installs;
    // A removed mark is done once the portal stops asking for the app, or the app is back (inbox install).
    for (const apps::AppPref& pref : apps::AppPrefs(prefs)) {
      if (pref.removed && (!tta::wantsInstall(wanted, pref.id) || localBuild(installed, pref.id) > 0)) {
        apps::forgetApp(prefs, pref.id, false);
      }
    }
    for (const tta::WantedApp& app : wanted) {  // removals first: they free slots
      const bool folder = app.uninstall && Storage.exists((std::string(tta::kAppsRoot) + app.id).c_str());
      const apps::AppPref* pref = apps::findPref(prefs, app.id);
      switch (tta::planApp(app, localBuild(installed, app.id), folder, pref && pref->removed)) {
        case tta::SyncAction::Uninstall:
          if (!sync.stop()) uninstall(sync, app, prefs);
          break;
        case tta::SyncAction::Install:
          installs.push_back(&app);
          break;
        case tta::SyncAction::Blocked:
          sync.fail(app.id, "Needs a firmware update");
          break;
        case tta::SyncAction::Skip:
          break;
      }
    }
    for (size_t i = 0; i < installs.size() && !sync.stop(); ++i) {
      install(sync, *installs[i], static_cast<int>(i) + 1, static_cast<int>(installs.size()));
    }
    if (!installs.empty()) installed = tta::scanApps();
    saveUpdates(offered, installed);
  }
  payload.clear();
  payload.shrink_to_fit();

  applyTimezone(tzMinutes);
  if (!sync.stop()) pullAppIn(sync, wanted);
  tta::engine::onSync();  // counters + Out/stats.tsv before the uploads
  if (!sync.stop()) uploadAppOut(sync);
  if (!sync.stop()) uploadParkedOut(sync);  // before the report: that is what lets the portal forget a removal
  if (!sync.stop()) report(sync, wanted, prefs);
  if (apps::formatPrefs(prefs) != prefsBefore) apps::savePrefs(prefs);

  if (sync.result.changed > 0) {
    sync.result.message = std::to_string(sync.result.changed) + (sync.result.changed == 1 ? " app" : " apps");
  }
  logLine("apps: changed " + std::to_string(sync.result.changed) + " failed " + std::to_string(sync.result.failed));
  return sync.result;
}

#endif  // TTA_ENABLED
