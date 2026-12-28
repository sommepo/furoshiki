// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The engine's files. It puts paths together in buffers of 256 bytes and opens them with the
// system's 8-bit functions, so it is given two short names in place of the real folders: "@g/" is
// the game's folder and "@s/" its save folder. Nothing is ever written in the game's folder: a
// file a script writes there goes to the save folder, and is found there first when it is read.

#pragma once

#include <string>

inline constexpr const char* ReaderGameFolder = "@g";
inline constexpr const char* ReaderSaveFolder = "@s";

/// The real folders, in UTF-8.
void ReaderSetFolders(const std::string& game, const std::string& saves);
/// The real path of a file to read, or nothing.
std::string ReaderFindFile(const std::string& path);
/// Puts the save folder's file `from` in the place of `to`.
bool ReaderReplaceFile(const char* from, const char* to);
