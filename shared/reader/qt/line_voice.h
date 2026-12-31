// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QTimer>
#include "listen/phrases.h"

namespace ReaderUi {

class ClipPlayer;

/**
 * The voice of the newest line played again over the game ("Play line audio"), from its start when
 * it is asked for again. Says which part of the text is being said, where the
 * clip's pauses tell (Listen::PhrasesOf).
 *
 * It knows nothing of the game: whoever owns it stops the game on Began and lets it go on after
 * Ended. Main thread; the clip is cut and matched on a thread of its own.
 */
class LineVoice : public QObject {
    Q_OBJECT

public:
    explicit LineVoice(QObject* parent = nullptr);
    ~LineVoice() override;

    /// Plays the newest line, or what is playing from its start.
    void Press();
    /// Ends it, whatever it was doing.
    void End();
    /// From Began to Ended.
    [[nodiscard]] bool On() const {
        return on;
    }
    [[nodiscard]] bool HasPhrases() const {
        return phrases.size() > 1;
    }
    /// The line it is about, and the part of its text being said (its first and last UTF-16 unit).
    struct Lit {
        qint64 line{-1};
        int first{};
        int last{};
    };
    [[nodiscard]] std::optional<Lit> Said() const;
    /// What it does, as JSON for the development channel; `file`, where one is given, gets the
    /// sound as it is played, as a WAV.
    [[nodiscard]] QString Describe(const QString& file = {}) const;

signals:
    void Began();
    void Ended();
    /// Another part of the text is being said.
    void SaidChanged();
    /// It could not be played: why, in a few words.
    void Refused(const QString& text);

private:
    using Samples = std::shared_ptr<const std::vector<qint16>>;
    /// Plays the clip from its start.
    void Start();
    void Follow();

    QThreadPool worker;
    std::unique_ptr<ClipPlayer> player;
    QTimer follow;
    /// A press while a clip is being made asks for no other, and End forgets the one being made.
    int request{};
    bool making{};
    bool on{};

    qint64 line{-1};
    int text_last{};
    Samples clip;
    std::vector<Listen::Phrase> phrases;
    /// The phrase being said.
    int at{};
};

} // namespace ReaderUi
