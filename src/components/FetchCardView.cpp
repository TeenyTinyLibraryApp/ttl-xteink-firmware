// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "components/FetchCardView.h"

#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalStorage.h>

#include <algorithm>
#include <iterator>
#include <vector>

#include "fontIds.h"
#include "ttl/TtlScriptFont.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncLog.h"

namespace {

constexpr int kMargin = 20;
constexpr int kGap = 6;
constexpr int kLogoSize = 32;
constexpr size_t kMaxNoted = 24;

// Why a card's logo did not draw, logged once per logo per boot so one run tells "never downloaded"
// from "unreadable" in the sync log ("logo <file>: <why>").
void noteLogoMiss(const std::string& path, const char* why) {
  static std::vector<std::string> noted;
  const std::string logoId = path.substr(path.find_last_of('/') + 1);
  if (noted.size() >= kMaxNoted || std::find(noted.begin(), noted.end(), logoId) != noted.end()) return;
  noted.push_back(logoId);
  ttlAppendSyncLog("logo " + logoId + ": " + why);
}

// The card's logo (1-bit BMP streamed from SD, never PNG/JPG); returns true when drawn.
bool drawLogo(const GfxRenderer& renderer, const std::string& path, const int x, const int y, const int size) {
  if (path.empty()) return false;
  if (!Storage.exists(path.c_str())) {
    noteLogoMiss(path, "not on card");
    return false;
  }
  HalFile file;
  if (!Storage.openFileForRead("TTL", path.c_str(), file)) {
    noteLogoMiss(path, "open failed");
    return false;
  }
  bool drawn = false;
  {
    Bitmap bitmap(file);
    const auto parsed = bitmap.parseHeaders();
    if (parsed != BmpReaderError::Ok) {
      noteLogoMiss(path, Bitmap::errorToString(parsed));
    } else if (bitmap.getWidth() > kLogoSize * 2 || bitmap.getHeight() > kLogoSize * 2) {
      noteLogoMiss(path, "too big");
    } else {
      drawn = renderer.drawBitmap(bitmap, x, y, size, size);
      if (!drawn) noteLogoMiss(path, "draw failed");
    }
  }
  file.close();
  return drawn;
}

// Draws wrapped lines centred in [x, x + width); returns the y below them.
int drawCentred(const GfxRenderer& renderer, const int font, const std::vector<std::string>& lines, const int x,
                const int width, int y, const EpdFontFamily::Style style) {
  const int lineH = renderer.getLineHeight(font);
  for (const auto& line : lines) {
    const int lineW = std::min(width, renderer.getTextWidth(font, line.c_str(), style));
    renderer.drawText(font, x + (width - lineW) / 2, y, line.c_str(), true, style);
    y += lineH;
  }
  return y;
}

std::vector<std::string> wrap(const GfxRenderer& renderer, const int font, const std::string& text, const int width,
                              const int maxLines, const EpdFontFamily::Style style) {
  if (text.empty() || maxLines <= 0) return {};
  return renderer.wrappedText(font, text.c_str(), width, maxLines, style);
}

}  // namespace

void drawFetchCard(const GfxRenderer& renderer, const int x, const int y, const int width, const int height,
                   const TtlFetchCard& card) {
  const int textX = x + kMargin;
  const int textW = std::max(1, width - kMargin * 2);
  int cy = y + 16;

  // Masthead: logo centred above the centred source name.
  if (drawLogo(renderer, card.logo, x + (width - kLogoSize) / 2, cy, kLogoSize)) cy += kLogoSize + kGap;
  cy = drawCentred(renderer, UI_12_FONT_ID, wrap(renderer, UI_12_FONT_ID, card.caption, textW, 1, EpdFontFamily::BOLD),
                   textX, textW, cy, EpdFontFamily::BOLD) +
       kGap * 2;

  // Text: the app's big word big, the rest small ("THREE WEEKS OF" / "HELL").
  const bool tamil = ttl::ttlNeedsTamilFont(card.lang, card.before + card.big + card.after);
  int bigFont = tamil ? UI_12_FONT_ID : NOTOSANS_18_FONT_ID;
  auto bigStyle = EpdFontFamily::BOLD;
  if (const int reader = tamil ? ttl::ttlTamilReaderFontId() : 0;
      reader != 0 && renderer.getLineHeight(reader) > renderer.getLineHeight(UI_12_FONT_ID)) {
    bigFont = reader;  // the Tamil reader font is already loaded: no extra RAM
    bigStyle = EpdFontFamily::REGULAR;
  }
  const auto bigLines = wrap(renderer, bigFont, card.big, textW, 1, bigStyle);
  const int bigH = bigLines.empty() ? 0 : renderer.getLineHeight(bigFont) + kGap * 2;

  static constexpr int kLatinRest[] = {NOTOSANS_14_FONT_ID, NOTOSANS_12_FONT_ID};
  static constexpr int kTamilRest[] = {UI_12_FONT_ID};
  const int* rest = tamil ? kTamilRest : kLatinRest;
  const int last = tamil ? 0 : static_cast<int>(std::size(kLatinRest)) - 1;
  constexpr auto kRestStyle = EpdFontFamily::REGULAR;
  const int areaH = std::max(1, y + height - 8 - cy);
  for (int tier = 0;; ++tier) {
    const int font = rest[tier];
    const int lineH = std::max(1, renderer.getLineHeight(font));
    const int maxLines = std::max(1, (areaH - bigH) / lineH);
    const int cap = tier == last ? maxLines : maxLines + 1;
    const auto before = wrap(renderer, font, card.before, textW, cap, kRestStyle);
    const int left = tier == last ? maxLines - static_cast<int>(before.size()) : cap;
    const auto after = wrap(renderer, font, card.after, textW, left, kRestStyle);
    const int lines = static_cast<int>(before.size() + after.size());
    if (tier < last && lines > maxLines) continue;  // would overflow: step down
    int ly = cy + std::max(0, (areaH - lines * lineH - bigH) / 2);
    ly = drawCentred(renderer, font, before, textX, textW, ly, kRestStyle);
    if (!bigLines.empty()) ly = drawCentred(renderer, bigFont, bigLines, textX, textW, ly + kGap, bigStyle) + kGap;
    drawCentred(renderer, font, after, textX, textW, ly, kRestStyle);
    return;
  }
}
