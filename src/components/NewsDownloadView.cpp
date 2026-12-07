// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "components/NewsDownloadView.h"

#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalStorage.h>

#include <algorithm>
#include <iterator>

#include "fontIds.h"
#include "ttl/TtlSyncCore.h"

namespace {

// Source logo (1-bit BMP streamed from SD, never PNG/JPG); returns the drawn width, 0 when missing.
int drawSourceLogo(const GfxRenderer& renderer, const std::string& logoId, const int x, const int y, const int size) {
  if (!ttl::ttlIsSafeNewsLogoId(logoId)) return 0;
  const std::string path = ttl::ttlNewsLogoPath(logoId);
  if (!Storage.exists(path.c_str())) return 0;
  HalFile file;
  if (!Storage.openFileForRead("TTL", path.c_str(), file)) return 0;
  int drawn = 0;
  {
    Bitmap bitmap(file);
    if (bitmap.parseHeaders() == BmpReaderError::Ok && bitmap.getWidth() <= ttl::kNewsLogoSize * 2 &&
        bitmap.getHeight() <= ttl::kNewsLogoSize * 2 && renderer.drawBitmap(bitmap, x, y, size, size)) {
      drawn = size;
    }
  }
  file.close();
  return drawn;
}

}  // namespace

void drawNewsDownload(GfxRenderer& renderer, const int x, const int y, const int width, const int height,
                      const NewsDownloadStatus& status) {
  const int margin = 20;
  const int textW = std::max(1, width - margin * 2);
  int cy = y + 16;

  const int sourceFont = UI_12_FONT_ID;
  const int sourceH = renderer.getLineHeight(sourceFont);
  const int logoSize = ttl::kNewsLogoSize;
  const int rowH = std::max(sourceH, logoSize);
  const int logoW = drawSourceLogo(renderer, status.logoId, x + margin, cy + (rowH - logoSize) / 2, logoSize);
  const int nameX = x + margin + (logoW > 0 ? logoW + 10 : 0);
  const auto sourceLines = renderer.wrappedText(sourceFont, status.source.c_str(),
                                                std::max(1, x + width - margin - nameX), 1, EpdFontFamily::BOLD);
  if (!sourceLines.empty()) {
    renderer.drawText(sourceFont, nameX, cy + (rowH - sourceH) / 2, sourceLines.front().c_str(), true,
                      EpdFontFamily::BOLD);
  }
  cy += rowH + 8;

  const int bottom = y + height - 8;
  const int areaH = std::max(1, bottom - cy);
  const bool tamil = ttl::ttlNeedsTamilFont(status.lang, status.title);
  static constexpr int kHeadlineFonts[] = {NOTOSANS_18_FONT_ID, NOTOSANS_16_FONT_ID, NOTOSANS_14_FONT_ID,
                                           UI_12_FONT_ID};
  const int last = static_cast<int>(std::size(kHeadlineFonts)) - 1;
  const auto style = tamil ? EpdFontFamily::REGULAR : EpdFontFamily::BOLD;
  for (int tier = tamil ? last : ttl::ttlHeadlineTier(status.title);; ++tier) {
    const int font = kHeadlineFonts[tier];
    const int lineH = renderer.getLineHeight(font);
    const int maxLines = std::max(1, areaH / std::max(1, lineH));
    const auto lines =
        renderer.wrappedText(font, status.title.c_str(), textW, tier == last ? maxLines : maxLines + 1, style);
    if (tier<last&& static_cast<int>(lines.size())> maxLines) continue;  // would overflow: step down
    const int blockH = static_cast<int>(lines.size()) * lineH;
    int ly = cy + std::max(0, (areaH - blockH) / 2);
    for (const auto& line : lines) {
      const int lineW = std::min(textW, renderer.getTextWidth(font, line.c_str(), style));
      renderer.drawText(font, x + margin + (textW - lineW) / 2, ly, line.c_str(), true, style);
      ly += lineH;
    }
    return;
  }
}
