// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/result.hpp"

#include <QJsonObject>
#include <QList>
#include <QString>

namespace modtaker {

struct VersionEntry {
    QString id;
    QString type;
    QString url;
    QString sha1;
};

struct VersionManifest {
    QString latestRelease;
    QString latestSnapshot;
    QList<VersionEntry> versions;

    static Result<VersionManifest> fromJson(const QJsonObject &root);
};

} // namespace modtaker
