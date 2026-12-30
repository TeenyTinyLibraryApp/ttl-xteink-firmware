// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <string>

class GfxRenderer;

namespace ttl {

// Points the reader font at an installed Tamil SD family (e.g. /fonts/NotoSansTamil) for this
// session when `lang`/`sample` is Tamil and the saved family is not already a Tamil one. The swap
// replaces the loaded reader family (and its UI-size fallbacks) instead of loading a second one,
// so RAM stays flat. Non-Tamil text ends the session and restores the saved family. The saved
// font setting is never changed. No-op when no Tamil family is installed. Caller holds RenderLock.
// Returns true when the Tamil family is active for this session (or is the saved family).
bool ttlApplyScriptFont(GfxRenderer& renderer, const std::string& lang, const std::string& sample);

// Home: makes Tamil text drawable in the UI fonts (as ttlApplyScriptFont "ta") and checks that a Tamil glyph now
// resolves. retry also re-tries families an earlier low-memory load marked unavailable. Caller holds RenderLock.
bool ttlRestoreTamilUiFont(GfxRenderer& renderer, bool retry = false);

// The loaded reader font id when it is a Tamil family (for large Tamil text), else 0.
int ttlTamilReaderFontId();

// Ensures the installed Tamil family is registered as the UI fallback, so any UI string
// whose language is Tamil or whose codepoints are in U+0B80..U+0BFF draws with Tamil glyphs.
// Does not change the reader font. No per-string allocation. Caller holds RenderLock.
bool ttlEnsureUiScriptFonts(GfxRenderer& renderer);

// Load the Tamil UI fallback only when this screen's text is Tamil (script or lang=ta).
// activityNeed is Activity::tamilUiFontNeed(): -1 unknown, 0 no, 1 yes.
// Releases the faces on a screen that does not need them. Caller holds RenderLock.
void ttlSyncUiScriptFonts(GfxRenderer& renderer, const char* activityName, int activityNeed);

// Renderer text hook (0.20.4): loads the Tamil UI fallback the first time any string with a Tamil
// codepoint is measured or drawn, so screens the screen-level check does not know still draw Tamil.
void ttlTamilTextHook(GfxRenderer& renderer, const char* text);

}  // namespace ttl
