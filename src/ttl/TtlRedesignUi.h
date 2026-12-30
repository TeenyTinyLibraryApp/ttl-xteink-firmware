// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <cstdint>

class GfxRenderer;

// TTL redesign shared drawing kit (UI-only stage). Every redesigned screen draws its chrome through these
// helpers so rows, icons, headers and the hint bar look the same everywhere. Board differences live here:
// touch boards (X4 Pro) draw no hint bar and show a header back arrow instead.
namespace ttl::ui {

inline constexpr int kSide = 20;  // content side padding
inline constexpr int kStatusBottom = 30;
inline constexpr int kHeaderBottom = 92;  // status strip + 62 px title band
inline constexpr int kHintHeight = 58;
inline constexpr int kIconBox = 40;    // 32 px icon inside a matching square box
inline constexpr int kRowHeight = 64;  // two-line row
inline constexpr int kShortRowHeight = 56;

bool touchBoard();
// Top of the bottom hint band (touch boards: near the bottom edge).
int contentBottom(const GfxRenderer& renderer);

// 25 % dotted dark-grey fill: the one selection pattern.
void ditherFill(const GfxRenderer& renderer, int x, int y, int w, int h);

// Battery / clock strip only (drawn by the theme header with no title).
void drawStatusStrip(const GfxRenderer& renderer);
// Large title under the status strip, optional right-aligned meta, 2 px rule. Touch boards get a back arrow.
// Returns the y where content starts.
int drawHeader(const GfxRenderer& renderer, const char* title, const char* meta = nullptr, bool backArrow = true);

struct Hint {
  const char* label = nullptr;
  const char* hold = nullptr;  // second, smaller line ("Hold: ...")
};
// Four-cell hint bar with a top rule and vertical dividers. No-op on touch boards.
void drawHintBar(const GfxRenderer& renderer, const Hint& b1, const Hint& b2, const Hint& b3, const Hint& b4);

// 32 px icon bits centred in a 40 px square outline (white fill so a dither behind stays clear).
void drawIconBox(const GfxRenderer& renderer, int x, int y, const uint8_t* bits, int box = kIconBox);
void drawChevron(const GfxRenderer& renderer, int x, int cy);

struct Row {
  const char* title = nullptr;
  const char* subtitle = nullptr;
  const char* value = nullptr;    // right-aligned text
  const uint8_t* icon = nullptr;  // 32 px bits, drawn in a square box
  bool chevron = false;
  bool selected = false;
  bool divider = true;
  const char* badge = nullptr;  // small outlined count box on the right
};
// Draws one row; returns its height.
int drawRow(const GfxRenderer& renderer, int x, int y, int w, int h, const Row& row);

// Small uppercase section label. Returns the height used.
int drawSectionLabel(const GfxRenderer& renderer, int x, int y, const char* label);

// Outlined progress bar; filled part is solid when thin, dithered when tall.
void drawProgress(const GfxRenderer& renderer, int x, int y, int w, int h, int pct);

// Outlined button with centred label; dithered when focused.
void drawButton(const GfxRenderer& renderer, int x, int y, int w, int h, const char* label, bool focused);
// Touch boards: one or two 56 px action buttons at the bottom (the actions the X4 hint bar names).
// rightPrimary fills the right button black. Returns the y of the button row top.
int drawActionButtons(const GfxRenderer& renderer, const char* left, const char* right, bool rightPrimary = true);
// Touch boards: bottom of the area above the action buttons.
int actionButtonsTop(const GfxRenderer& renderer);

// Sync step strip: Wi-Fi, Library, Apps, Done. current = 0..3, done marks all finished.
void drawSteps(const GfxRenderer& renderer, int x, int y, int w, int current, bool allDone = false);

bool hasTamil(const char* text);

// Big status mark in a square: a tick on a filled square (ok) or an outlined warning triangle.
void drawHeroMark(const GfxRenderer& renderer, int cx, int y, bool ok, int box = 72);
// Label left, bold value right, thin rule under. Returns the row height used.
int drawDetailRow(const GfxRenderer& renderer, int x, int y, int w, const char* label, const char* value);
// Human size, e.g. "1.2 MB" / "640 KB".
void formatBytes(char* out, size_t n, size_t bytes);

}  // namespace ttl::ui
