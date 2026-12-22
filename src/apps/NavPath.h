// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>

// TTL navigation path (TTL layer): remembers where a News / Blogs screen was opened from, so Back travels the
// same way. Kept in RTC memory, so it survives the silent restart after a Sync run. A small stack of entries
// {screen, app, source, row}; the row is the selection to restore when coming back.
namespace apps {

enum class NavScreen : uint8_t {
  None = 0,
  HomeNews,   // Home page 2: News sources
  HomeBlogs,  // Home page 3: Blogs
  AppHome,    // the app's own sources list
};

struct NavEntry {
  NavScreen screen = NavScreen::None;
  uint8_t app = 0;  // 0 = news, 1 = blogs
  uint8_t source = 0;
  uint8_t row = 0;
};

inline constexpr uint8_t kNavDepth = 6;

struct NavStack {
  uint32_t magic;
  uint8_t depth;
  NavEntry entries[kNavDepth];
};

inline constexpr uint32_t kNavMagic = 0x4E415631;  // "NAV1"

// Pure stack operations (host-tested). A stack with a wrong magic is treated as empty.
void navClear(NavStack& stack);
bool navPush(NavStack& stack, const NavEntry& entry);
bool navPop(NavStack& stack, NavEntry& out);
const NavEntry* navTop(const NavStack& stack);

// The device's stack (RTC memory).
void navClear();
bool navPush(const NavEntry& entry);
bool navPop(NavEntry& out);
const NavEntry* navTop();

// App id <-> entry app number.
uint8_t navAppOf(const char* appId);
const char* navAppId(uint8_t app);

}  // namespace apps
