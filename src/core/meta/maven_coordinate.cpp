// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "maven_coordinate.hpp"

#include <QStringList>

namespace modtaker {

Result<MavenCoordinate> MavenCoordinate::parse(const QString &value)
{
    QString coordinate = value;
    QString extension = QStringLiteral("jar");

    const qsizetype at = coordinate.lastIndexOf(QLatin1Char('@'));
    if (at >= 0) {
        extension = coordinate.mid(at + 1);
        coordinate.truncate(at);
        if (extension.isEmpty()) {
            return Result<MavenCoordinate>::failure(QStringLiteral("Maven coordinate \"%1\" has an empty extension").arg(value));
        }
    }

    const QStringList parts = coordinate.split(QLatin1Char(':'));
    if (parts.size() != 3 && parts.size() != 4) {
        return Result<MavenCoordinate>::failure(QStringLiteral("Invalid Maven coordinate \"%1\"").arg(value));
    }
    for (const QString &part : parts) {
        if (part.isEmpty()) {
            return Result<MavenCoordinate>::failure(QStringLiteral("Invalid Maven coordinate \"%1\"").arg(value));
        }
    }

    MavenCoordinate parsed;
    parsed.group = parts.at(0);
    parsed.artifact = parts.at(1);
    parsed.version = parts.at(2);
    parsed.classifier = parts.size() == 4 ? parts.at(3) : QString();
    parsed.extension = extension;
    return Result<MavenCoordinate>::success(parsed);
}

QString MavenCoordinate::relativePath() const
{
    QString groupPath = group;
    groupPath.replace(QLatin1Char('.'), QLatin1Char('/'));

    QString fileName = artifact + QLatin1Char('-') + version;
    if (!classifier.isEmpty()) {
        fileName += QLatin1Char('-') + classifier;
    }
    fileName += QLatin1Char('.') + extension;

    return groupPath + QLatin1Char('/') + artifact + QLatin1Char('/') + version + QLatin1Char('/') + fileName;
}

} // namespace modtaker
