// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "accounts/account.hpp"
#include "common/result.hpp"
#include "meta/library_resolver.hpp"
#include "meta/rule.hpp"
#include "meta/version_info.hpp"

#include <QString>
#include <QStringList>

namespace modtaker {

struct LaunchPaths {
    QString javaExecutable;
    QString gameDirectory;
    QString assetsDirectory;
    QString librariesDirectory;
    QString nativesDirectory;
    QString versionJar;
    QString storeDirectory;
};

struct LaunchOptions {
    QString launcherName = QStringLiteral("ModTaker");
    QString launcherVersion = QStringLiteral("0.1.0");
    QString clientId;
    QString xuid;
    int width = 0;
    int height = 0;
    QStringList extraJvmArgs;
    QStringList extraGameArgs;
};

struct LaunchCommand {
    QString program;
    QStringList arguments;
    QString workingDirectory;
};

Result<LaunchCommand> buildLaunchCommand(const VersionInfo &version,
                                         const Environment &environment,
                                         const Account &account,
                                         const ResolvedLibraries &libraries,
                                         const LaunchPaths &paths,
                                         const LaunchOptions &options = LaunchOptions{});

} // namespace modtaker
