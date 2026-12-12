// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/TtlSleepSyncSettingsActivity.h"

#include "apps/TtlSleepSync.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;
namespace ss = apps::sleepsync;

void TtlSleepSyncSettingsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  const ss::Prefs& p = ss::prefs();
  every_ = std::to_string(p.everyHours) + " h";
  rows_.assign(kRows, fui::ListItem{});
  for (int i = 0; i < kRows; ++i) rows_[static_cast<size_t>(i)].actionValue = static_cast<int16_t>(i);

  rows_[kBefore].label = "Before sleep";
  rows_[kBefore].toggle = true;
  rows_[kBefore].toggleChecked = p.beforeSleep;

  rows_[kWhile].label = "While asleep";
  rows_[kWhile].toggle = true;
  rows_[kWhile].toggleChecked = p.whileAsleep;

  rows_[kEvery].label = "Every";
  rows_[kEvery].value = every_.c_str();
  rows_[kEvery].enabled = p.whileAsleep;

  rows_[kLast].label = "Last sleep sync";
  rows_[kLast].value = p.lastSync[0] ? p.lastSync : "Never";
  rows_[kLast].enabled = false;  // info only

  fui::ListProps props;
  props.items = rows_.data();
  props.count = kRows;
  props.action = ACTION_ROW;
  // The X4 themes paint disabled rows in normal ink, so dim them here (light-grey text).
  props.rowStyles = fui::defaultListRowStyles();
  props.rowStyles.selected.background = props.rowStyles.focused.background;
  props.rowStyles.selected.foreground = fui::Paint::solid(fui::Color::Black);
  props.rowStyles.active = props.rowStyles.selected;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}

void TtlSleepSyncSettingsActivity::activateIndex(const int index) {
  ss::Prefs& p = ss::prefs();
  switch (static_cast<Row>(index)) {
    case kBefore:
      p.beforeSleep = !p.beforeSleep;
      break;
    case kWhile:
      p.whileAsleep = !p.whileAsleep;
      break;
    case kEvery:
      if (!p.whileAsleep) return;
      ss::nextEvery(p);
      break;
    case kLast:
    case kRows:
      return;
  }
  app.clearTapFlash();
  requestUpdate();
}
