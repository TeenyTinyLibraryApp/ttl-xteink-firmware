// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string_view>

#include "tta/TtaVm.h"

// Host API v2 ("view_*", permission "view"): a firmware-drawn article list. The app keeps only
// cursor integers; the list data, the heavy SD work and the drawing stay in the firmware, outside
// the app's call budget (open/doc requests are served after the wasm export returns).
namespace tta {

enum ViewNav : int32_t { kViewStep = 0, kViewLongStep = 1, kViewSectionHop = 2, kViewNextUnread = 3, kViewNavCount };
enum ViewQuery : int32_t { kViewArticles = 0, kViewSource = 1, kViewSources = 2, kViewRow = 3, kViewQueryCount };

class ListView {
 public:
  virtual ~ListView() = default;
  // Load In/<index> (TSV: filename, source, section, title[, lang]) and restore the cursor.
  // Deferred: served after the current export returns.
  virtual void openList(std::string_view index, int32_t source, int32_t row) = 0;
  virtual void navigate(ViewNav kind, int32_t direction) = 0;  // direction -1 or +1
  virtual int32_t query(ViewQuery which) const = 0;
  virtual void openDocument() = 0;  // the focused article in the normal reader (deferred)
  virtual bool refreshFeed() = 0;   // Deliver Now for the app's feed (deferred); false = the app has none
};

// The imports (TtaHost.cpp links them into the table). All return -1 on bad arguments.
int32_t viewOpen(HostCall& call, const int32_t* args);     // (name, len, source, row)
int32_t viewNav(HostCall& call, const int32_t* args);      // (kind, direction)
int32_t viewGet(HostCall& call, const int32_t* args);      // (which)
int32_t viewDoc(HostCall& call, const int32_t* args);      // ()
int32_t viewShow(HostCall& call, const int32_t* args);     // () records the list on screen
int32_t viewRefresh(HostCall& call, const int32_t* args);  // () core 3: Deliver Now (News only)

}  // namespace tta
