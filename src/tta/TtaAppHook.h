// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string>

#include "tta/TtaHost.h"
#include "tta/TtaManifest.h"
#include "tta/TtaVm.h"

namespace tta {

// runAppHook / loadAppVm reason when the heap cannot hold the VM right now (a fetch run defers the stage).
inline constexpr const char kHookNoMemory[] = "not enough memory";

// Loads an installed app into `vm`: manifest, memory cap, module, host state (id, Out/state.json).
// nullptr, or a short reason. The caller sets the screen fields of `host` and calls the exports.
const char* loadAppVm(const std::string& appId, Vm& vm, HostState& host, Manifest& manifest, uint32_t callBudgetMs);

// One export with no screen (tta_on_fetch during a fetch run): load, call, save values, unload, so
// the VM never holds RAM while TLS runs. false (with `error`) when the app could not run it.
bool runAppHook(const std::string& appId, const char* exportName, const int32_t* args, uint32_t argc, int32_t& result,
                std::string& error);

}  // namespace tta
