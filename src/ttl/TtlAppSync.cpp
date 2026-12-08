// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlAppSync.h"

#if TTA_ENABLED

#include <HalStorage.h>

#include <algorithm>
#include <vector>

#include "network/HttpDownloader.h"
#include "tta/TtaInstaller.h"
#include "tta/TtaLimits.h"
#include "tta/TtaRegistry.h"
#include "tta/TtaSyncPlan.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncNet.h"
#include "ttl/TtlSyncStore.h"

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

void uninstall(Sync& sync, const tta::WantedApp& wanted) {
  if (tta::uninstallApp(wanted.id)) {
    ++sync.result.changed;
    logLine("app removed " + wanted.id);
  } else {
    sync.fail(wanted.id, "Could not remove");
  }
}

// Every parked Out file goes up once; a file is deleted only after the portal answered 2xx.
void uploadParkedOut(Sync& sync) {
  const std::string root = std::string(tta::kAppsRoot) + tta::kPendingDir;
  for (const std::string& id : listNames(root, true)) {
    if (!tta::isSafeAppId(id)) continue;
    const std::string folder = tta::pendingPath(id);
    bool keep = false;
    for (const std::string& name : listNames(folder + "/Out", false)) {
      if (sync.stop() || !waitForHeap(sync.callbacks)) {
        keep = true;
        break;
      }
      const std::string path = folder + "/Out/" + name;
      std::string reply;
      int status = 0;
      const bool sent = tta::isSafeFileName(name) && HttpDownloader::putFile(tta::appOutUrl(sync.server, id, name),
                                                                             path, sync.headers(), reply, &status);
      sync.result.unauthorized = sync.result.unauthorized || status == 401 || status == 403;
      if (sent || !tta::isSafeFileName(name)) {
        Storage.remove(path.c_str());
      } else {
        keep = true;
        logLine("app " + id + ": Out " + name + " not sent (" + std::to_string(status) + ")");
      }
    }
    if (!keep) Storage.removeDir(folder.c_str());
  }
}

void report(Sync& sync, const std::vector<tta::WantedApp>& wanted) {
  const std::vector<tta::AppEntry> installed = tta::scanApps();
  bool stale = false;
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
  if (fetched == ManifestFetch::Unauthorized) {
    sync.result.unauthorized = true;
  } else if (fetched != ManifestFetch::Ok || !tta::parseWantedApps(payload, wanted)) {
    ++sync.result.failed;
    logLine("apps: list failed (" + std::to_string(status) + ")");
  } else {
    const std::vector<tta::AppEntry> installed = tta::scanApps();
    std::vector<const tta::WantedApp*> installs;
    for (const tta::WantedApp& app : wanted) {  // removals first: they free slots
      const bool folder = app.uninstall && Storage.exists((std::string(tta::kAppsRoot) + app.id).c_str());
      switch (tta::planApp(app, localBuild(installed, app.id), folder)) {
        case tta::SyncAction::Uninstall:
          if (!sync.stop()) uninstall(sync, app);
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
  }
  payload.clear();
  payload.shrink_to_fit();

  if (!sync.stop()) uploadParkedOut(sync);  // before the report: that is what lets the portal forget a removal
  if (!sync.stop()) report(sync, wanted);

  if (sync.result.changed > 0) {
    sync.result.message = std::to_string(sync.result.changed) + (sync.result.changed == 1 ? " app" : " apps");
  }
  logLine("apps: changed " + std::to_string(sync.result.changed) + " failed " + std::to_string(sync.result.failed));
  return sync.result;
}

#endif  // TTA_ENABLED
