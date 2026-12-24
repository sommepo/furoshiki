// SPDX-FileCopyrightText: melonDS Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Included before melonDS's libretro/platform.cpp in the Windows build (reader/CMakeLists.txt): its
// file names are UTF-8, and Windows' fopen takes them for the system's own code page. A save folder
// with Japanese or accented characters in its path was not found, and no save was kept.

#include <cstdio>

extern "C" void* fopen_utf8(const char* path, const char* mode); // libretro-common/compat/fopen_utf8.c

inline std::FILE* ReaderOpenUtf8(const char* path, const char* mode) {
    return static_cast<std::FILE*>(fopen_utf8(path, mode));
}
#define fopen ReaderOpenUtf8
