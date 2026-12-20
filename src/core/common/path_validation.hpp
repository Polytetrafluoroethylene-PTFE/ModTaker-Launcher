// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>

namespace modtaker {

inline bool isSafePathComponent(const QString &value)
{
    return !value.isEmpty() && value != QStringLiteral(".") && value != QStringLiteral("..")
        && !value.contains(QLatin1Char('/')) && !value.contains(QLatin1Char('\\'))
        && !value.contains(QLatin1Char(':')) && !value.contains(QChar(0));
}

} // namespace modtaker
