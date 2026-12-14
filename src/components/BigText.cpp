#include "components/BigText.h"

#include <GfxRenderer.h>

#include <algorithm>
#include <iterator>

#include "components/UITheme.h"
#include "fontIds.h"

namespace {

constexpr int kFont = NOTOSANS_18_FONT_ID;

int advanceOf(const GfxRenderer& renderer, const unsigned char c, const int scale) {
  int32_t adv = 0;
  int top = 0;
  if (!renderer.getCodepointMetrics(kFont, c, EpdFontFamily::BOLD, adv, top)) return (12 * scale) / 256;
  const int32_t scaled = adv * static_cast<int32_t>(scale) / 256;
  const int px = static_cast<int>((scaled + 8) >> 4);
  return px > 0 ? px : 1;
}

int gapOf(const int scale) { return scale / 128 > 0 ? scale / 128 : 1; }

}  // namespace

int bigTextWidth(const GfxRenderer& renderer, const std::string_view text, const int scale) {
  int width = 0;
  int n = 0;
  for (const unsigned char c : text) {
    if (n > 0) width += gapOf(scale);
    width += advanceOf(renderer, c, scale);
    ++n;
  }
  return width;
}

void drawBigTextAt(const GfxRenderer& renderer, const std::string_view text, int x, const int baseline,
                   const int scale) {
  const int gap = gapOf(scale);
  bool first = true;
  for (const unsigned char c : text) {
    if (!first) x += gap;
    first = false;
    x += renderer.drawScaledCodepoint(kFont, c, EpdFontFamily::BOLD, x, baseline, scale);
  }
}

void drawBigText(const GfxRenderer& renderer, const std::string_view text, const int baseline) {
  constexpr int kScales[] = {1024, 768, 512, 384};
  const int side = UITheme::getInstance().getMetrics().contentSidePadding;
  const int limit = renderer.getScreenWidth() - side * 2;
  const int* const fit = std::find_if(std::begin(kScales), std::end(kScales), [&](const int candidate) {
    return bigTextWidth(renderer, text, candidate) <= limit;
  });
  const int scale = fit == std::end(kScales) ? 384 : *fit;
  const int width = bigTextWidth(renderer, text, scale);
  drawBigTextAt(renderer, text, side + (width < limit ? (limit - width) / 2 : 0), baseline, scale);
}
