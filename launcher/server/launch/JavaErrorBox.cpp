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

#include "JavaErrorBox.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <iterator>
#endif

namespace Server {

#ifdef Q_OS_WIN
namespace {
struct Search {
    DWORD pid;
    QString text;
};

BOOL CALLBACK addText(HWND control, LPARAM param)
{
    wchar_t name[16];
    wchar_t text[2048];
    // the icon is a label too, but it has no text
    if (GetClassNameW(control, name, std::size(name)) > 0 && lstrcmpiW(name, L"Static") == 0 &&
        GetWindowTextW(control, text, std::size(text)) > 0) {
        *reinterpret_cast<QString*>(param) += QString::fromWCharArray(text).trimmed();
    }
    return TRUE;
}

BOOL CALLBACK checkWindow(HWND window, LPARAM param)
{
    auto* search = reinterpret_cast<Search*>(param);
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != search->pid) {
        return TRUE;
    }
    wchar_t name[16];
    wchar_t title[64];
    // #32770 is the class of all message boxes; Java doesn't translate the title
    if (GetClassNameW(window, name, std::size(name)) == 0 || lstrcmpW(name, L"#32770") != 0 ||
        GetWindowTextW(window, title, std::size(title)) == 0 || lstrcmpW(title, L"Java Virtual Machine Launcher") != 0) {
        return TRUE;
    }
    EnumChildWindows(window, addText, reinterpret_cast<LPARAM>(&search->text));
    // the same as the OK button
    PostMessageW(window, WM_CLOSE, 0, 0);
    return FALSE;
}
}  // namespace

QString takeJavaErrorBox(qint64 pid)
{
    Search search{ static_cast<DWORD>(pid), {} };
    if (pid > 0) {
        EnumWindows(checkWindow, reinterpret_cast<LPARAM>(&search));
    }
    return search.text;
}
#else
QString takeJavaErrorBox(qint64)
{
    return {};
}
#endif

}  // namespace Server
