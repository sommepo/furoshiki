// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QList>
#include <QPointer>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QWidget>
#include "page_theme.h"

class QLineEdit;
class QPlainTextEdit;

namespace Home {

/**
 * The card that asks: for something typed (a number, an address, a name, a few lines), or a
 * question with its answers on buttons. It stands over the window with the page dimmed behind it,
 * takes every key until it closes, and works by mouse, keyboard and controller.
 *
 *   // A number. What is typed outside the range becomes the nearest number in it.
 *   AskCard::Number(window(), QStringLiteral("Port"), 6677, 1024, 65535, 1, [](int port) { ... });
 *
 *   // A text, checked as it is typed.
 *   AskCard::Question name;
 *   name.title = QStringLiteral("Name in the popup");
 *   name.field = AskCard::Field::Line;
 *   name.text = own_name;
 *   name.hint = QStringLiteral("Leave it empty to use the dictionary's own name");
 *   AskCard::Open(window(), name, [](const QString& typed) { ... });
 *
 *   // A question. Cancel is in hand at first when `careful` is set.
 *   AskCard::Question remove;
 *   remove.title = QStringLiteral("Delete “%1”?").arg(title);
 *   remove.body = QStringLiteral("Its entries are removed from this computer. This can't be undone.");
 *   remove.accept = QStringLiteral("Delete");
 *   remove.careful = true;
 *   AskCard::Open(window(), remove, [](const QString&) { ... });
 *
 *   // What to download: a switch for each, and Download while one of them is on.
 *   AskCard::Question fetch;
 *   fetch.title = QStringLiteral("Download dictionaries");
 *   fetch.options = {{QStringLiteral("JMdict"), QStringLiteral("WORDS · 15 MB")}};
 *   fetch.accept = QStringLiteral("Download");
 *   fetch.chosen = [](const QList<bool>& on) { ... };
 *   AskCard::Open(window(), fetch);
 *
 * Titles, texts and buttons are given in sentence case; the buttons are drawn in capitals.
 * `accepted` runs after the card has begun to close, so it may open another card or a list.
 */
class AskCard : public QWidget {
public:
    enum class Field { None, Line, Password, Lines };

    /// What a check says of the text typed so far.
    struct Checked {
        QString mistake;  ///< Shown under the field in place of the hint; empty: all is well
        bool refused{};   ///< The text cannot be taken as it is: the card stays open
        bool settling{};  ///< More typing may correct it: shown only after a pause
    };
    /// Another answer beside the two ("Keep both"), left of Cancel.
    struct Answer {
        QString label;
        std::function<void()> run;
    };
    /// A thing that can be chosen or left out: a row with a switch.
    struct Option {
        QString name;
        QString detail; ///< Beside it, in small capitals ("WORDS · 15 MB")
        bool on{true};
    };
    struct Question {
        QString title;
        QString body; ///< Under the title, over as many lines as it takes
        Field field{Field::None};
        QString text;        ///< What the field starts with, all of it selected
        QString placeholder; ///< Shown in the empty field
        QString hint;        ///< Under the field ("1024 to 65535")
        std::function<Checked(const QString& text)> check;
        /// Up and down in a Line field give this text for the one there (a number's next step).
        std::function<QString(const QString& text, int by)> step;
        QString accept{QStringLiteral("Save")};
        QString cancel{QStringLiteral("Cancel")}; ///< Empty: no such button
        QList<Answer> others;
        /// Rows under the body. The accept button is refused while every one of them is off.
        QList<Option> options;
        /// With `options`: hears which are on, in place of `accepted`.
        std::function<void(const QList<bool>& on)> chosen;
        bool careful{}; ///< Something is lost by accepting: Cancel is in hand at first
        std::function<void()> cancelled;
        /// The page that asks, where it is only a part of `over`: the card stands in the middle of
        /// it, closes when it is hidden, and does nothing more once it is gone.
        QPointer<QWidget> page;
    };

    /// The page's colours and type at the window's size. The program sets where they come from.
    struct Colours {
        ThemeColours theme;
        QColor card, on_accent;
        QFont title, body, field_text, note, small, button;
        double scale{1}; ///< The window's pixels for one of the page's
        QRectF centre;   ///< Where on the window the card is centred; empty: the whole window
    };
    static std::function<Colours(QWidget* over)>& Theme() {
        static std::function<Colours(QWidget*)> theme;
        return theme;
    }
    /// The program's sounds: 0 a move, 1 taken, 2 left, 3 refused.
    static std::function<void(int which)>& Sound() {
        static std::function<void(int)> sound;
        return sound;
    }

    /// Opens over `over` (its whole area). Null where the program has set no Theme.
    static AskCard* Open(QWidget* over, const Question& question, std::function<void(const QString& text)> accepted = {});
    /// A number between `low` and `high`, with the range as the hint; `more` goes after it
    /// ("0 for off"). Up and down change it by `step`.
    static AskCard* Number(QWidget* over, const QString& title, int now, int low, int high, int step,
                           std::function<void(int)> accepted, const QString& more = {});
    /// The card that is up, or null. A window with its own way for keys (a controller's) hands
    /// them to it.
    static AskCard* Current();

    /// True always: nothing reaches the page while the card is up.
    bool Key(int key);
    /// Puts `text` into the field, as typing does (a page script's word).
    void Type(const QString& text);
    [[nodiscard]] bool Leaving() const {
        return leaving;
    }
    [[nodiscard]] const Question& Asked() const {
        return question;
    }
    /// For the tests: whether Cancel is in hand, and the accept button's place in the window.
    [[nodiscard]] bool CancelInHand() const;
    [[nodiscard]] QRectF AcceptPlace() const;
    /// The number that `text` stands for as Number takes it, brought into the range; `ok` false
    /// where it is no number.
    static int Nearest(const QString& text, int low, int high, bool* ok);
    static Checked CheckNumber(const QString& text, int low, int high);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool focusNextPrevChild(bool next) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Button {
        QString label;
        QRectF area;
        int does{}; ///< -1 cancel, -2 accept, else one of `others`
    };
    AskCard(QWidget* over, const Question& question, std::function<void(const QString&)> accepted);
    void Lay();
    void Hold(int part); ///< The field (-1), a row or a button in hand
    void Press(int part);
    void Switch(int option, bool on);
    void Accept();
    void Cancel();
    void Leave(std::function<void()> then);
    void Check(bool now);
    [[nodiscard]] QString Text() const;
    [[nodiscard]] QWidget* Edit() const;
    [[nodiscard]] int PartAt(const QPointF& at) const;
    [[nodiscard]] int Options() const;     ///< How many rows; the buttons are counted after them
    [[nodiscard]] int AcceptButton() const;
    [[nodiscard]] int CancelButton() const; ///< Or -1
    [[nodiscard]] bool Can() const;        ///< Whether there is anything to accept

    Question question;
    std::function<void(const QString&)> accepted;
    bool had_page{};
    Colours colours;
    QLineEdit* line{};
    QPlainTextEdit* lines{};
    QList<Button> buttons;
    QList<QRectF> option_at;
    QRectF card, title_at, body_at, field_at, note_at;
    int held{-1};
    int hover{-1};
    QString mistake;
    QTimer settle;
    QElapsedTimer clock;
    QTimer frames;
    bool leaving{};
    qint64 left_at{};
};

/// A name in a question's title, as it is written, cut in its middle where it is very long.
[[nodiscard]] QString QuotedName(const QString& name);
/// Several names in a line, the first few: “A”, “B”, “C” and 4 more.
[[nodiscard]] QString QuotedNames(const QStringList& names);

} // namespace Home
