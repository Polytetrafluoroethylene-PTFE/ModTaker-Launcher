// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/result.hpp"
#include "meta/rule.hpp"
#include "meta/version_info.hpp"

#include <QList>
#include <QString>

namespace modtaker {

struct ResolvedArtifact {
    QString name;
    QString relativePath;
    QString url;
    QString sha1;
    qint64 size = 0;
};

struct ResolvedLibraries {
    QList<ResolvedArtifact> classpath;
    QList<ResolvedArtifact> nativeJars;
};

// Modern native classifier libraries stay on the classpath: the game extracts its own
// natives at startup. Only libraries with a legacy "natives" map are extracted by the launcher.
Result<ResolvedLibraries> resolveLibraries(const QList<LibraryInfo> &libraries, const Environment &environment);

} // namespace modtaker
