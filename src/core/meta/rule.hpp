// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/result.hpp"

#include <QJsonValue>
#include <QList>
#include <QMap>
#include <QString>
#include <optional>

namespace modtaker {

struct Environment {
    QString osName;
    QString osVersion;
    QString arch;
    QMap<QString, bool> features;

    static Environment current();
};

struct OsRule {
    QString name;
    QString version;
    QString arch;
};

struct Rule {
    bool allow = false;
    std::optional<OsRule> os;
    QMap<QString, bool> features;

    bool matches(const Environment &environment) const;
};

// Rules are evaluated in order; the last matching rule wins. No rules means allowed.
bool rulesAllow(const QList<Rule> &rules, const Environment &environment);

Result<QList<Rule>> parseRules(const QJsonValue &value);

} // namespace modtaker
