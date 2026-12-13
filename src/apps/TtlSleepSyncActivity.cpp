// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/TtlSleepSyncActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>

#include "MappedInputManager.h"
#include "apps/AppIcon.h"
#include "apps/AppPrefs.h"
#include "apps/TtlSleepSync.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
constexpr int kAppGap = 12;      // between the boxed app icons
constexpr size_t kMaxIcons = 6;  // one row of icons fits the screen
}  // namespace

void TtlSleepSyncActivity::onEnter() {
  Activity::onEnter();
#if TTA_ENABLED
  apps_ = tta::scanApps();
  const apps::AppPrefs prefs = apps::loadPrefs();
  apps_.erase(std::remove_if(apps_.begin(), apps_.end(),
                             [&prefs](const tta::AppEntry& e) {
                               const apps::AppPref* pref = apps::findPref(prefs, e.id);
                               return !e.canFetch || (pref && !pref->sync);
                             }),
              apps_.end());
  if (apps_.size() > kMaxIcons) apps_.resize(kMaxIcons);
  icons_.load(apps_);
#endif
  requestUpdate();
}

void TtlSleepSyncActivity::render(RenderLock&&) {
  const auto& state = apps::sleepsync::screenState();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int pageWidth = renderer.getScreenWidth();
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const int centerY = (renderer.getScreenHeight() - lineHeight) / 2;
  const int side = metrics.contentSidePadding;
  renderer.clearScreen();

  const int headingY = centerY - lineHeight * 2;
  apps::drawBoxedIcon(renderer, (pageWidth - apps::kIconBox) / 2, headingY - apps::kIconBox - metrics.verticalSpacing,
                      apps::kTtlIcon, /*focused=*/false);
  renderer.drawCenteredText(UI_10_FONT_ID, headingY, "Syncing before sleep\xE2\x80\xA6", true, EpdFontFamily::BOLD);
  if (state.line[0]) {
    const std::string line = renderer.truncatedText(UI_10_FONT_ID, state.line, pageWidth - 2 * side);
    renderer.drawCenteredText(UI_10_FONT_ID, centerY, line.c_str());
  }

  // The apps in One Sync, in boxed icons.
  const int n = static_cast<int>(apps_.size());
  int y = centerY + lineHeight + metrics.verticalSpacing * 2;
  if (n > 0) {
    int x = (pageWidth - (n * apps::kIconBox + (n - 1) * kAppGap)) / 2;
    for (int i = 0; i < n; ++i, x += apps::kIconBox + kAppGap) {
      apps::drawBoxedIcon(renderer, x, y, icons_.ref(static_cast<size_t>(i)).data, /*focused=*/false);
    }
    y += apps::kIconBox + metrics.verticalSpacing;
  }
  GUI.drawProgressBar(renderer, Rect{side, y, pageWidth - side * 2, metrics.progressBarHeight},
                      std::min(100, std::max(0, state.percent)), 100);
  const auto labels = mappedInput.mapLabels(tr(STR_CANCEL), "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
