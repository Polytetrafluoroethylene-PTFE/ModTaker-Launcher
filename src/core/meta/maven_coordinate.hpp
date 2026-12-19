// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/result.hpp"

#include <QString>

namespace modtaker {

struct MavenCoordinate {
    QString group;
    QString artifact;
    QString version;
    QString classifier;
    QString extension = QStringLiteral("jar");

    static Result<MavenCoordinate> parse(const QString &value);
    QString relativePath() const;
};

} // namespace modtaker
