// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Where the hook engines' files are, and fetching them. None of them is in this
// repository. In <shared folder>/program/hooks:
//   scripts/            0xDC00's scripts, their repository's newest (MIT), fetched when asked
//   frida-<version>/    frida-inject, where it did not come with the program (hooks/ beside it)
//   textractor-<v>/     x86/ and x64/ of Textractor's release (GPL-3.0), fetched at first use
//   luna-<version>/     LunaTranslator's LunaHook files (GPL-3.0), fetched at first use
//   luna-tables/        LunaHook's tables of games on emulators (four of its source files, GPL-3.0),
//                       fetched when asked, for games of our cores read by hook (core_hooks.h)
// frida-<version>/frida-inject.exe ("frida-wine", Linux): Windows' frida-inject, for a Windows game
// under Wine or Proton, fetched when such a game is first started from the library.
// And GE-Proton ("proton", Linux), which starts a PC game from the library (pc_launch.h), into
// <shared folder>/program/pc/proton, its download checked against the release's SHA-512 sum.
// Fetched with the system's curl and tar (Windows 10 and later have both), so that no TLS of
// the program's own is needed.

#include <memory>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

namespace Home::Hooks {

inline const QString FridaVersion = QStringLiteral("16.7.19");
inline const QString TextractorVersion = QStringLiteral("5.2.0");
inline const QString LunaVersion = QStringLiteral("12.1.3.9");

[[nodiscard]] QString HooksFolder(const QString& shared);
[[nodiscard]] QString ScriptsFolder(const QString& shared);
/// Puts the folder `from` in the place of `to`. Where that can't be done, `to` stays as it was.
[[nodiscard]] bool ReplaceFolder(const QString& from, const QString& to);
/// frida-inject: READER_HOME_FRIDA_INJECT, else hooks/ beside the program, else the fetched one.
/// Empty when there is none.
[[nodiscard]] QString FridaInject(const QString& shared);
/// Windows' frida-inject.exe on Linux, for a Windows game that Wine or Proton runs:
/// READER_HOME_FRIDA_INJECT_EXE, else hooks/ beside the program, else the hooks folder's
/// frida-<version>/frida-inject.exe. Empty when there is none.
[[nodiscard]] QString FridaInjectForWine(const QString& shared);
/// TextractorCLI of the game's size (READER_HOME_TEXTRACTOR_CLI: a stand-in's command, its
/// words separated by "|"), as a command; empty when it was not fetched.
[[nodiscard]] QStringList TextractorCommand(const QString& shared, bool is32);
/// Furoshiki's LunaHook host with the folder of LunaTranslator's files (READER_HOME_LUNA_HOST:
/// a stand-in's command); empty when either is missing.
[[nodiscard]] QStringList LunaCommand(const QString& shared);
[[nodiscard]] QString LunaFolder(const QString& shared);
/// When the scripts were fetched (ms since 1970), 0 for never.
[[nodiscard]] qint64 ScriptsFetched(const QString& shared);

/// What a kit is fetched from and how large the download is, for the page to say.
struct Kit {
    QString key;   ///< "scripts", "frida", "textractor", "luna", "luna-tables", "proton", "frida-wine"
    QString name;
    QString from;  ///< Its address
    QString size;  ///< "1.5 MB"
    QString whose; ///< Licence and author
    QString plain; ///< What the pages call it: "LunaHook"
    QString does;  ///< What it is for: "Gets text from PC games"
};
[[nodiscard]] Kit KitOf(const QString& key);
/// Whether this system can fetch it by itself (frida-inject on Windows comes with the package).
[[nodiscard]] bool CanFetch(const QString& key);

/// The kits the user can see and remove, those that were downloaded.
[[nodiscard]] QStringList Downloaded(const QString& shared);
/// Where a downloaded kit is.
[[nodiscard]] QString KitFolder(const QString& key, const QString& shared);
/// Takes a downloaded kit away. False with `error` where a file is in use.
bool RemoveKit(const QString& key, const QString& shared, QString& error);

class Fetch : public QObject {
    Q_OBJECT

public:
    explicit Fetch(QObject* parent = nullptr);
    ~Fetch() override;
    /// Begins fetching a kit. False when one is being fetched or this system cannot.
    bool Start(const QString& key, const QString& shared);
    [[nodiscard]] bool Busy() const {
        return !steps.isEmpty() || process.state() != QProcess::NotRunning;
    }
    /// Bytes of the kit downloaded so far, for a progress bar.
    [[nodiscard]] qint64 Bytes() const;
    [[nodiscard]] const QString& Key() const {
        return key;
    }
    /// Leaves a download to go on by itself when its page is closed, and takes it up again. None
    /// where nothing was left, or where it has ended meanwhile.
    static void Leave(std::unique_ptr<Fetch> running);
    [[nodiscard]] static std::unique_ptr<Fetch> TakeUp();
    /// Human-readable status text describing current progress or the final result.
    [[nodiscard]] const QString& Said() const {
        return said;
    }

signals:
    void Done(const QString& key, bool ok, const QString& said);

private:
    struct Step {
        QString what;
        QString program;
        QStringList arguments;
    };
    void Next();
    void End(bool ok, const QString& why);
    bool Finish(QString& why);

    QProcess process;
    QList<Step> steps;
    QString key, shared, said, work;
};

} // namespace Home::Hooks
