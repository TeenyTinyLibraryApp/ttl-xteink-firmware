// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

class GfxRenderer;

// Vertical pagination dots in the left margin (0.20.3): one small dot per page, the current page filled,
// the others hollow. Draws nothing when pageCount <= 1. No heap. The stack is centred on centreY and
// squeezed (smaller pitch) when it would not fit in spanH. x is the dots' centre line.
void drawPageDots(const GfxRenderer& renderer, int x, int centreY, int spanH, int pageCount, int current);

// Page math shared by every paged list: pages of `perPage` rows, the page holding `top`.
int pageCountFor(int count, int perPage);
int pageForTop(int top, int perPage, int pageCount);
