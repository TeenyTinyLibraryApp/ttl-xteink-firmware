// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/TtlSleepSyncActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>

#include "MappedInputManager.h"
#include "apps/AppPrefs.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "tta/TtaRegistry.h"

namespace {
constexpr int kAppGap = 12;  // between the boxed app icons
}

void TtlSleepSyncActivity::onEnter() {
  Activity::onEnter();
  apps_ = tta::scanApps();
  const apps::AppPrefs prefs = apps::loadPrefs();
  apps_.erase(std::remove_if(apps_.begin(), apps_.end(),
                             [&prefs](const tta::AppEntry& e) {
                               const apps::AppPref* pref = apps::findPref(prefs, e.id);
                               return !e.canFetch || (pref && !pref->sync);
                             }),
              apps_.end());
  if (apps_.size() > apps::kDockApps) apps_.resize(apps::kDockApps);
  bits_.assign(apps_.size(), {});
  art_.assign(apps_.size(), nullptr);
  for (size_t i = 0; i < apps_.size(); ++i) art_[i] = apps::appIcon(apps_[i].id, apps_[i].icon, bits_[i].data());
  requestUpdate();
}

void TtlSleepSyncActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) finish();
}

void TtlSleepSyncActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const int centerY = (pageHeight - lineHeight) / 2;
  const int side = metrics.contentSidePadding;
  renderer.clearScreen();

  // Teeny face in its dock box, centred above the heading.
  const int headingY = centerY - lineHeight * 2;
  apps::drawBoxedIcon(renderer, (pageWidth - apps::kIconBox) / 2, headingY - apps::kIconBox - metrics.verticalSpacing,
                      apps::kTtlIcon, /*focused=*/false);
  renderer.drawCenteredText(UI_10_FONT_ID, headingY, "Syncing before sleep…", true, EpdFontFamily::BOLD);
  renderer.drawCenteredText(UI_10_FONT_ID, centerY, "News");  // UI mock: the app being synced

  // Apps in One Sync, same boxed icons as the Home dock.
  const int n = static_cast<int>(apps_.size());
  if (n > 0) {
    const int rowWidth = n * apps::kIconBox + (n - 1) * kAppGap;
    int x = (pageWidth - rowWidth) / 2;
    const int y = centerY + lineHeight + metrics.verticalSpacing * 2;
    for (int i = 0; i < n; ++i, x += apps::kIconBox + kAppGap) {
      apps::drawBoxedIcon(renderer, x, y, art_[static_cast<size_t>(i)], /*focused=*/false);
    }
  }

  GUI.drawProgressBar(renderer,
                      Rect{side, centerY + lineHeight + metrics.verticalSpacing * 3 + apps::kIconBox,
                           pageWidth - side * 2, metrics.progressBarHeight},
                      percent_, 100);
  const auto labels = mappedInput.mapLabels(tr(STR_CANCEL), "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
