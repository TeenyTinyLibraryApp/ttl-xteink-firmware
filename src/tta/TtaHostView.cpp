// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaHost.h"
#include "tta/TtaLimits.h"
#include "tta/TtaView.h"

namespace tta {
namespace {

HostState& stateOf(const HostCall& call) { return *static_cast<HostState*>(call.user); }

}  // namespace

int32_t viewOpen(HostCall& call, const int32_t* a) {
  const char* name = call.span(a[0], a[1]);
  ListView* view = stateOf(call).view;
  if (!name || !view) return -1;
  const std::string_view index(name, static_cast<size_t>(a[1]));
  if (!isSafeFileName(index)) return -1;
  view->openList(index, a[2], a[3]);
  return 0;
}

// cppcheck-suppress constParameterReference ; must match HostFn
int32_t viewNav(HostCall& call, const int32_t* a) {
  ListView* view = stateOf(call).view;
  if (!view || a[0] < 0 || a[0] >= kViewNavCount || a[1] == 0) return -1;
  view->navigate(static_cast<ViewNav>(a[0]), a[1] < 0 ? -1 : 1);
  return 0;
}

// cppcheck-suppress constParameterReference ; must match HostFn
int32_t viewGet(HostCall& call, const int32_t* a) {
  const ListView* view = stateOf(call).view;
  if (!view || a[0] < 0 || a[0] >= kViewQueryCount) return -1;
  return view->query(static_cast<ViewQuery>(a[0]));
}

// cppcheck-suppress constParameterReference ; must match HostFn
int32_t viewDoc(HostCall& call, const int32_t*) {
  ListView* view = stateOf(call).view;
  if (!view) return -1;
  view->openDocument();
  return 0;
}

// cppcheck-suppress constParameterReference ; must match HostFn
int32_t viewShow(HostCall& call, const int32_t*) {
  return stateOf(call).list.add(DrawOp::View, 0, 0, nullptr, 0) ? 0 : -1;
}

// cppcheck-suppress constParameterReference ; must match HostFn
int32_t viewRefresh(HostCall& call, const int32_t*) {
  ListView* view = stateOf(call).view;
  return view && view->refreshFeed() ? 0 : -1;
}

}  // namespace tta
