// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/NavPath.h"

#include <cstring>

#include "apps/HomePages.h"

#ifndef RTC_NOINIT_ATTR
#define RTC_NOINIT_ATTR
#endif

namespace apps {

namespace {
void fix(NavStack& stack) {
  if (stack.magic != kNavMagic || stack.depth > kNavDepth) {
    stack.magic = kNavMagic;
    stack.depth = 0;
  }
}
}  // namespace

void navClear(NavStack& stack) {
  stack.magic = kNavMagic;
  stack.depth = 0;
}

bool navPush(NavStack& stack, const NavEntry& entry) {
  fix(stack);
  if (stack.depth >= kNavDepth) {  // drop the oldest
    for (uint8_t i = 1; i < kNavDepth; ++i) stack.entries[i - 1] = stack.entries[i];
    stack.depth = kNavDepth - 1;
  }
  stack.entries[stack.depth++] = entry;
  return true;
}

bool navPop(NavStack& stack, NavEntry& out) {
  fix(stack);
  if (stack.depth == 0) return false;
  out = stack.entries[--stack.depth];
  return true;
}

const NavEntry* navTop(const NavStack& stack) {
  if (stack.magic != kNavMagic || stack.depth == 0 || stack.depth > kNavDepth) return nullptr;
  return &stack.entries[stack.depth - 1];
}

namespace {
// RTC_NOINIT memory survives restarts and deep sleep, not power loss (then the magic check empties it).
RTC_NOINIT_ATTR NavStack gNav;
}  // namespace

void navClear() { navClear(gNav); }
bool navPush(const NavEntry& entry) { return navPush(gNav, entry); }
bool navPop(NavEntry& out) { return navPop(gNav, out); }
const NavEntry* navTop() { return navTop(gNav); }

uint8_t navAppOf(const char* appId) { return appId && std::strcmp(appId, "blogs") == 0 ? 1 : 0; }
const char* navAppId(const uint8_t app) { return app == 1 ? "blogs" : "news"; }

HomePage pageAfterHold(const HomePage page, const bool right) {
  const int at = static_cast<int>(page);
  const int next = right ? at + 1 : at - 1;
  if (next < 0 || next >= kHomePages) return page;  // the ends stop
  return static_cast<HomePage>(next);
}

}  // namespace apps
