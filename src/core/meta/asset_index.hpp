// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/result.hpp"

#include <QJsonObject>
#include <QMap>
#include <QString>

namespace modtaker {

struct AssetObject {
    QString hash;
    qint64 size = 0;
};

struct AssetIndex {
    QMap<QString, AssetObject> objects;

    static Result<AssetIndex> fromJson(const QJsonObject &root);
};

} // namespace modtaker
