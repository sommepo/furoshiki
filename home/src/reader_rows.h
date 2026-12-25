// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
#include <QString>
#include <QStringList>

namespace ReaderApp {
class ReaderSettings;
}

/**
 * Exposes reader settings as rows for Furoshiki's settings pages (matching the names and pages
 * defined in home_window.cpp's SettingRows). Each row is a switch, number, or choice whose current
 * value and default come directly from ReaderSettings accessors so defaults stay defined in one place.
 */
namespace ReaderRows {

/// Formatted display value for `name`, or empty if `name` is not a reader row.
[[nodiscard]] QString Value(const ReaderApp::ReaderSettings& settings, const QString& name);
/// Steps `name` by `step` (toggles a switch, advances a choice, or increments a number); returns
/// false for unknown rows. The caller is responsible for notifying the reader of the change.
bool Step(ReaderApp::ReaderSettings& settings, const QString& name, int step);
/// Display choices for a choice row and the currently selected index (`in_use`, or -1 if none);
/// empty for switches and numbers. Pass `index - in_use` to Step() to select a specific choice.
[[nodiscard]] QStringList Choices(const ReaderApp::ReaderSettings& settings, const QString& name, int* in_use);
/// The values a choice row keeps, in the order Choices says them; empty for another row.
[[nodiscard]] QStringList Values(const QString& name);
/// Reports whether a row has a non-default override (marked in the UI), and resets it back to its
/// default value. Both return false for unknown row names.
[[nodiscard]] bool IsSet(const ReaderApp::ReaderSettings& settings, const QString& name);
bool Reset(ReaderApp::ReaderSettings& settings, const QString& name);
/// True if the row is numeric (Enter asks for it to be typed).
[[nodiscard]] bool IsNumber(const QString& name);
/// What a number row is set to and its ends; empty for another row.
struct Range {
    int now{}, low{}, high{}, step{1};
    QString more; ///< Its unit and what 0 stands for, after the range (" seconds, 0 for never")
};
[[nodiscard]] std::optional<Range> RangeOf(const ReaderApp::ReaderSettings& settings, const QString& name);
/// Sets a number row to `value`, kept within the row's ends.
bool SetNumber(ReaderApp::ReaderSettings& settings, const QString& name, int value);
/// All supported row names, for tests.
[[nodiscard]] QStringList Names();

} // namespace ReaderRows
