#include "components/BigText.h"

#include <GfxRenderer.h>

#include <algorithm>
#include <iterator>

#include "components/UITheme.h"
#include "fontIds.h"

void drawBigText(const GfxRenderer& renderer, const std::string_view text, const int baseline) {
  constexpr int kFont = NOTOSANS_18_FONT_ID;
  constexpr int kScales[] = {1024, 768, 512, 384};
  const int pageWidth = renderer.getScreenWidth();
  const int side = UITheme::getInstance().getMetrics().contentSidePadding;
  const int limit = pageWidth - side * 2;
  const auto advanceOf = [&](const unsigned char c, const int scale) {
    int32_t adv = 0;
    int top = 0;
    if (!renderer.getCodepointMetrics(kFont, c, EpdFontFamily::BOLD, adv, top)) return (12 * scale) / 256;
    (void)top;
    const int32_t scaled = adv * static_cast<int32_t>(scale) / 256;
    const int px = static_cast<int>((scaled + 8) >> 4);
    return px > 0 ? px : 1;
  };
  const auto gapOf = [](const int scale) { return scale / 128 > 0 ? scale / 128 : 1; };
  const auto measure = [&](const int scale) {
    int width = 0;
    int n = 0;
    for (const unsigned char c : text) {
      if (n > 0) width += gapOf(scale);
      width += advanceOf(c, scale);
      ++n;
    }
    return width;
  };
  const int* const fit = std::find_if(std::begin(kScales), std::end(kScales),
                                      [&](const int candidate) { return measure(candidate) <= limit; });
  const int scale = fit == std::end(kScales) ? 384 : *fit;
  const int gap = gapOf(scale);
  const int width = measure(scale);
  int x = side;
  if (width < limit) x += (limit - width) / 2;
  bool first = true;
  for (const unsigned char c : text) {
    if (!first) x += gap;
    first = false;
    x += renderer.drawScaledCodepoint(kFont, c, EpdFontFamily::BOLD, x, baseline, scale);
  }
}
