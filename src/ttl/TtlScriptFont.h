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

}  // namespace ttl
