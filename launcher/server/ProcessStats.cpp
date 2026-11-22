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

#include "ProcessStats.h"

#if defined(Q_OS_WIN)
// clang-format off
#include <windows.h>
#include <psapi.h>
// clang-format on
#elif defined(Q_OS_MACOS)
#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/proc_info.h>
#elif defined(Q_OS_LINUX)
#include <unistd.h>
#include <QFile>
#include <QStringList>
#endif

namespace ProcessStats {

#if defined(Q_OS_WIN)

Usage read(qint64 pid)
{
    Usage usage;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (!process) {
        return usage;
    }
    FILETIME creation, exit, kernel, user;
    if (GetProcessTimes(process, &creation, &exit, &kernel, &user)) {
        auto toMs = [](const FILETIME& time) {
            ULARGE_INTEGER value;
            value.LowPart = time.dwLowDateTime;
            value.HighPart = time.dwHighDateTime;
            return static_cast<qint64>(value.QuadPart / 10000);  // 100 ns units
        };
        usage.cpuTimeMs = toMs(kernel) + toMs(user);
        PROCESS_MEMORY_COUNTERS counters;
        if (K32GetProcessMemoryInfo(process, &counters, sizeof(counters))) {
            usage.memoryBytes = static_cast<qint64>(counters.WorkingSetSize);
            usage.valid = true;
        }
    }
    CloseHandle(process);
    return usage;
}

#elif defined(Q_OS_MACOS)

Usage read(qint64 pid)
{
    Usage usage;
    proc_taskinfo info{};
    if (proc_pidinfo(static_cast<int>(pid), PROC_PIDTASKINFO, 0, &info, sizeof(info)) != sizeof(info)) {
        return usage;
    }
    // the times are in Mach absolute time units, which are not nanoseconds on Apple Silicon
    static mach_timebase_info_data_t s_timebase = [] {
        mach_timebase_info_data_t timebase{};
        mach_timebase_info(&timebase);
        return timebase;
    }();
    auto ticks = info.pti_total_user + info.pti_total_system;
    auto ns = static_cast<double>(ticks) * s_timebase.numer / qMax<uint32_t>(1, s_timebase.denom);
    usage.cpuTimeMs = static_cast<qint64>(ns / 1e6);
    usage.memoryBytes = static_cast<qint64>(info.pti_resident_size);
    usage.valid = true;
    return usage;
}

#elif defined(Q_OS_LINUX)

Usage read(qint64 pid)
{
    Usage usage;
    QFile stat(QString("/proc/%1/stat").arg(pid));
    if (!stat.open(QIODevice::ReadOnly)) {
        return usage;
    }
    auto line = QString::fromUtf8(stat.readAll());
    // the process name in parentheses may contain spaces, the fields after it don't
    auto fields = line.mid(line.lastIndexOf(')') + 2).split(' ');
    // fields[0] is field 3 (state); utime and stime are fields 14 and 15
    if (fields.size() < 22) {
        return usage;
    }
    static const long s_ticks = sysconf(_SC_CLK_TCK);
    static const long s_pageSize = sysconf(_SC_PAGESIZE);
    auto ticks = fields[11].toLongLong() + fields[12].toLongLong();
    usage.cpuTimeMs = ticks * 1000 / qMax(1L, s_ticks);
    // field 24 is the resident set size in pages
    usage.memoryBytes = fields[21].toLongLong() * s_pageSize;
    usage.valid = true;
    return usage;
}

#else

Usage read(qint64)
{
    return {};
}

#endif

}  // namespace ProcessStats
