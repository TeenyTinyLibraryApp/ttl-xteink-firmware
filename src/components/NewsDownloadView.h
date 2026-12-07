// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <string>

class GfxRenderer;

// What a news run (Deliver Now) is fetching, as reported by the sync session.
struct NewsDownloadStatus {
  std::string source;  // "BBC Tamil"
  std::string lang;    // article language ("ta"); may be empty
  std::string logoId;  // /TTL/System/News/Logos/<id>.bmp; empty = no logo
  std::string title;   // the headline
};

// The Deliver Now download screen body: the source (led by its 1-bit logo when one is on the card) on
// top and the headline centred below, stepping down font sizes for long titles (Tamil stays on UI_12).
void drawNewsDownload(GfxRenderer& renderer, int x, int y, int width, int height, const NewsDownloadStatus& status);
