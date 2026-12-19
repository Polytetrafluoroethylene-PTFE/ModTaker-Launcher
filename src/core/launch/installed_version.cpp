// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "installed_version.hpp"

#include <QDir>
#include <QFileInfo>

namespace modtaker {

QList<InstalledVersion> discoverInstalledVersions(const QString &gameRoot)
{
    QList<InstalledVersion> versions;
    const QDir versionsDir(QDir(gameRoot).filePath(QStringLiteral("versions")));
    const QStringList ids = versionsDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &id : ids) {
        const QString jsonPath = versionsDir.filePath(id + QLatin1Char('/') + id + QStringLiteral(".json"));
        if (QFileInfo(jsonPath).isFile()) {
            versions.append({id, jsonPath});
        }
    }
    return versions;
}

LaunchPaths makeLocalLaunchPaths(const QString &gameRoot, const QString &versionId, const QString &javaExecutable)
{
    const QDir root(gameRoot);
    LaunchPaths paths;
    paths.javaExecutable = javaExecutable;
    paths.gameDirectory = root.absolutePath();
    paths.assetsDirectory = root.filePath(QStringLiteral("assets"));
    paths.librariesDirectory = root.filePath(QStringLiteral("libraries"));
    paths.nativesDirectory = root.filePath(QStringLiteral("natives/") + versionId);
    paths.versionJar = root.filePath(QStringLiteral("versions/") + versionId + QLatin1Char('/') + versionId + QStringLiteral(".jar"));
    return paths;
}

QStringList missingLaunchFiles(const VersionInfo &version, const ResolvedLibraries &libraries, const LaunchPaths &paths)
{
    QStringList missing;
    auto requireFile = [&missing](const QString &path) {
        if (!QFileInfo(path).isFile()) {
            missing.append(path);
        }
    };

    if (!QDir(paths.gameDirectory).exists()) {
        missing.append(paths.gameDirectory);
    }
    if (!QFileInfo(paths.javaExecutable).isExecutable()) {
        missing.append(paths.javaExecutable);
    }
    requireFile(paths.versionJar);
    requireFile(QDir(paths.assetsDirectory).filePath(QStringLiteral("indexes/") + version.assetIndex.id + QStringLiteral(".json")));

    const QDir librariesDirectory(paths.librariesDirectory);
    for (const ResolvedArtifact &artifact : libraries.classpath) {
        requireFile(librariesDirectory.filePath(artifact.relativePath));
    }
    for (const ResolvedArtifact &artifact : libraries.nativeJars) {
        requireFile(librariesDirectory.filePath(artifact.relativePath));
    }
    return missing;
}

} // namespace modtaker
