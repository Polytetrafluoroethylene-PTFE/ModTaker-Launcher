// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "version_manifest.hpp"

#include "common/path_validation.hpp"

#include <QJsonArray>

namespace modtaker {

namespace {

Result<QString> requireString(const QJsonObject &object, const QString &key, const QString &context)
{
    const QJsonValue value = object.value(key);
    if (!value.isString() || value.toString().isEmpty()) {
        return Result<QString>::failure(QStringLiteral("%1.%2 must be a non-empty string").arg(context, key));
    }
    return Result<QString>::success(value.toString());
}

} // namespace

Result<VersionManifest> VersionManifest::fromJson(const QJsonObject &root)
{
    const QJsonValue latestValue = root.value(QStringLiteral("latest"));
    if (!latestValue.isObject()) {
        return Result<VersionManifest>::failure(QStringLiteral("latest must be an object"));
    }

    const QJsonObject latest = latestValue.toObject();
    auto latestRelease = requireString(latest, QStringLiteral("release"), QStringLiteral("latest"));
    if (!latestRelease) {
        return Result<VersionManifest>::failure(latestRelease.error());
    }
    auto latestSnapshot = requireString(latest, QStringLiteral("snapshot"), QStringLiteral("latest"));
    if (!latestSnapshot) {
        return Result<VersionManifest>::failure(latestSnapshot.error());
    }

    const QJsonValue versionsValue = root.value(QStringLiteral("versions"));
    if (!versionsValue.isArray()) {
        return Result<VersionManifest>::failure(QStringLiteral("versions must be an array"));
    }

    VersionManifest manifest;
    manifest.latestRelease = latestRelease.value();
    manifest.latestSnapshot = latestSnapshot.value();

    const QJsonArray versions = versionsValue.toArray();
    for (qsizetype i = 0; i < versions.size(); ++i) {
        const QString context = QStringLiteral("versions[%1]").arg(i);
        if (!versions.at(i).isObject()) {
            return Result<VersionManifest>::failure(QStringLiteral("%1 must be an object").arg(context));
        }

        const QJsonObject object = versions.at(i).toObject();
        VersionEntry entry;
        auto id = requireString(object, QStringLiteral("id"), context);
        if (!id) {
            return Result<VersionManifest>::failure(id.error());
        }
        if (!isSafePathComponent(id.value())) {
            return Result<VersionManifest>::failure(
                QStringLiteral("%1.id is not a safe path component").arg(context));
        }
        auto type = requireString(object, QStringLiteral("type"), context);
        if (!type) {
            return Result<VersionManifest>::failure(type.error());
        }
        auto url = requireString(object, QStringLiteral("url"), context);
        if (!url) {
            return Result<VersionManifest>::failure(url.error());
        }
        auto sha1 = requireString(object, QStringLiteral("sha1"), context);
        if (!sha1) {
            return Result<VersionManifest>::failure(sha1.error());
        }

        entry.id = id.value();
        entry.type = type.value();
        entry.url = url.value();
        entry.sha1 = sha1.value();
        manifest.versions.append(entry);
    }

    return Result<VersionManifest>::success(manifest);
}

} // namespace modtaker
