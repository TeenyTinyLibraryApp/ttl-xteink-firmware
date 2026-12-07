// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <string>
#include <string_view>

// Safe install/update of one app folder (pure logic, host-tested with a power cut at every step).
// /TTL/System/Apps/<id>/ holds System/ (code), In/ and Out/ (data). An install stages the new System/
// as System.new, verifies it (the caller), then swaps: System -> System.bak, System.new -> System,
// remove System.bak. In/ and Out/ are never touched. A journal file (Apps/.swap, the app id) is set
// before anything is staged and cleared at the end, so a boot only has to look at that one file.
// After any power cut, recoverSwap() leaves the app as the complete old version or the complete new
// one (a first install: nothing, or the new one).
namespace tta {

inline constexpr const char* kSystemDir = "System";
inline constexpr const char* kStageDir = "System.new";
inline constexpr const char* kBackupDir = "System.bak";

// The five storage calls the swap needs. `name` is a folder inside Apps/<id>/.
class SwapFs {
 public:
  virtual ~SwapFs() = default;
  virtual bool exists(std::string_view id, const char* name) = 0;
  virtual bool rename(std::string_view id, const char* from, const char* to) = 0;  // `to` must not exist
  virtual bool removeDir(std::string_view id, const char* name) = 0;               // whole tree
  virtual bool setJournal(std::string_view id) = 0;
  virtual bool clearJournal() = 0;
  virtual bool journal(std::string& id) = 0;  // false when there is no journal
};

// Start of an install: recovers an earlier one, sets the journal and clears an old stage.
bool beginSwap(SwapFs& fs, std::string_view id);
// The stage (System.new) is complete and verified: swap it in. Returns false (old version kept) when
// a rename fails; the journal and stage are cleaned up.
bool commitSwap(SwapFs& fs, std::string_view id);
// Gives up an install before commitSwap (failed checks): removes the stage and the journal.
void abortSwap(SwapFs& fs, std::string_view id);
// Boot / before an install: finishes or undoes whatever the journal says. Returns false when a step
// failed (the journal stays, so the next boot retries).
bool recoverSwap(SwapFs& fs);

}  // namespace tta
