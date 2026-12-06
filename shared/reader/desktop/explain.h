// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

/**
 * Translates a line to English and breaks down its grammar, matching Furochibi's explain
 * endpoint (furochibi/server/console_ocr/explain.py). Runs local Claude Code in print mode on
 * demand, sending only the line, recent context lines, and game title. Results are cached on
 * disk so repeated lookups are instant and translations remain available for card {translation}.
 */
namespace ReaderApp::Explain {

struct Segment {
    QString text;
    QString reading;
    QString gloss;
    QStringList grammar;
};

struct Answer {
    QString translation;
    QList<Segment> segments;
    QString note;
    /// What went wrong, when nothing could be had.
    QString error;

    [[nodiscard]] bool IsEmpty() const {
        return translation.isEmpty() && segments.isEmpty();
    }
};

struct Request {
    QString line;
    /// The lines just before, oldest first.
    QStringList before;
    QString title;
    /// The title's names that stand in the line, to be kept as names.
    QStringList names;
};

struct Setup {
    /// The program: "claude", or its whole path.
    QString command{QStringLiteral("claude")};
    QString model{QStringLiteral("claude-sonnet-5-5")};
    QString effort{QStringLiteral("low")};
};

/// What Claude is told the line is.
[[nodiscard]] QString Prompt(const Request& request);
/// The program's arguments for `request`.
[[nodiscard]] QStringList Arguments(const Setup& setup, const Request& request);
/// Claude Code's printed JSON as an answer; `error` set when it is none.
[[nodiscard]] Answer Parse(const QByteArray& output, const QByteArray& errors = {});

/// Asks, waiting for the answer (some seconds; two minutes at most): not for the main thread.
[[nodiscard]] Answer Ask(const Setup& setup, const Request& request);

/// Parses a remote explain service response (Furochibi POST /api/explain) into an Answer.
[[nodiscard]] Answer ParseService(const QByteArray& body, const QByteArray& errors = {});
/// Serializes `request` and `game_id` into the JSON body expected by the remote explain service.
[[nodiscard]] QByteArray ServiceBody(const Request& request, const QString& game_id);
/**
 * Queries a remote explain service via system curl instead of running local Claude Code.
 * `address` is the base URL (for example "https://box.example.ts.net:8794"). Blocks until
 * completion; call from a background thread.
 */
[[nodiscard]] Answer AskService(const QString& address, const Request& request, const QString& game_id);

/// The answers kept in `file` (a JSON object by line), any thread.
class Cache {
public:
    explicit Cache(QString file_);
    [[nodiscard]] std::optional<Answer> Of(const QString& line) const;
    /// A line's English, or empty when it was never explained.
    [[nodiscard]] QString TranslationOf(const QString& line) const;
    void Keep(const QString& line, const Answer& answer);

private:
    QString file;
};

/// An answer as a small page for a text view: the English, each part with its reading,
/// meaning and grammar points, the note.
[[nodiscard]] QString ToHtml(const Answer& answer);

} // namespace ReaderApp::Explain
