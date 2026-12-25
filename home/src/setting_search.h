// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QString>

/// Finding a setting by what is typed.
namespace Home::SettingSearch {

/// How well a row answers what is typed: 2 when each typed word begins a word of its label, 1 when
/// some of them only begin a word of its page's name or one of the other words people use for it
/// (shared/settings/search_words.json, by the label), 0 when one of them begins none.
[[nodiscard]] int Match(const QString& typed, const QString& label, const QString& page, const QString& more = {});

} // namespace Home::SettingSearch
