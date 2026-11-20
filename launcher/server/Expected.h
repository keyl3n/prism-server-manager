// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Server Manager - Minecraft Server Manager
 *  Copyright (C) 2026 Prism Server Manager Contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <QString>
#include <optional>
#include <utility>

namespace Server {

/// Error half of Expected
struct Unexpected {
    QString error;
};

inline Unexpected unexpected(QString error)
{
    return { std::move(error) };
}

/// A value or an error message (a small stand-in for C++23 std::expected).
template <typename T>
class Expected {
   public:
    Expected(T value) : m_value(std::move(value)) {}  // NOLINT(google-explicit-constructor)
    Expected(Unexpected error) : m_error(std::move(error.error)) {}  // NOLINT(google-explicit-constructor)

    bool has_value() const { return m_value.has_value(); }
    explicit operator bool() const { return has_value(); }

    T& value() { return *m_value; }
    const T& value() const { return *m_value; }
    T* operator->() { return &*m_value; }
    const T* operator->() const { return &*m_value; }
    const QString& error() const { return m_error; }

   private:
    std::optional<T> m_value;
    QString m_error;
};

}  // namespace Server

/// Evaluates expr (an Expected); returns its error from the current function, otherwise declares decl with its value.
#define SERVER_EXPECTED_CONCAT_(x, y) x##y
#define SERVER_EXPECTED_CONCAT(x, y) SERVER_EXPECTED_CONCAT_(x, y)
#define SERVER_TRY_INTO(decl, expr)                                       \
    auto&& SERVER_EXPECTED_CONCAT(_server_try_, __LINE__) = (expr);       \
    if (!SERVER_EXPECTED_CONCAT(_server_try_, __LINE__)) {                \
        return Server::unexpected(SERVER_EXPECTED_CONCAT(_server_try_, __LINE__).error()); \
    }                                                                     \
    decl = SERVER_EXPECTED_CONCAT(_server_try_, __LINE__).value();
