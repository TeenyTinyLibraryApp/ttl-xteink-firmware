// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlRedesignUi.h"

#include <BoardConfig.h>
#include <GfxRenderer.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "apps/AppIcon.h"
#include "components/HeaderBackTapTarget.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace ttl::ui {
namespace {

constexpr int kTitleFont = UI_12_FONT_ID;
constexpr int kBodyFont = UI_10_FONT_ID;
constexpr int kSmallFont = SMALL_FONT_ID;

void centredText(const GfxRenderer& r, const int font, const int x, const int w, const int y, const char* text,
                 const EpdFontFamily::Style style) {
  if (!text || !text[0]) return;
  const int tw = r.getTextWidth(font, text, style);
  r.drawText(font, x + (w - tw) / 2, y, text, true, style);
}

}  // namespace

bool touchBoard() { return BoardConfig::hasTouch(); }

int contentBottom(const GfxRenderer& renderer) {
  if (touchBoard()) return renderer.getScreenHeight() - 12;
  return renderer.getScreenHeight() - kHintHeight;
}

void ditherFill(const GfxRenderer& renderer, const int x, const int y, const int w, const int h) {
  renderer.fillRectDither(x, y, w, h, Color::DarkGray);
}

void drawStatusStrip(const GfxRenderer& renderer) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), kStatusBottom - metrics.topPadding},
                 nullptr, nullptr, false);
}

int drawHeader(const GfxRenderer& renderer, const char* title, const char* meta, const bool backArrow) {
  const int width = renderer.getScreenWidth();
  int x = kSide;
  if (touchBoard() && backArrow) {
    // Pro: 48x48 back arrow box in the header (wired to Back in the Pro stage).
    constexpr int box = 48;
    const int by = kStatusBottom + (kHeaderBottom - kStatusBottom - box) / 2 - 2;
    renderer.drawRect(x, by, box, box, true);
    const int cx = x + box / 2;
    const int cy = by + box / 2;
    renderer.drawLine(cx - 9, cy, cx + 9, cy, 2, true);
    renderer.drawLine(cx - 9, cy, cx - 2, cy - 7, 2, true);
    renderer.drawLine(cx - 9, cy, cx - 2, cy + 7, 2, true);
    // A tap on the arrow is Button::Back (MappedInputManager folds HeaderBackTapTarget hits into Back).
    HeaderBackTapTarget::set(x, by, box, box);
    x += box + 12;
  }
  int right = width - kSide;
  if (meta && meta[0]) {
    const int mw = renderer.getTextWidth(kBodyFont, meta, EpdFontFamily::BOLD);
    renderer.drawText(kBodyFont, right - mw, kStatusBottom + 26, meta, true, EpdFontFamily::BOLD);
    right -= mw + 12;
  }
  if (title && title[0]) {
    const int font = hasTamil(title) ? kTitleFont : NOTOSANS_18_FONT_ID;
    const std::string t = renderer.truncatedText(font, title, right - x, EpdFontFamily::BOLD);
    const int lh = renderer.getLineHeight(font);
    renderer.drawText(font, x, kStatusBottom + (kHeaderBottom - kStatusBottom - lh) / 2 - 2, t.c_str(), true,
                      EpdFontFamily::BOLD);
  }
  if (touchBoard() && !backArrow) HeaderBackTapTarget::clear();
  renderer.fillRect(kSide, kHeaderBottom - 4, width - 2 * kSide, 2, true);
  return kHeaderBottom + 4;
}

void drawHintBar(const GfxRenderer& renderer, const Hint& b1, const Hint& b2, const Hint& b3, const Hint& b4) {
  if (touchBoard()) return;
  const int width = renderer.getScreenWidth();
  const int top = renderer.getScreenHeight() - kHintHeight;
  renderer.fillRect(0, top, width, kHintHeight, false);
  renderer.fillRect(0, top, width, 2, true);
  const Hint hints[4] = {b1, b2, b3, b4};
  const int cellW = width / 4;
  const int lh = renderer.getLineHeight(kBodyFont);
  const int sh = renderer.getLineHeight(kSmallFont);
  for (int i = 0; i < 4; ++i) {
    const int x = i * cellW;
    const int w = i == 3 ? width - x : cellW;
    if (i > 0) renderer.drawLine(x, top + 2, x, top + kHintHeight, true);
    if (!hints[i].label || !hints[i].label[0]) continue;
    const char* label = hints[i].label;
    if (std::strcmp(label, "« Back") == 0 || std::strncmp(label, "«", 2) == 0) label = "Back";
    // Lists move with Up/Down; name them consistently instead of Prev/Next.
    if (std::strcmp(label, "Prev") == 0) label = "Up";
    if (std::strcmp(label, "Next") == 0) label = "Down";
    const bool hold = hints[i].hold && hints[i].hold[0];
    const int block = hold ? lh + sh : lh;
    const int y = top + 2 + (kHintHeight - 2 - block) / 2;
    centredText(renderer, kBodyFont, x, w, y, label, EpdFontFamily::BOLD);
    if (hold) centredText(renderer, kSmallFont, x, w, y + lh, hints[i].hold, EpdFontFamily::REGULAR);
  }
}

void drawIconBox(const GfxRenderer& renderer, const int x, const int y, const uint8_t* bits, const int box) {
  renderer.fillRect(x, y, box, box, false);
  renderer.drawRect(x, y, box, box, true);
  if (bits) {
    apps::drawIconBits(renderer, x + (box - apps::kIconSize) / 2, y + (box - apps::kIconSize) / 2, bits);
  }
}

void drawChevron(const GfxRenderer& renderer, const int x, const int cy) {
  renderer.drawLine(x, cy - 7, x + 6, cy, 2, true);
  renderer.drawLine(x + 6, cy, x, cy + 7, 2, true);
}

int drawRow(const GfxRenderer& renderer, const int x, const int y, const int w, const int h, const Row& row) {
  if (row.selected) ditherFill(renderer, x, y, w, h);
  if (row.divider && !row.selected) renderer.drawLine(x, y + h - 1, x + w, y + h - 1, true);
  int tx = x + 10;
  if (row.icon) {
    drawIconBox(renderer, tx, y + (h - kIconBox) / 2, row.icon);
    tx += kIconBox + 14;
  }
  int right = x + w - 10;
  if (row.chevron) {
    drawChevron(renderer, right - 8, y + h / 2);
    right -= 22;
  }
  if (row.badge && row.badge[0]) {
    const int bw = std::max(34, renderer.getTextWidth(kBodyFont, row.badge, EpdFontFamily::BOLD) + 16);
    const int bx = right - bw;
    const int by = y + (h - 28) / 2;
    renderer.fillRect(bx, by, bw, 28, false);
    renderer.drawRect(bx, by, bw, 28, true);
    centredText(renderer, kBodyFont, bx, bw, by + (28 - renderer.getLineHeight(kBodyFont)) / 2, row.badge,
                EpdFontFamily::BOLD);
    right = bx - 10;
  }
  if (row.value && row.value[0]) {
    const int vw = renderer.getTextWidth(kBodyFont, row.value);
    renderer.drawText(kBodyFont, right - vw, y + (h - renderer.getLineHeight(kBodyFont)) / 2, row.value, true);
    right -= vw + 10;
  }
  const int textW = std::max(0, right - tx);
  const int titleH = renderer.getLineHeight(kTitleFont);
  const int subH = renderer.getLineHeight(kBodyFont);
  const bool sub = row.subtitle && row.subtitle[0];
  int ty = y + (h - (sub ? titleH + subH : titleH)) / 2;
  if (row.title) {
    const std::string t = renderer.truncatedText(kTitleFont, row.title, textW, EpdFontFamily::BOLD);
    if (row.selected)
      renderer.fillRect(tx - 2, ty, renderer.getTextWidth(kTitleFont, t.c_str(), EpdFontFamily::BOLD) + 4, titleH,
                        false);
    renderer.drawText(kTitleFont, tx, ty, t.c_str(), true, EpdFontFamily::BOLD);
  }
  if (sub) {
    const std::string full = row.subtitle;
    const bool fits = renderer.getTextWidth(kBodyFont, full.c_str()) <= textW;
    // Tall rows wrap a long subtitle onto two lines instead of truncating it.
    if (!fits && h >= titleH + 2 * subH) {
      size_t cut = full.size();
      while (cut > 0 && renderer.getTextWidth(kBodyFont, full.substr(0, cut).c_str()) > textW) {
        const size_t sp = full.rfind(' ', cut - 1);
        if (sp == std::string::npos || sp == 0) {
          cut = 0;
          break;
        }
        cut = sp;
      }
      if (cut == 0) cut = full.size();
      const std::string l1 = full.substr(0, cut);
      size_t rest = cut;
      while (rest < full.size() && full[rest] == ' ') ++rest;
      const std::string l2 = renderer.truncatedText(kBodyFont, full.substr(rest).c_str(), textW);
      // Erase the single-line title and subtitle drawn above, only as wide as they were.
      const std::string t0 = renderer.truncatedText(kTitleFont, row.title ? row.title : "", textW, EpdFontFamily::BOLD);
      const std::string s0 = renderer.truncatedText(kBodyFont, full.c_str(), textW);
      const int ew = std::max(renderer.getTextWidth(kTitleFont, t0.c_str(), EpdFontFamily::BOLD),
                              renderer.getTextWidth(kBodyFont, s0.c_str()));
      renderer.fillRect(tx - 2, y + 2, ew + 4, h - 4, false);
      ty = y + (h - (titleH + 2 * subH)) / 2;
      if (row.title) {
        const std::string t = renderer.truncatedText(kTitleFont, row.title, textW, EpdFontFamily::BOLD);
        renderer.fillRect(tx - 2, ty, renderer.getTextWidth(kTitleFont, t.c_str(), EpdFontFamily::BOLD) + 4, titleH,
                          false);
        renderer.drawText(kTitleFont, tx, ty, t.c_str(), true, EpdFontFamily::BOLD);
      }
      renderer.drawText(kBodyFont, tx, ty + titleH, l1.c_str(), true);
      renderer.drawText(kBodyFont, tx, ty + titleH + subH, l2.c_str(), true);
      return h;
    }
    const std::string s = renderer.truncatedText(kBodyFont, full.c_str(), textW);
    if (row.selected)
      renderer.fillRect(tx - 2, ty + titleH, renderer.getTextWidth(kBodyFont, s.c_str()) + 4, subH, false);
    renderer.drawText(kBodyFont, tx, ty + titleH, s.c_str(), true);
  }
  return h;
}

int drawSectionLabel(const GfxRenderer& renderer, const int x, const int y, const char* label) {
  renderer.drawText(kSmallFont, x + 4, y, label, true, EpdFontFamily::BOLD);
  return renderer.getLineHeight(kSmallFont) + 6;
}

void drawProgress(const GfxRenderer& renderer, const int x, const int y, const int w, const int h, const int pct) {
  renderer.fillRect(x, y, w, h, false);
  renderer.drawRect(x, y, w, h, true);
  const int fill = (w - 2) * std::clamp(pct, 0, 100) / 100;
  if (fill <= 0) return;
  if (h >= 16) {
    ditherFill(renderer, x + 1, y + 1, fill, h - 2);
    renderer.drawLine(x + 1 + fill, y, x + 1 + fill, y + h - 1, true);
  } else {
    renderer.fillRect(x + 1, y + 1, fill, h - 2, true);
  }
}

void drawButton(const GfxRenderer& renderer, const int x, const int y, const int w, const int h, const char* label,
                const bool focused) {
  renderer.fillRect(x, y, w, h, false);
  if (focused) ditherFill(renderer, x, y, w, h);
  renderer.drawRect(x, y, w, h, 2, true);
  centredText(renderer, kTitleFont, x, w, y + (h - renderer.getLineHeight(kTitleFont)) / 2, label, EpdFontFamily::BOLD);
}

int actionButtonsTop(const GfxRenderer& renderer) { return renderer.getScreenHeight() - 24 - 56 - 16; }

int drawActionButtons(const GfxRenderer& renderer, const char* left, const char* right, const bool rightPrimary) {
  const int width = renderer.getScreenWidth();
  const int y = renderer.getScreenHeight() - 24 - 56;
  const bool l = left && left[0];
  const bool r = right && right[0];
  if (!l && !r) return y;
  const int gap = 16;
  const int w = (width - 2 * kSide - gap) / 2;
  auto paint = [&](int x, int bw, const char* label, bool primary) {
    if (primary) {
      renderer.fillRect(x, y, bw, 56, true);
    } else {
      renderer.fillRect(x, y, bw, 56, false);
      renderer.drawRect(x, y, bw, 56, 2, true);
    }
    centredText(renderer, kTitleFont, x, bw, y + (56 - renderer.getLineHeight(kTitleFont)) / 2, label,
                EpdFontFamily::BOLD);
    if (primary) {
      // centredText draws black; repaint the label white on a filled button.
      const int tw = renderer.getTextWidth(kTitleFont, label, EpdFontFamily::BOLD);
      renderer.drawText(kTitleFont, x + (bw - tw) / 2, y + (56 - renderer.getLineHeight(kTitleFont)) / 2, label, false,
                        EpdFontFamily::BOLD);
    }
  };
  if (l && r) {
    paint(kSide, w, left, false);
    paint(kSide + w + gap, w, right, rightPrimary);
  } else {
    paint((width - w) / 2, w, l ? left : right, r && rightPrimary);
  }
  return y;
}

void drawSteps(const GfxRenderer& renderer, const int x, const int y, const int w, const int current,
               const bool allDone) {
  static constexpr const char* kLabels[4] = {"Wi-Fi", "Library", "Apps", "Done"};
  static constexpr const char* kNums[4] = {"1", "2", "3", "4"};
  const int slot = w / 4;
  constexpr int kR = 16;
  const int cy = y + kR;
  for (int i = 0; i < 3; ++i) {
    const int cx = x + slot * i + slot / 2;
    const bool passed = allDone || i < current;
    if (passed) {
      renderer.fillRect(cx + kR + 4, cy - 1, slot - 2 * kR - 8, 3, true);
    } else {
      for (int px = cx + kR + 4; px < cx + slot - kR - 4; px += 4) renderer.fillRect(px, cy - 1, 2, 2, true);
    }
  }
  for (int i = 0; i < 4; ++i) {
    const int cx = x + slot * i + slot / 2;
    const bool done = allDone || i < current;
    const bool active = !allDone && i == current;
    renderer.fillRoundedRect(cx - kR - 2, cy - kR - 2, 2 * kR + 4, 2 * kR + 4, kR + 2, Color::White);
    if (done) {
      renderer.fillRoundedRect(cx - kR, cy - kR, 2 * kR, 2 * kR, kR, Color::Black);
      renderer.drawLine(cx - 7, cy, cx - 2, cy + 5, 3, false);
      renderer.drawLine(cx - 2, cy + 5, cx + 7, cy - 5, 3, false);
    } else {
      renderer.drawRoundedRect(cx - kR, cy - kR, 2 * kR, 2 * kR, active ? 3 : 2, kR, true);
      centredText(renderer, kBodyFont, cx - kR, 2 * kR, cy - 9, kNums[i],
                  active ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR);
    }
    centredText(renderer, kSmallFont, x + slot * i, slot, cy + kR + 6, kLabels[i],
                active ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR);
  }
}

void drawHeroMark(const GfxRenderer& renderer, const int cx, const int y, const bool ok, const int box) {
  const int x = cx - box / 2;
  if (ok) {
    renderer.fillRoundedRect(x, y, box, box, 10, Color::Black);
    renderer.drawLine(cx - 16, y + 37, cx - 5, y + 49, 5, false);
    renderer.drawLine(cx - 5, y + 49, cx + 18, y + 23, 5, false);
  } else {
    renderer.drawRoundedRect(x, y, box, box, 3, 10, true);
    const int top = y + 14;
    const int bot = y + box - 16;
    const int half = box / 2 - 16;
    renderer.drawLine(cx, top, cx - half, bot, 3, true);
    renderer.drawLine(cx, top, cx + half, bot, 3, true);
    renderer.drawLine(cx - half, bot, cx + half, bot, 3, true);
    renderer.fillRect(cx - 1, top + 12, 3, (bot - top) / 2 - 4, true);
    renderer.fillRect(cx - 1, bot - 8, 3, 3, true);
  }
}

int drawDetailRow(const GfxRenderer& renderer, const int x, const int y, const int w, const char* label,
                  const char* value) {
  renderer.drawText(kBodyFont, x, y + 8, label);
  if (value && *value) {
    const int vw = renderer.getTextWidth(kBodyFont, value, EpdFontFamily::BOLD);
    renderer.drawText(kBodyFont, x + w - vw, y + 8, value, true, EpdFontFamily::BOLD);
  }
  renderer.drawLine(x, y + 40, x + w, y + 40, true);
  return 41;
}

void formatBytes(char* out, const size_t n, const size_t bytes) {
  if (bytes >= 1024 * 1024) {
    snprintf(out, n, "%u.%u MB", static_cast<unsigned>(bytes >> 20),
             static_cast<unsigned>(((bytes & 0xFFFFF) * 10) >> 20));
  } else {
    snprintf(out, n, "%u KB", static_cast<unsigned>((bytes + 512) / 1024));
  }
}

bool hasTamil(const char* text) {
  if (!text) return false;
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; ++p) {
    // Tamil block U+0B80..U+0BFF is UTF-8 E0 AE 80 .. E0 AF BF.
    if (p[0] == 0xE0 && (p[1] == 0xAE || p[1] == 0xAF)) return true;
  }
  return false;
}

}  // namespace ttl::ui
