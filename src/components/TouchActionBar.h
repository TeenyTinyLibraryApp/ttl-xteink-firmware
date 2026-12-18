#pragma once

#include <cstdint>

class GfxRenderer;
class MappedInputManager;

// Touch boards draw no button hints, so a screen whose only actions are the Back / Confirm keys
// would leave the finger nothing to press. touch_action_bar draws those same labels as one row of
// X4-style tap buttons at the foot of the page (Back outlined on the left, Confirm solid on the
// right) and reports a tap on them; on button boards it draws the usual hints and never taps, so
// their layout is unchanged. The geometry is fixed, so drawing and hit-testing always agree.
namespace touch_action_bar {

enum class Tap : uint8_t { None, Back, Confirm };

// Bottom edge of the page content: the bar's top on touch boards, the hint band's top elsewhere.
int top(const GfxRenderer& renderer);
// Hints (button boards) or the tap bar (touch boards); an empty or null label = no key there.
void draw(GfxRenderer& renderer, const MappedInputManager& input, const char* back, const char* confirm);
// The bar button a tap was released on, for the labels draw() was given.
Tap tapped(const GfxRenderer& renderer, const MappedInputManager& input, const char* back, const char* confirm);

}  // namespace touch_action_bar
