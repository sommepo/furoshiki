// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <functional>
#include <QLocale>
#include <QList>
#include "reader/desktop/settings.h"
#include "reader_rows.h"
#include "pad_names.h"
#include "play_settings.h"
#include <QHash>

namespace ReaderRows {

namespace {

using Settings = ReaderApp::ReaderSettings;

struct Choice {
    QString said;
    QString value;
};

struct Entry {
    QString name;
    QString key;
    enum Kind { Switch, Number, Chosen } kind;
    /// What it is now, as it is kept ("1"/"0" for a switch).
    std::function<QString(const Settings&)> now;
    int low{}, high{}, step{1};
    QString unit;
    QList<Choice> choices;
};

Entry Switch(const char* name, const QString& key, bool (Settings::*now)() const) {
    return {QString::fromLatin1(name), key, Entry::Switch,
            [now](const Settings& s) { return (s.*now)() ? QStringLiteral("1") : QStringLiteral("0"); }};
}

Entry Number(const char* name, const QString& key, int (Settings::*now)() const, int low, int high, int step,
             const char* unit) {
    return {QString::fromLatin1(name), key, Entry::Number,
            [now](const Settings& s) { return QString::number((s.*now)()); }, low, high, step, QString::fromLatin1(unit)};
}

Entry Chosen(const char* name, const QString& key, std::function<QString(const Settings&)> now, QList<Choice> choices) {
    return {QString::fromLatin1(name), key, Entry::Chosen, std::move(now), 0, 0, 1, {}, std::move(choices)};
}

const QList<Entry>& Entries() {
    static const QList<Entry> entries = [] {
        const auto text = [](QString (Settings::*now)() const) {
            return [now](const Settings& s) { return (s.*now)(); };
        };
        QList<Entry> out{
            // Reading
            Switch("Click words in the game's text", Settings::KeyScreenText, &Settings::ScreenText),
            Chosen("Look up by pointing", Settings::KeyHoverLookup, text(&Settings::HoverLookup),
                   {{QStringLiteral("Off"), QStringLiteral("off")},
                    {QStringLiteral("While holding Shift"), QStringLiteral("shift")},
                    {QStringLiteral("Always"), QStringLiteral("always")}}),
            Number("Pointer hover delay", Settings::KeyPointerHoverDelay, &Settings::PointerHoverDelayMs, 0, 700, 50, " ms"),
            Chosen("Mark the word looked up", Settings::KeyWordMark, text(&Settings::WordMark),
                   {{QStringLiteral("Outline"), QStringLiteral("outline")},
                    {QStringLiteral("Underline"), QStringLiteral("underline")},
                    {QStringLiteral("Highlight"), QStringLiteral("highlight")},
                    {QStringLiteral("Marker"), QStringLiteral("marker")},
                    {QStringLiteral("None"), QStringLiteral("none")}}),
            Chosen("Mark colour", Settings::KeyWordMarkColour, text(&Settings::WordMarkColour),
                   {{QStringLiteral("Theme colour"), QStringLiteral("default")},
                    {QStringLiteral("Yellow"), QStringLiteral("yellow")},
                    {QStringLiteral("Orange"), QStringLiteral("orange")},
                    {QStringLiteral("Red"), QStringLiteral("red")},
                    {QStringLiteral("Pink"), QStringLiteral("pink")},
                    {QStringLiteral("Violet"), QStringLiteral("violet")},
                    {QStringLiteral("Blue"), QStringLiteral("blue")},
                    {QStringLiteral("Cyan"), QStringLiteral("cyan")},
                    {QStringLiteral("Green"), QStringLiteral("green")},
                    {QStringLiteral("White"), QStringLiteral("white")}}),
            Chosen("Backlog font", Settings::KeyBacklogFont, text(&Settings::BacklogFont),
                   {{QStringLiteral("Default"), QStringLiteral("default")},
                    {QStringLiteral("Zen Kaku Gothic"), QStringLiteral("zen-kaku")},
                    {QStringLiteral("Meiryo"), QStringLiteral("meiryo")},
                    {QStringLiteral("Mincho"), QStringLiteral("mincho")},
                    {QStringLiteral("DotGothic16"), QStringLiteral("dot")}}),
            Chosen("Picture scroll colours", Settings::KeyScrollColours, text(&Settings::ScrollColours),
                   {{QStringLiteral("Ask next time"), QStringLiteral("ask")},
                    {QStringLiteral("Light"), QStringLiteral("paper")},
                    {QStringLiteral("Dark"), QStringLiteral("dark")}}),
            Switch("Play by touch", Settings::KeyTouchPlay, &Settings::TouchPlay),
            Switch("Outline what can be clicked", Settings::KeyScreenTextOutline, &Settings::ScreenTextOutline),
            Switch("Session line over the game", Settings::KeySessionHud, &Settings::SessionHud),
            Chosen("Session line's look", Settings::KeyStatsStyle, text(&Settings::StatsStyle), [] {
                // The popup's own look, then every popup look by the name the Popup page gives it.
                Home::PlaySetting theme;
                theme.key = QStringLiteral("popup.theme");
                theme.kind = Home::PlaySetting::Choice;
                QList<Choice> looks{{QStringLiteral("Same as popup"), QStringLiteral("popup")}};
                for (const QString& look : QStringList{QStringLiteral("console")} + Settings::PopupThemes()) {
                    looks.append({theme.Said(look), look});
                }
                return looks;
            }()),
            Chosen("Reading stats period", Settings::KeyStatsScope, text(&Settings::StatsScope),
                   {{QStringLiteral("Session"), QStringLiteral("session")},
                    {QStringLiteral("Today"), QStringLiteral("day")}}),
            Switch("Show daily goal", Settings::KeyStatsGoal, &Settings::StatsGoal),
            Number("Reading stats size", Settings::KeyStatsScale, &Settings::StatsScale, 60, 200, 5, "%"),
            Switch("Pause the reading clock", Settings::KeyStatsPaused, &Settings::StatsPaused),
            {QStringLiteral("Idle after"), Settings::KeyIdleSeconds, Entry::Number,
             [](const Settings& s) { return QString::number(s.IdleTimeoutMs() / 1000); }, Settings::IdleSecondsMin, 300, 5,
             QStringLiteral("S")},
            Switch("Discord status", Settings::KeyDiscordEnabled, &Settings::DiscordEnabled),
            // Popup
            Number("Text size", Settings::KeyPopupScale, &Settings::PopupScale, 60, 200, 5, "%"),
            Switch("Fit height to entry", Settings::KeyPopupFit, &Settings::PopupFitEntry),
            Number("Height, at most", Settings::KeyPopupHeight, &Settings::PopupHeightPercent, 10, 80, 5, "%"),
            Number("Close after", Settings::KeyPopupAutoHide, &Settings::PopupAutoHideSeconds, 0, 120, 5, "S"),
            Switch("Close when the pointer leaves", Settings::KeyPopupHideOnExit, &Settings::PopupHideOnExit),
            Chosen("Add button's corner", Settings::KeyCardCorner, text(&Settings::CardCorner),
                   {{QStringLiteral("Bottom left"), QStringLiteral("bottom_left")},
                    {QStringLiteral("Bottom right"), QStringLiteral("bottom_right")},
                    {QStringLiteral("Top left"), QStringLiteral("top_left")},
                    {QStringLiteral("Top right"), QStringLiteral("top_right")}}),
            // Cards
            Chosen("Line audio", Settings::KeyCardAudio,
                   [](const Settings& s) { return Settings::CardAudioValue(s.CardAudioGeneral()); },
                   {{QStringLiteral("Ask each time"), QStringLiteral("ask")},
                    {QStringLiteral("Always"), QStringLiteral("always")},
                    {QStringLiteral("Never"), QStringLiteral("never")}}),
            Switch("Cut the clip to the voice", Settings::KeyAudioVoiceTrim, &Settings::AudioVoiceTrim),
            Number("Lines before, in {context}", Settings::KeyCardContextLines, &Settings::CardContextLines, 0, 5, 1, ""),
            Switch("Keep the game's audio", Settings::KeyCaptureAudio, &Settings::CaptureAudio),
            Switch("Session audio", Settings::KeySessionAudio, &Settings::SessionAudio),
            Number("Clip, at most", Settings::KeyAudioMax, &Settings::AudioClipMaxSeconds, 3, 60, 1, "S"),
            Number("Start the clip earlier by", Settings::KeyAudioLead, &Settings::AudioLeadMs, 0, 2000, 50, "MS"),
            Number("Pictures kept", Settings::KeyScreenshotCache, &Settings::ScreenshotCacheLines, 0, 200, 10, "LINES"),
            Number("Picture width, at most", Settings::KeyScreenshotWidth, &Settings::ScreenshotMaxWidth, 320, 3840, 160, "PX"),
            Chosen("Picture format", Settings::KeyPictureFormat, text(&Settings::PictureFormat),
                   {{QStringLiteral("JPEG"), QStringLiteral("jpeg")}, {QStringLiteral("WebP"), QStringLiteral("webp")}}),
            Chosen("Crop pictures to", Settings::KeyPictureCrop, text(&Settings::PictureCrop),
                   {{QStringLiteral("Black bars only"), QStringLiteral("bars")},
                    {QStringLiteral("16:9"), QStringLiteral("16:9")},
                    {QStringLiteral("16:10"), QStringLiteral("16:10")},
                    {QStringLiteral("4:3"), QStringLiteral("4:3")},
                    {QStringLiteral("3:2"), QStringLiteral("3:2")}}),
            // Sources
            Switch("Copy each line to the clipboard", Settings::KeyClipboardAuto, &Settings::ClipboardAuto),
#ifndef READER_NO_TEXT_SERVER
            Switch("Text server", Settings::KeyHookEnabled, &Settings::TextHookEnabled),
            Number("Text server's port", Settings::KeyHookPort, &Settings::TextHookPort, 1024, 65535, 1, ""),
            Switch("Other devices may connect", Settings::KeyHookLan, &Settings::TextHookLan),
            Chosen("Text server's format", Settings::KeyHookFormat, text(&Settings::TextHookFormat),
                   {{QStringLiteral("Plain text"), QStringLiteral("plain")},
                    {QStringLiteral("Sentence"), QStringLiteral("sentence")},
                    {QStringLiteral("Full JSON"), QStringLiteral("json")}}),
            Switch("Speaker's name before the line", Settings::KeyHookSpeaker, &Settings::TextHookSpeaker),
#endif
            // Controller
            Switch("Pointer button: press once", Settings::KeyCursorToggle, &Settings::CursorToggle),
            // Reading with the d-pad.
            Chosen("Lookup mode with", Settings::KeyReadStart, text(&Settings::ReadStart),
                   {{QStringLiteral("Select"), QStringLiteral("select")},
                    {QStringLiteral("L3"), QStringLiteral("l3")},
                    {QStringLiteral("R3"), QStringLiteral("r3")},
                    {QStringLiteral("Select + A"), QStringLiteral("select+a")},
                    {QStringLiteral("L3 + R3"), QStringLiteral("l3+r3")},
                    {QStringLiteral("LB + RB"), QStringLiteral("lb+rb")},
                    {QStringLiteral("Always during dialogue"), QStringLiteral("always")}}),
            Chosen("Buttons shown in games", Settings::KeyPadMarks, text(&Settings::PadMarks),
                   {{QStringLiteral("Console"), QStringLiteral("console")}, {QStringLiteral("Controller"), QStringLiteral("controller")}}),
            Switch("Lookup mode mark", Settings::KeyReadMark, &Settings::ReadMark),
            Switch("Lookup mode hints", Settings::KeyReadHints, &Settings::ReadHints),
            // The shoulder buttons pass over a word this common (WordWalk::New). Typed, or
            // changed by a hundred with the arrows; 0 passes no word over.
            Number("Frequency threshold for Lookup mode", Settings::KeyReadSkipRank, &Settings::ReadSkipRank, 0, 100000, 100, ""),
            // The d-pad passes over a word this common, in Anki or not (WordWalk::Common). Typed,
            // or changed by a hundred with the arrows; 250 by default, 0 passes no word over.
            Number("D-pad frequency threshold for Lookup mode", Settings::KeyReadStepSkipRank, &Settings::ReadStepSkipRank, 0, 100000, 100, ""),
            // The shoulder buttons stop on a word whose cards were reviewed fewer times than this,
            // as on one not in Anki; 0 is off.
            Number("Reviews threshold for Lookup mode", Settings::KeyReadMinReviews, &Settings::ReadMinReviews, 0, 1000, 1, ""),
#ifndef HOME_PUBLIC
            // The buttons pressed, drawn under the mark in Lookup mode (MainWindow::ShowReadHud).
            Switch("Show controller input", Settings::KeyReadInputShown, &Settings::ReadInputShown),
#endif
            Number("Pointer speed", Settings::KeyCursorSpeed, &Settings::CursorSpeed, 25, 300, 5, "%"),
            Switch("Frame the character pointed at", Settings::KeyCursorFrame, &Settings::CursorFrame),
            Switch("Pointer jumps to each new line", Settings::KeyCursorHome, &Settings::CursorHome),
        };
        return out;
    }();
    return entries;
}

/// A choice as it is said: "Lookup mode with" in the words of the controller in use
/// (pad_names.h: Select or View, LB or L1), the others as written.
QString Said(const Entry& entry, const Choice& choice) {
    if (entry.key != Settings::KeyReadStart) {
        return choice.said;
    }
    const Home::PadNames::Names names = Home::PadNames::Current();
    const QHash<QString, QString> words{
        {QStringLiteral("select"), names.select},
        {QStringLiteral("l3"), names.l3},
        {QStringLiteral("r3"), names.r3},
        {QStringLiteral("select+a"), names.select + QStringLiteral(" + ") + names.south},
        {QStringLiteral("l3+r3"), names.l3 + QStringLiteral(" + ") + names.r3},
        {QStringLiteral("lb+rb"), names.l1 + QStringLiteral(" + ") + names.r1},
    };
    return words.value(choice.value, choice.said);
}

const Entry* Find(const QString& name) {
    for (const Entry& entry : Entries()) {
        if (entry.name == name) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace

QString Value(const Settings& settings, const QString& name) {
    const Entry* entry = Find(name);
    if (entry == nullptr) {
        return {};
    }
    const QString now = entry->now(settings);
    switch (entry->kind) {
    case Entry::Switch:
        return now == QStringLiteral("1") ? QStringLiteral("ON") : QStringLiteral("OFF");
    case Entry::Number:
        // Nothing after so many seconds is "never", not "0 s".
        if (now == QStringLiteral("0") && entry->name == QStringLiteral("Close after")) {
            return QStringLiteral("NEVER");
        }
        if (entry->key == Settings::KeyReadMinReviews) {
            return now == QStringLiteral("0") ? QStringLiteral("OFF") : now == QStringLiteral("1") ? QStringLiteral("ONCE") : now + QStringLiteral(" TIMES");
        }
        if (entry->key == Settings::KeyReadSkipRank || entry->key == Settings::KeyReadStepSkipRank) {
            // A rank: the 1,000 most common words, and no rank at all is off.
            return now == QStringLiteral("0") ? QStringLiteral("OFF") : QStringLiteral("TOP ") + QLocale(QLocale::English).toString(now.toInt());
        }
        return entry->unit.isEmpty() ? now : entry->unit == QStringLiteral("%") ? now + entry->unit : now + QLatin1Char(' ') + entry->unit;
    case Entry::Chosen:
        for (const Choice& choice : entry->choices) {
            if (choice.value == now) {
                return Said(*entry, choice).toUpper();
            }
        }
        return now.toUpper();
    }
    return {};
}

bool Step(Settings& settings, const QString& name, int step) {
    const Entry* entry = Find(name);
    if (entry == nullptr) {
        return false;
    }
    const QString now = entry->now(settings);
    switch (entry->kind) {
    case Entry::Switch:
        settings.SetValue(entry->key, now != QStringLiteral("1"));
        break;
    case Entry::Number: {
        settings.SetValue(entry->key, static_cast<int>(std::lround(Home::Stepped(now.toDouble(), step, entry->step, entry->low, entry->high))));
        break;
    }
    case Entry::Chosen: {
        int at = 0;
        for (int i = 0; i < entry->choices.size(); ++i) {
            if (entry->choices[i].value == now) {
                at = i;
            }
        }
        const int count = static_cast<int>(entry->choices.size());
        const QString next = entry->choices[((at + step) % count + count) % count].value;
        // A button is kept as its number.
        bool is_number = false;
        const int as_number = next.toInt(&is_number);
        if (is_number) {
            settings.SetValue(entry->key, as_number);
        } else {
            settings.SetValue(entry->key, next);
        }
        break;
    }
    }
    settings.Sync();
    return true;
}

QStringList Choices(const Settings& settings, const QString& name, int* in_use) {
    *in_use = -1;
    const Entry* entry = Find(name);
    if (entry == nullptr || entry->kind != Entry::Chosen) {
        return {};
    }
    const QString now = entry->now(settings);
    QStringList said;
    for (int i = 0; i < entry->choices.size(); ++i) {
        said.append(Said(*entry, entry->choices[i]));
        if (entry->choices[i].value == now) {
            *in_use = i;
        }
    }
    return said;
}

QStringList Values(const QString& name) {
    const Entry* entry = Find(name);
    QStringList values;
    if (entry != nullptr && entry->kind == Entry::Chosen) {
        for (const Choice& choice : entry->choices) {
            values.append(choice.value);
        }
    }
    return values;
}

bool IsSet(const Settings& settings, const QString& name) {
    const Entry* entry = Find(name);
    return entry != nullptr && settings.Has(entry->key);
}

bool Reset(Settings& settings, const QString& name) {
    const Entry* entry = Find(name);
    if (entry == nullptr) {
        return false;
    }
    settings.Remove(entry->key);
    settings.Sync();
    return true;
}

bool SetNumber(Settings& settings, const QString& name, int value) {
    const Entry* entry = Find(name);
    if (entry == nullptr || entry->kind != Entry::Number) {
        return false;
    }
    settings.SetValue(entry->key, std::clamp(value, entry->low, entry->high));
    return true;
}

std::optional<Range> RangeOf(const Settings& settings, const QString& name) {
    const Entry* entry = Find(name);
    if (entry == nullptr || entry->kind != Entry::Number) {
        return std::nullopt;
    }
    static const QHash<QString, QString> units{{QStringLiteral("%"), QStringLiteral(" per cent")},
                                               {QStringLiteral("s"), QStringLiteral(" seconds")},
                                               {QStringLiteral("ms"), QStringLiteral(" milliseconds")},
                                               {QStringLiteral("px"), QStringLiteral(" pixels")},
                                               {QStringLiteral("lines"), QStringLiteral(" lines")}};
    QString more = units.value(entry->unit.trimmed().toLower());
    if (entry->name == QStringLiteral("Close after")) {
        more += QStringLiteral(", 0 for never");
    } else if (entry->key == Settings::KeyReadSkipRank || entry->key == Settings::KeyReadStepSkipRank || entry->key == Settings::KeyReadMinReviews) {
        more += QStringLiteral(", 0 for off");
    }
    return Range{entry->now(settings).toInt(), entry->low, entry->high, entry->step, more};
}

bool IsNumber(const QString& name) {
    const Entry* entry = Find(name);
    return entry != nullptr && entry->kind == Entry::Number;
}

QStringList Names() {
    QStringList out;
    for (const Entry& entry : Entries()) {
        out.append(entry.name);
    }
    return out;
}

} // namespace ReaderRows
