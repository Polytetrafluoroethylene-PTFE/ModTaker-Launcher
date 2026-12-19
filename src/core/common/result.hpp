// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include <optional>
#include <utility>

namespace modtaker {

template <typename T>
class Result
{
public:
    static Result success(T value) { return Result(OkTag{}, std::move(value)); }
    static Result failure(QString message) { return Result(ErrorTag{}, std::move(message)); }

    bool isOk() const { return m_value.has_value(); }
    explicit operator bool() const { return isOk(); }

    T &value()
    {
        Q_ASSERT(m_value.has_value());
        return *m_value;
    }

    const T &value() const
    {
        Q_ASSERT(m_value.has_value());
        return *m_value;
    }

    const QString &error() const { return m_error; }

private:
    struct OkTag {};
    struct ErrorTag {};

    Result(OkTag, T value) : m_value(std::move(value)) {}
    Result(ErrorTag, QString error) : m_error(std::move(error)) {}

    std::optional<T> m_value;
    QString m_error;
};

} // namespace modtaker
