// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#ifndef TTA_ENABLED
#define TTA_ENABLED 0
#endif

#if TTA_ENABLED

// Dual-write for the News app (N2): after a sync, the news files the built-in Newspaper already uses
// (/TTL/News/news-*.epub and /TTL/System/In/news-index.tsv) are mirrored into the installed News app's
// In/ folder. Nothing happens when the app is not installed. Incremental: only missing or changed
// articles are copied, files the index dropped are removed, and the index is copied last so the app
// never lists an article that is not there yet. Returns the number of articles copied.
int ttlMirrorNewsToApp();

#endif
