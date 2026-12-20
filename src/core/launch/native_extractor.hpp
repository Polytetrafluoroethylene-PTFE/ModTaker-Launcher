// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/result.hpp"
#include "launch/command_builder.hpp"
#include "meta/library_resolver.hpp"

namespace modtaker {

Result<bool> extractNativeLibraries(const ResolvedLibraries &libraries, const LaunchPaths &paths);

} // namespace modtaker
