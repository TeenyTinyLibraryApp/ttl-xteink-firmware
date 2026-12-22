// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>

// Home's four screens, left to right (the value is the dot). Pure, host-tested (apps/NavPath.cpp).
namespace apps {

enum class HomePage : uint8_t { Menu, Reading, News, Blogs };
inline constexpr int kHomePages = 4;

// The screen after a long Left/Right press or a swipe; the ends stop.
HomePage pageAfterHold(HomePage page, bool right);

}  // namespace apps
