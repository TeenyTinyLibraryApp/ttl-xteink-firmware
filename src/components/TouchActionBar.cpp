#include "components/TouchActionBar.h"

#include <GfxRenderer.h>

#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace touch_action_bar {
namespace {

constexpr int kBarH = 56;
constexpr int kBottomGap = 24;
constexpr int kGap = 16;
constexpr int kRadius = 8;

bool has(const char* label) { return label != nullptr && label[0] != '\0'; }

struct Layout {
  int left;
  int width;  // one button
  int count;
  int y;
};

Layout layout(const GfxRenderer& renderer, const char* back, const char* confirm) {
  const int side = UITheme::getInstance().getMetrics().contentSidePadding;
  const int pageW = renderer.getScreenWidth();
  const int width = (pageW - 2 * side - kGap) / 2;  // half the row, also when alone (centred)
  const int count = (has(back) ? 1 : 0) + (has(confirm) ? 1 : 0);
  const int left = count == 2 ? side : (pageW - width) / 2;
  return Layout{left, width, count, renderer.getScreenHeight() - kBottomGap - kBarH};
}

void drawButton(const GfxRenderer& renderer, const int x, const int y, const int w, const char* label,
                const bool primary) {
  if (primary) {
    renderer.fillRoundedRect(x, y, w, kBarH, kRadius, Color::Black);
  } else {
    renderer.drawRoundedRect(x, y, w, kBarH, 2, kRadius, true);
  }
  const int textW = renderer.getTextWidth(UI_10_FONT_ID, label, EpdFontFamily::BOLD);
  renderer.drawText(UI_10_FONT_ID, x + (w - textW) / 2, y + (kBarH - renderer.getLineHeight(UI_10_FONT_ID)) / 2, label,
                    !primary, EpdFontFamily::BOLD);
}

}  // namespace

int top(const GfxRenderer& renderer) {
  if (!gpio.hasTouch()) return renderer.getScreenHeight() - UITheme::getInstance().getMetrics().buttonHintsHeight;
  return renderer.getScreenHeight() - kBottomGap - kBarH - kGap;
}

void draw(GfxRenderer& renderer, const MappedInputManager& input, const char* back, const char* confirm) {
  if (!input.hasTouch()) {
    const auto labels = input.mapLabels(back ? back : "", confirm ? confirm : "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    return;
  }
  const Layout l = layout(renderer, back, confirm);
  int x = l.left;
  if (has(back)) {
    drawButton(renderer, x, l.y, l.width, back, false);
    x += l.width + kGap;
  }
  if (has(confirm)) drawButton(renderer, x, l.y, l.width, confirm, true);
}

Tap tapped(const GfxRenderer& renderer, const MappedInputManager& input, const char* back, const char* confirm) {
  if (!input.hasTouch()) return Tap::None;
  const Layout l = layout(renderer, back, confirm);
  if (l.count == 0) return Tap::None;
  int col = -1;
  if (input.colTouch(col, l.left, l.width + kGap, l.count, l.y, l.y + kBarH, l.width) !=
      MappedInputManager::RowTouch::Tap)
    return Tap::None;
  return (col == 0 && has(back)) ? Tap::Back : Tap::Confirm;
}

}  // namespace touch_action_bar
