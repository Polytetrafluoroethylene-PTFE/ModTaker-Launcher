// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/result.hpp"

#include <QString>
#include <QStringList>

namespace modtaker {

struct JavaRuntime {
    QString homePath;
    QString executablePath;
    int majorVersion = 0;
};

Result<int> parseJavaMajorVersion(const QString &version);
Result<JavaRuntime> readJavaRuntime(const QString &homePath);
Result<JavaRuntime> locateJava(int requiredMajor, const QStringList &candidateHomes);
Result<JavaRuntime> findJava(int requiredMajor);
QStringList defaultJavaCandidateHomes();

} // namespace modtaker
