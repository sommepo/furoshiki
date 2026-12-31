// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <optional>
#include <QString>
#include <QStringList>

class QObject;

/**
 * The scenes that cards link to: a savestate for each, in a folder of its own with a note of what it is
 * of. A card has the address furoshiki://scene/ID (the marker {scene}). handoff/roadmap-anki/scene-cards.md.
 */
namespace Home::Scenes {

/// How much room the scenes may take on the disk.
inline constexpr qint64 Limit = 5LL * 1024 * 1024 * 1024;

/// The slot that a scene's state passes through. No other part of the program uses it.
inline constexpr int Slot = 98;

/// The same for the states kept at a game's choices, and for the place kept before one of them is gone
/// back to. Both are kept as scenes are, in folders of their own, so the functions below do for them too.
inline constexpr int ChoiceSlot = 97, PlaceSlot = 96;
/// How much room the states of the choices may take, and the places.
inline constexpr qint64 ChoiceLimit = 1LL * 1024 * 1024 * 1024, PlaceLimit = 200LL * 1024 * 1024;

struct Scene {
    QString id;
    QString console; ///< The core's key: "psp"
    QString app;     ///< The library's app of the game, for MainWindow::Play
    QString game;    ///< The game's ID
    QString path;    ///< Its file when the card was made
    QString title;
    QString line;
    qint64 made_ms{};
    /// Where the game stood among its choices (ReaderSession::ChoicePlace); only for ChoiceSlot and PlaceSlot.
    int came{};
    qint64 origin{};
};

/// What is on the disk for a link.
enum class Found {
    Here,
    Removed, ///< Tidy removed its state to make room; the note is still there
    Deleted, ///< the note is there, but the state was removed by something else
    Unknown, ///< nothing of it: a card made on another computer
};

/// Whether a console's states are without its saves, so that loading an old one changes no save.
[[nodiscard]] bool Suits(const QString& console);
/// Those consoles' keys.
[[nodiscard]] QStringList Suiting();
[[nodiscard]] QString NewId();
[[nodiscard]] QString LinkOf(const QString& id);
/// The ID in a link; empty for anything else.
[[nodiscard]] QString IdOf(const QString& link);

/// Moves the state in `slot` of `states` (the newest one) into the scene's folder in `root`,
/// with its note. Empty when done, else what went wrong.
[[nodiscard]] QString Keep(const QString& root, const Scene& scene, const QString& states, int slot = Slot);
[[nodiscard]] std::optional<Scene> Find(const QString& root, const QString& id);
/// The newest one of a game that still has its state. For a worker thread.
[[nodiscard]] std::optional<Scene> Newest(const QString& root, const QString& game);
[[nodiscard]] Found Look(const QString& root, const QString& id);
/// Compresses the states that are not yet, then removes the oldest scenes' states until all take no more
/// than `limit`. The newest stays, and so does each removed scene's note. Only a scene's own state in a
/// scene's own folder is ever removed. Slow: for a worker thread.
void Tidy(const QString& root, qint64 limit = Limit);
/// What the scenes take on the disk. For a worker thread.
[[nodiscard]] qint64 Bytes(const QString& root);
/// Puts a copy of the scene's state in the slot it was made in. False when there is none or it cannot be written.
[[nodiscard]] bool Fetch(const QString& root, const QString& id, const QString& states, int slot = Slot);
/// Removes a scene's state and note. Any other file in its folder stays, and then so does the folder.
void Drop(const QString& root, const QString& id);
/// Removes what is in the slot.
void Clear(const QString& states, int slot = Slot);

/// Links in Anki open this program (Windows, for this user), or no longer do.
void Register(bool on);
/// Gives a link to the Furoshiki that is open. False when none is.
[[nodiscard]] bool HandOver(const QString& link);
/// Calls `open` with each link that another start of the program hands over.
void Listen(QObject* owner, std::function<void(const QString& link)> open);

} // namespace Home::Scenes
