// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaSwap.h"

#include "tta/TtaLimits.h"

namespace tta {
namespace {

bool removeIfPresent(SwapFs& fs, const std::string_view id, const char* name) {
  return !fs.exists(id, name) || fs.removeDir(id, name);
}

}  // namespace

bool beginSwap(SwapFs& fs, const std::string_view id) {
  if (!isSafeAppId(id) || !recoverSwap(fs)) return false;
  return fs.setJournal(id) && removeIfPresent(fs, id, kStageDir);
}

void abortSwap(SwapFs& fs, const std::string_view id) {
  removeIfPresent(fs, id, kStageDir);
  fs.clearJournal();
}

bool commitSwap(SwapFs& fs, const std::string_view id) {
  const bool hadOld = fs.exists(id, kSystemDir);
  if (hadOld && !fs.rename(id, kSystemDir, kBackupDir)) {  // nothing moved yet
    abortSwap(fs, id);
    return false;
  }
  if (!fs.rename(id, kStageDir, kSystemDir)) {
    if (hadOld) fs.rename(id, kBackupDir, kSystemDir);  // put the old version back
    abortSwap(fs, id);
    return false;
  }
  // The new version is live. If the cleanup is cut or fails, the journal stays and the next
  // recoverSwap() finishes it.
  if (removeIfPresent(fs, id, kBackupDir)) fs.clearJournal();
  return true;
}

bool recoverSwap(SwapFs& fs) {
  std::string id;
  if (!fs.journal(id)) return true;  // idle: nothing to do
  bool ok = true;
  if (isSafeAppId(id)) {
    if (!fs.exists(id, kSystemDir) && fs.exists(id, kBackupDir)) {
      ok = fs.rename(id, kBackupDir, kSystemDir);  // cut between the two renames: old version back
    } else {
      ok = removeIfPresent(fs, id, kBackupDir);  // cut after the swap: new version stays
    }
    ok = removeIfPresent(fs, id, kStageDir) && ok;
  }
  return ok && fs.clearJournal();
}

}  // namespace tta
