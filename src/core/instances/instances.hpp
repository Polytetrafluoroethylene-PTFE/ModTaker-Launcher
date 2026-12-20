// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/result.hpp"
#include "launch/command_builder.hpp"

#include <QList>
#include <QString>

namespace modtaker {

struct Instance {
    QString id;
    QString name;
    QString versionId;
    QString directory;
    QString gameDirectory;
    QString nativesDirectory;
};

QList<Instance> discoverInstances(const QString &dataRoot);
Result<Instance> createInstance(const QString &dataRoot, const QString &name, const QString &versionId);
Result<Instance> updateInstanceVersion(const QString &dataRoot, const QString &instanceId, const QString &versionId);
Result<bool> removeInstance(const QString &dataRoot, const QString &instanceId);
LaunchPaths makeInstanceLaunchPaths(const QString &dataRoot,
                                    const Instance &instance,
                                    const QString &javaExecutable);

} // namespace modtaker
