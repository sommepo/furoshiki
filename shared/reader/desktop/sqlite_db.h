// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdexcept>
#include <QByteArray>
#include <QString>

struct sqlite3;
struct sqlite3_stmt;

namespace ReaderApp {

/// Something SQLite refused. The databases are the app's own, so this is not expected to happen.
class SqliteError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/**
 * A SQLite database file (or ":memory:"). Thin on purpose: the reader's two databases have the
 * same tables as the Android app's, and the queries are written out where they are used.
 *
 * One connection may be used from several threads, one at a time (SQLite's serialized mode).
 */
class SqliteDb {
public:
    /// One prepared statement. Bind, then Step until it returns false.
    class Statement {
    public:
        Statement(SqliteDb& db, const char* sql);
        ~Statement();
        Statement(const Statement&) = delete;
        Statement& operator=(const Statement&) = delete;

        /// Parameters are numbered from 1.
        Statement& Bind(int index, qint64 value);
        Statement& Bind(int index, const QString& value);
        Statement& BindBlob(int index, const QByteArray& value);
        /// Text already in UTF-8, which must stay as it is until the statement has run.
        Statement& BindUtf8(int index, const QByteArray& value);
        /// A blob that, likewise, must stay as it is until the statement has run.
        Statement& BindBlobInPlace(int index, const QByteArray& value);
        Statement& BindNull(int index);

        /// Runs to the next row. False when there is none (or the statement is done).
        bool Step();
        /// Runs a statement that returns nothing, and makes it ready to be bound again.
        void Run();
        void Reset();

        /// Columns are numbered from 0.
        [[nodiscard]] qint64 Int(int column) const;
        [[nodiscard]] QString Text(int column) const;
        [[nodiscard]] QByteArray Blob(int column) const;
        [[nodiscard]] bool IsNull(int column) const;

    private:
        sqlite3* handle;
        sqlite3_stmt* statement{};
    };

    SqliteDb() = default;
    ~SqliteDb();
    SqliteDb(const SqliteDb&) = delete;
    SqliteDb& operator=(const SqliteDb&) = delete;

    /// Opens (and creates) the file. Throws when it cannot.
    void Open(const QString& path);
    /// Opens a file that is someone else's (a local audio collection), to read only. Throws when
    /// it cannot.
    void OpenReadOnly(const QString& path);
    void Close();
    [[nodiscard]] bool IsOpen() const {
        return handle != nullptr;
    }

    void Exec(const char* sql);
    [[nodiscard]] qint64 LastInsertId() const;
    /// The schema version the file says it has (PRAGMA user_version).
    [[nodiscard]] int UserVersion();
    void SetUserVersion(int version);

    /// BEGIN on construction; ROLLBACK on destruction unless Commit was called.
    class Transaction {
    public:
        explicit Transaction(SqliteDb& db_);
        ~Transaction();
        void Commit();

    private:
        SqliteDb& db;
        bool done{};
    };

private:
    friend class Statement;
    sqlite3* handle{};
};

} // namespace ReaderApp
