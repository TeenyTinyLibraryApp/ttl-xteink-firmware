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

// The Deliver Now download screen body, laid out like a newspaper front page: the source's 1-bit logo
// (when one is on the card) centred above the centred source name, then the headline centred with one
// 3-4 letter word drawn big and the rest smaller (never below UI_12; Tamil uses the Tamil font).
void drawNewsDownload(const GfxRenderer& renderer, int x, int y, int width, int height,
                      const NewsDownloadStatus& status);
