// FNV-Domovoi. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.

#pragma once

#include <string>

namespace domovoi
{
    // Plain text log next to FalloutNV.exe (FNV-Domovoi.log), rewritten at each game start.
    void OpenLog(const std::string& path);
    void Log(const char* fmt, ...);
}
