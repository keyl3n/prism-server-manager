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

#include "Mask.h"

#include <QHostAddress>
#include <QRegularExpression>
#include <QStringList>

namespace Web::Mask {

namespace {

constexpr auto caseless = QRegularExpression::CaseInsensitiveOption;

const QString s_secretWords =
    R"((?:password|passwd|passphrase|\bpwd\b|\bpass\b|token|secret|api[-_. ]?key|private[-_. ]?key|access[-_. ]?key|license[-_. ]?key|encryption[-_. ]?key|auth[-_. ]?key|webhook|credential|connection[-_. ]?(?:string|uri|url)|session[-_. ]?id))";

QString hideAddresses(const QString& text)
{
    // versions have four numbers now and then, too. Better to hide one of them than to show the address of a player.
    static const QRegularExpression s_ipv4(R"((?<![\w.])(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})(?![\w]|\.\d))");
    static const QRegularExpression s_ipv6(R"((?<![\w:.])(\[)?((?:[0-9a-fA-F]{0,4}:){2,7}[0-9a-fA-F]{0,4}(?:%\w+)?(?:(?:\d{1,3}\.){3}\d{1,3})?)(?(1)\]|(?![\w:])))");

    QString result;
    qsizetype end = 0;
    auto matches = s_ipv4.globalMatch(text);
    while (matches.hasNext()) {
        const auto match = matches.next();
        const auto address = match.captured();
        bool valid = true;
        for (int i = 1; i <= 4; i++) {
            valid = valid && match.captured(i).toInt() <= 255;
        }
        // these say nothing about anybody
        if (!valid || address == "0.0.0.0" || address.startsWith("127.")) {
            continue;
        }
        result += text.mid(end, match.capturedStart() - end) + hidden();
        end = match.capturedEnd();
    }
    result += text.mid(end);
    if (!result.contains(':')) {
        return result;
    }

    const auto input = result;
    result.clear();
    end = 0;
    matches = s_ipv6.globalMatch(input);
    while (matches.hasNext()) {
        const auto match = matches.next();
        // times look a bit like them
        const QHostAddress address(match.captured(2));
        if (address.protocol() != QAbstractSocket::IPv6Protocol || address.isLoopback() || address == QHostAddress(QHostAddress::AnyIPv6)) {
            continue;
        }
        result += input.mid(end, match.capturedStart() - end) + hidden();
        end = match.capturedEnd();
    }
    return result + input.mid(end);
}

QString hideUrls(QString text)
{
    static const QRegularExpression s_webhook(R"(https?://(?:\w+\.)?discord(?:app)?\.com/api/(?:v\d+/)?webhooks/[^\s"'<>]+)", caseless);
    static const QRegularExpression s_login(R"(://[^/\s:@"']+:[^/\s@"']+@)");
    text.replace(s_webhook, hidden());
    text.replace(s_login, "://" + hidden() + "@");
    return text;
}

}  // namespace

QString hidden()
{
    return QStringLiteral("•••");
}

bool isSecretName(const QString& name)
{
    static const QRegularExpression s_secret(s_secretWords, caseless);
    return s_secret.match(name).hasMatch();
}

QString line(const QString& line)
{
    // what players typed to log in to the server
    static const QRegularExpression s_loginCommand(
        R"((/(?:login|log|l|register|reg|changepassword|changepass|cp|unregister|authme|nlogin|2fa|totp|email|premium)\b)[ \t]+[^\r\n]+)", caseless);
    static const QRegularExpression s_value("(" + s_secretWords + R"([\w.\-]*["']?\s*(?:[:=]|\bis\b)\s*)("[^"]*"|'[^']*'|[^\s"',;&]+))", caseless);
    auto result = hideUrls(line);
    result.replace(s_loginCommand, "\\1 " + hidden());
    result.replace(s_value, "\\1" + hidden());
    return hideAddresses(result);
}

QString text(const QString& text)
{
    // key: value, key = value, "key": value, with the value up to the end of the line
    static const QRegularExpression s_entry(R"(^(\s*(?:- )?)(["']?)([^\s"'#:=][^"':=]*)\2(\s*[:=]\s*)(.*)$)");
    static const QRegularExpression s_harmless(R"(^(?:true|false|null|~|""|''|\[\s*\]|\{\s*\}|),?\s*$)", caseless);
    QStringList lines = text.split('\n');
    // a key without a value has it in the lines below, which are indented further
    qsizetype secretIndent = -1;
    for (auto& line : lines) {
        const auto trimmed = line.trimmed();
        const auto indent = trimmed.isEmpty() ? 0 : line.indexOf(trimmed);
        if (secretIndent >= 0 && !trimmed.isEmpty()) {
            if (indent > secretIndent || (indent == secretIndent && trimmed.startsWith("- "))) {
                line = line.left(indent) + (trimmed.startsWith("- ") ? "- " : "") + hidden();
                continue;
            }
            secretIndent = -1;
        }
        const auto match = s_entry.match(line);
        if (match.hasMatch() && isSecretName(match.captured(3))) {
            const auto value = match.captured(5).trimmed();
            static const QRegularExpression s_below(R"(^[|>][-+\d]*\s*$|^[\[{]\s*$|^#)");
            if (value.isEmpty() || s_below.match(value).hasMatch()) {
                secretIndent = indent;
            } else if (!s_harmless.match(value).hasMatch()) {
                line = line.left(match.capturedStart(5)) + hidden() + (value.endsWith(',') ? "," : "");
            }
            continue;
        }
        line = Mask::line(line);
    }
    return lines.join('\n');
}

}  // namespace Web::Mask
