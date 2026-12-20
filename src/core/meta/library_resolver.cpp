// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "library_resolver.hpp"

#include "common/path_validation.hpp"
#include "meta/maven_coordinate.hpp"

#include <QDir>

namespace modtaker {

namespace {

Result<QString> validateRelativePath(const QString &path)
{
    if (path.isEmpty()) {
        return Result<QString>::failure(QStringLiteral("artifact path is empty"));
    }
    if (QDir::isAbsolutePath(path) || path.startsWith(QLatin1Char('/')) || path.startsWith(QLatin1Char('\\'))
        || path.contains(QLatin1Char('\\')) || path.contains(QLatin1Char(':'))) {
        return Result<QString>::failure(QStringLiteral("artifact path must be relative: \"%1\"").arg(path));
    }
    if (path.split(QLatin1Char('/')).contains(QStringLiteral(".."))) {
        return Result<QString>::failure(QStringLiteral("artifact path must not contain '..': \"%1\"").arg(path));
    }
    for (const QString &part : path.split(QLatin1Char('/'))) {
        if (!isSafePathComponent(part)) {
            return Result<QString>::failure(QStringLiteral("artifact path has an invalid component: \"%1\"").arg(path));
        }
    }
    return Result<QString>::success(path);
}

Result<QString> artifactPath(const LibraryInfo &library, const ArtifactInfo &artifact, const QString &classifier)
{
    if (!artifact.path.isEmpty()) {
        return validateRelativePath(artifact.path);
    }

    auto coordinate = MavenCoordinate::parse(library.name);
    if (!coordinate) {
        return Result<QString>::failure(coordinate.error());
    }

    MavenCoordinate resolved = coordinate.value();
    if (!classifier.isEmpty()) {
        if (!resolved.classifier.isEmpty() && resolved.classifier != classifier) {
            return Result<QString>::failure(
                QStringLiteral("library \"%1\" already has a different classifier").arg(library.name));
        }
        resolved.classifier = classifier;
    }
    return validateRelativePath(resolved.relativePath());
}

Result<ResolvedArtifact> resolveArtifact(const LibraryInfo &library,
                                         const ArtifactInfo &artifact,
                                         const QString &name,
                                         const QString &classifier)
{
    auto path = artifactPath(library, artifact, classifier);
    if (!path) {
        return Result<ResolvedArtifact>::failure(
            QStringLiteral("library %1: %2").arg(name, path.error()));
    }

    ResolvedArtifact resolved;
    resolved.name = name;
    resolved.relativePath = path.value();
    resolved.url = artifact.url;
    resolved.sha1 = artifact.sha1;
    resolved.size = artifact.size;
    return Result<ResolvedArtifact>::success(resolved);
}

} // namespace

Result<ResolvedLibraries> resolveLibraries(const QList<LibraryInfo> &libraries, const Environment &environment)
{
    ResolvedLibraries resolved;

    for (const LibraryInfo &library : libraries) {
        if (!rulesAllow(library.rules, environment)) {
            continue;
        }

        if (library.artifact.has_value()) {
            auto artifact = resolveArtifact(library, *library.artifact, library.name, QString());
            if (!artifact) {
                return Result<ResolvedLibraries>::failure(artifact.error());
            }
            resolved.classpath.append(artifact.value());
        } else if (library.natives.isEmpty()) {
            return Result<ResolvedLibraries>::failure(
                QStringLiteral("library %1 has no artifact").arg(library.name));
        }

        if (library.natives.isEmpty()) {
            continue;
        }

        const QString nativeTemplate = library.natives.value(environment.osName);
        if (nativeTemplate.isEmpty()) {
            continue;
        }

        QString classifier = nativeTemplate;
        classifier.replace(QStringLiteral("${arch}"), environment.arch == QStringLiteral("x86")
                                                       ? QStringLiteral("32")
                                                       : QStringLiteral("64"));

        const auto classifierInfo = library.classifiers.constFind(classifier);
        if (classifierInfo == library.classifiers.cend()) {
            return Result<ResolvedLibraries>::failure(
                QStringLiteral("library %1 has no native classifier \"%2\"").arg(library.name, classifier));
        }

        const QString name = library.name + QLatin1Char(':') + classifier;
        auto native = resolveArtifact(library, classifierInfo.value(), name, classifier);
        if (!native) {
            return Result<ResolvedLibraries>::failure(native.error());
        }
        resolved.nativeJars.append(native.value());
    }

    return Result<ResolvedLibraries>::success(resolved);
}

} // namespace modtaker
