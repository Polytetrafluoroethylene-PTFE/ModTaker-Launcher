// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/result.hpp"

#include <QByteArray>
#include <QJsonObject>

namespace modtaker {

Result<QJsonObject> parseJsonObject(const QByteArray &data);

} // namespace modtaker
