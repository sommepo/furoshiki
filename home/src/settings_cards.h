// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QString>

class QWidget;

namespace ReaderApp {
struct TidyReport;
}

namespace Home {

class PlaySettings;

/// The settings that need a question or an answer from elsewhere, asked on a card (ask_card.h).
/// `say` tells the user a line; `changed` hears that something was stored.
namespace SettingsCards {

/// The RetroAchievements account that games are started with: kept in program/settings.json for
/// all consoles, or set by the environment (READER_RA_USER, READER_RA_HARDCORE).
[[nodiscard]] QString RetroUser(const PlaySettings& play);
[[nodiscard]] bool RetroSignedIn(const PlaySettings& play);
[[nodiscard]] bool RetroHardcore(const PlaySettings& play);

void AskRetroUser(QWidget* over, PlaySettings& play, std::function<void()> changed);
void AskRetroToken(QWidget* over, PlaySettings& play, std::function<void()> changed);
void SwitchRetroHardcore(PlaySettings& play);
/// Asks for the password (and the username, where none is kept) and exchanges it for a token at
/// retroachievements.org. Only the token is kept.
void SignInRetro(QWidget* over, PlaySettings& play, std::function<void(const QString&)> say, std::function<void()> changed);
void SignOutRetro(PlaySettings& play);

/// Asks whether to work the reading time out again, or to put the times from before back, where
/// there are any.
void AskTidyReading(QWidget* over, std::function<void(const QString&)> say, std::function<void()> changed);

} // namespace SettingsCards

/// What working the reading time out again did, in a sentence.
[[nodiscard]] QString TidyReportText(const ReaderApp::TidyReport& report);

} // namespace Home
