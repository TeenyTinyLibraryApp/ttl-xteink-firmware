// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include "ttl/TtlSyncSession.h"

// Cross-device reading stats and Continue Reading (portal POST /api/device/reading-state).
// Called once at the end of a One Sync / TTL Sync run (books, apps, News, Blogs), Wi-Fi up.
// Best effort: any failure is logged and the sync result is left alone.
//
// Files (TTL layer, /TTL/System/Engine/):
//   days-others.bin  other devices' share per day (merged total - this device's own days.bin count)
//   reading.bin      the local Continue Reading snapshot and its updated_at
void ttlSyncReadingState(const TtlSyncCallbacks& callbacks);
