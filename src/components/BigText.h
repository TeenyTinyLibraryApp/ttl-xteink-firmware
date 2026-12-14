#pragma once

#include <string_view>

class GfxRenderer;

// Short ASCII text (pair codes, counters) in large bold digits: the bold 18 pt UI font scaled up.
// `scale` is in 1/256 steps (512 = twice the size); `baseline` is the glyph baseline in pixels.
int bigTextWidth(const GfxRenderer& renderer, std::string_view text, int scale);
void drawBigTextAt(const GfxRenderer& renderer, std::string_view text, int x, int baseline, int scale);

// Centred between the side paddings; the scale steps down until the text fits.
void drawBigText(const GfxRenderer& renderer, std::string_view text, int baseline);
