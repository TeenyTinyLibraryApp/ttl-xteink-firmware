// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <string>
#include <string_view>

#include "tta/TtaVm.h"

// app.json (schema 1) -> validated, clamped values (pure, host-tested). T1 reads only what the
// runner needs; surfaces, permissions and settings arrive in T3.
namespace tta {

struct Manifest {
  std::string id;
  std::string name;
  std::string version;
  std::string entry;
  VmLimits limits;
};

bool parseManifest(std::string_view json, Manifest& out);

}  // namespace tta
