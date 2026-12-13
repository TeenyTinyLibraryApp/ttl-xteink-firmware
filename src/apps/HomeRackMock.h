// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

class GfxRenderer;

// UI MOCK ONLY (home3-rack-mock): Home 3 "Books" rack. Two designs read from /TTL/rack/mock.txt
// ("A" cover shelves, "B" spines) with Raja's portal books as sample data. Not for release.
namespace apps::rackmock {

enum class Scene : unsigned char { None, Select, Page2, Empty };

Scene scene();          // None when the mock file is missing
bool optionD();
bool optionB();
void begin(GfxRenderer& renderer);
void draw(const GfxRenderer& renderer);
void move(int dir);     // next / previous book in reading order
int books();

}  // namespace apps::rackmock
