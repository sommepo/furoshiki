// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The work behind Settings › Cores (home/docs/cores.md, "The screens"): the cores installed here
// and those the index offers, one row a core, with installs, updates, roll backs and removals.
// The page (cores_panel.h) draws it; the program's side (core_shelf.cpp) downloads, unpacks and
// swaps through core_store.h, and tells the program when its cores changed.

#include <functional>
#include <memory>
#include <QList>
#include <QString>
#include <QStringList>

namespace Home {

/// A core's version as it is shown: without the name of the build it came from that some cores
/// add in brackets ("1.20.4 (PPSSPP Reader)" is "1.20.4"), and nothing when what is left is the
/// core's own name (`name`: "xsystem4 (Furoshiki)") or has no number in it.
inline QString PlainVersion(QString version, const QString& name = {}) {
    if (version.endsWith(QLatin1Char(')'))) {
        const qsizetype open = version.lastIndexOf(QStringLiteral(" ("));
        const QString said = open > 0 ? version.mid(open) : QString();
        if (said.contains(QStringLiteral("reader"), Qt::CaseInsensitive) || said.contains(QStringLiteral("furoshiki"), Qt::CaseInsensitive)) {
            version.truncate(open);
        }
    }
    if (!name.isEmpty() && version.compare(name, Qt::CaseInsensitive) == 0) {
        return {};
    }
    for (const QChar c : std::as_const(version)) {
        if (c.isDigit()) {
            return version;
        }
    }
    return {};
}

/// One core as the Cores page lists it: what is installed and what the index offers.
struct CoreRow {
    QString id;      ///< "pcsx2"
    QString console; ///< Its console's key, "ps2"
    QString system;  ///< "PlayStation 2"
    QString name;    ///< The emulator's name, "PCSX2"
    bool pc_engine{}; ///< A PC game engine (System 4, BGI), not a console: its system is the engine

    bool installed{};
    bool built_in{};           ///< The copy packaged with the program, not one in the user-data folder
    bool built_in_available{}; ///< A packaged copy exists on disk but is currently disabled
    bool local{};              ///< Installed from a file
    int revision{};  ///< The installed one's; 0 when it does not say
    QString version; ///< The installed one's upstream version
    qint64 installed_size{};
    QString folder; ///< The installed core's own folder (its licences), when it has one

    bool listed{};          ///< The index has it, for this computer
    int latest{};           ///< The index's newest revision this program can install
    QString latest_version; ///< Its upstream version
    qint64 download_size{};
    QString notes;         ///< What the newest revision changed
    QString needs_program; ///< "0.8.0" when only a newer Furoshiki can install it

    QString licence, source_url, source_commit, runs_on, saves_note;
    int previous{}; ///< The revision Roll back goes to; 0 when there is none to go back to
    bool has_previous{};
    QString pending; ///< What waits for a restart: "update", "remove", "rollback"
    bool crashed{};  ///< It was being started when the program stopped last

    bool removed{}; ///< Explicitly removed from this profile, still available for manual installation.

    [[nodiscard]] bool Suggest() const {
        return !installed && !removed && pending.isEmpty() && listed && download_size > 0 && needs_program.isEmpty();
    }

    [[nodiscard]] bool Update() const { return installed && !built_in && listed && !local && latest > revision && pending.isEmpty(); }
};

/// What the Cores page shows while a download runs.
struct CoreWork {
    bool busy{};
    QString id;
    QString doing; ///< "Installing PSP", "Checking PSP"
    qint64 done{}, total{};
    int queued{}; ///< Cores still to install after this one
};

class CoreShelf {
public:
    virtual ~CoreShelf() = default;

    /// Every core, installed or offered, in the page's order: consoles, then PC engines.
    [[nodiscard]] virtual QList<CoreRow> Cores() = 0;
    /// Fetches the index again.
    virtual void Refresh() = 0;
    [[nodiscard]] virtual bool Fetched() const = 0;
    /// The index could not be fetched; the rows are the installed cores and the index kept.
    [[nodiscard]] virtual bool Offline() const = 0;
    /// Why the index cannot be read ("Update Furoshiki to see newer cores."); empty when it can.
    [[nodiscard]] virtual QString IndexProblem() const = 0;
    [[nodiscard]] virtual CoreWork Work() const = 0;

    /// Installs or updates the given cores from the index, one after another.
    virtual void Install(const QStringList& ids) = 0;
    /// What a core's zip from a file is: its system, name and revision for the question asked
    /// before it is installed. False, with `error` for the user, when it is no core.
    [[nodiscard]] virtual bool LookAtFile(const QString& zip, QString& system, QString& name, int& revision,
                                          QString& error) = 0;
    virtual void InstallFile(const QString& zip) = 0;
    virtual void Cancel() = 0;
    virtual void Remove(const QString& id) = 0;
    /// Removes several cores under one lock and reports once.
    virtual void RemoveMany(const QStringList& ids) {
        for (const QString& id : ids) {
            Remove(id);
        }
    }
    virtual void RollBack(const QString& id) = 0;
    /// Ends the program and starts it again, for what waits for a restart.
    virtual void Restart() = 0;

    std::function<void()> changed;              ///< Rows or work changed
    std::function<void(const QString&)> say;    ///< A line for the status bar
};

/// The program's: defined in core_shelf.cpp. `hooks` connect it with what the program loaded.
struct CoreShelfHooks {
    std::function<bool(const QString& id)> loaded;  ///< The core's file is loaded in this program
    std::function<void()> cores_changed;            ///< A core was installed, updated or removed now
    std::function<void()> restart;
};
[[nodiscard]] std::unique_ptr<CoreShelf> MakeCoreShelf(const QString& program_folder, const QString& app_folder,
                                                       CoreShelfHooks hooks);

} // namespace Home
