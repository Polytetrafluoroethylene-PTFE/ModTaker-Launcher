// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "launch/command_builder.hpp"
#include "meta/library_resolver.hpp"
#include "meta/version_info.hpp"

#include <QList>
#include <QString>
#include <QStringList>

namespace modtaker {

struct InstalledVersion {
    QString id;
    QString jsonPath;
};

QList<InstalledVersion> discoverInstalledVersions(const QString &gameRoot);
LaunchPaths makeLocalLaunchPaths(const QString &gameRoot, const QString &versionId, const QString &javaExecutable);
QStringList missingLaunchFiles(const VersionInfo &version, const ResolvedLibraries &libraries, const LaunchPaths &paths);

} // namespace modtaker
