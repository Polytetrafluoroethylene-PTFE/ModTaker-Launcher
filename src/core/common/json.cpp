// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "json.hpp"

#include <QJsonDocument>
#include <QJsonParseError>

namespace modtaker {

Result<QJsonObject> parseJsonObject(const QByteArray &data)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        return Result<QJsonObject>::failure(
            QStringLiteral("Invalid JSON at offset %1: %2").arg(parseError.offset).arg(parseError.errorString()));
    }
    if (!document.isObject()) {
        return Result<QJsonObject>::failure(QStringLiteral("JSON root must be an object"));
    }
    return Result<QJsonObject>::success(document.object());
}

} // namespace modtaker
