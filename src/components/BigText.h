#pragma once

#include <string_view>

class GfxRenderer;

// Draws short ASCII text (pair codes, counters) in large bold digits, centred between the side
// paddings. The scale steps down until the text fits. `baseline` is the glyph baseline in pixels.
void drawBigText(const GfxRenderer& renderer, std::string_view text, int baseline);
