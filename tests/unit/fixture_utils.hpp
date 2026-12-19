// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/json.hpp"

#include <QByteArray>
#include <QFile>
#include <QJsonObject>
#include <QString>

namespace testutil {

inline QByteArray readFixture(const QString &relativePath)
{
    QFile file(QStringLiteral(MODTAKER_FIXTURES_DIR "/") + relativePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

inline modtaker::Result<QJsonObject> loadFixture(const QString &relativePath)
{
    const QByteArray bytes = readFixture(relativePath);
    if (bytes.isEmpty()) {
        return modtaker::Result<QJsonObject>::failure(
            QStringLiteral("Cannot read fixture %1").arg(relativePath));
    }
    return modtaker::parseJsonObject(bytes);
}

} // namespace testutil
