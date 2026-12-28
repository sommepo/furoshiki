// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QWidget>
#include "controller_map.h"
#include "pad_names.h"
#include "pad_picture.h"
#include "page_theme.h"

namespace Home {

/**
 * The controller map: over the whole window, in the shelf's look, every action with the button
 * it is on and a Learn for each; a tab for all consoles and one for each console, whose own
 * mapping wins while its games play; the tab's controller drawn beside (the console's own, or
 * the one in the hand), the row's button lit on it, a button pressed glowing a moment. The controller works it (the window
 * hands it the buttons, ControllerScreen::Pressed), as do the mouse and the keys.
 */
class ControllerScreen : public QWidget {
public:
    using Look = PageTheme;
    struct Console {
        QString key, name; ///< "ps2", "PS2"; the first is all consoles ("", "ALL CONSOLES")
    };

    ControllerScreen(QWidget* over, Look look, ControllerMap::Store store, QList<Console> consoles,
                     std::function<void()> closed);

    /// Whether a press is to be learnt (the window then gives it here as it is, not as a key).
    [[nodiscard]] bool Learning() const { return learning >= 0; }
    /// A button of the controller went down or up (an input's id: "south", "grip1"): learnt
    /// while learning, else lit on the drawing and, from a controller, the screen's own keys.
    void Pressed(const QString& input, bool down, bool from_pad = true);
    /// The controller in the hand: SDL's name of it (empty: none), what it calls its buttons,
    /// whether the Steam Controller bridge has a Steam Controller (its drawing and grips), and
    /// whether the reader hears back grips of another (the Steam Deck's L4, L5, R4, R5).
    void SetHand(const QString& name, const PadNames::Names& names, bool steam, bool grips = false);
    /// A key (the keyboard's, or a controller's turned into one).
    void Key(int key);
    /// The pointer moved to, or a click at, a place on the 1280x720 sheet (page scripts' pictures).
    void ScriptPointer(const QPointF& sheet, bool click);
    /// The row in hand on the first shortcut (the list's Shortcuts), as the setup opens it.
    void ShowShortcuts();
    void Close();

    /// Lookup mode's own button or buttons (Settings, Lookup mode with) as inputs: "select",
    /// "select+south"; empty when it is always on during dialogue.
    std::function<QString()> read_start;
    /// Lookup mode put on an input learnt on its row: false where that is none of its own buttons.
    std::function<bool(const QString& input)> set_read_start;

protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override; ///< Follows the window's size

private:
    [[nodiscard]] double Scale() const;
    [[nodiscard]] QPointF ToSheet(const QPointF& at) const;
    [[nodiscard]] QString ConsoleKey() const;
    [[nodiscard]] const ControllerMap::Action& ActionAt(int row) const;
    [[nodiscard]] int Rows() const;
    void Learn(int row);
    /// A controller is in the hand: one that was named, a Steam Controller, or one heard from.
    [[nodiscard]] bool Connected() const { return !hand_name.isEmpty() || hand_steam || hand_grips || heard; }
    /// The row has a button of this tab's own, which can be taken off again.
    [[nodiscard]] bool Clearable(const QString& console, int row) const;
    void Stop();
    /// A shortcut's combo: the next of the presets (controllers.json "combos"), none after the last.
    /// The combo list over the map for a shortcut's row: none, then each preset with what is on it now.
    void OpenCombos(int row);
    /// The list's entry `at` (0 none, else Load().combos[at - 1]) put on the row's action.
    void ChooseCombo(int at);
    void PaintCombos(QPainter& p);
    /// What a shortcut's row shows it on: Lookup mode's own button first, then the map's.
    [[nodiscard]] QList<ControllerMap::Binding> RowBindings(int action, const QString& console) const;
    void Say(const QString& text);
    void ShowRow(int row);
    void PaintPad(QPainter& p, const QRectF& area);
    /// The consoles along one line, as many as there are: the line moves to keep the tab in hand
    /// in the middle, by the wheel, and by the arrow at an end that has more.
    void PaintTabs(QPainter& p, bool asking);

    Look look;
    ControllerMap::Store store;
    QList<Console> consoles;
    std::function<void()> closed;
    QList<ControllerMap::Action> actions;
    /// The list on the right: the console's own buttons, then the shortcuts, a head over each.
    struct Line {
        enum Kind { Head, Game, Shortcut } kind;
        QString id;    ///< A game button's
        QString label;
        int action{-1}; ///< A shortcut's, in `actions`
    };
    QList<Line> lines;
    /// The input wizard: every button of the tab's console asked for in turn, the controller's
    /// press its answer. While it runs every button is its own: nothing moves about the screen.
    QStringList wizard_steps; ///< Empty: not running
    int wizard_at{0};
    QHash<QString, QString> wizard_got;
    QSet<QString> wizard_held;
    qint64 wizard_since{0};
    QString wizard_note;
    void StartWizard();
    void WizardStep(const QString& input);
    void WizardBack();
    void EndWizard(bool keep);
    [[nodiscard]] QString GameName(const QString& id) const;
    void Build();
    [[nodiscard]] QString HandName(const QString& input) const;
    /// The controller in the hand.
    [[nodiscard]] const ControllerMap::Pad& HandPad() const;
    /// The tab is a console's whose own controller is known.
    [[nodiscard]] bool HasConsolePad() const;
    /// The pad the tab draws and lists: the console's own, else the controller in the hand.
    [[nodiscard]] const ControllerMap::Pad& ConsolePad() const;
    /// Where the tab's drawing has a button of the list: the console's A, wherever it is printed.
    [[nodiscard]] QString SpotOf(const QString& id) const;
    /// A button's name on a drawn pad (the common gamepad's by the pad in the hand).
    [[nodiscard]] QString LabelIn(const ControllerMap::Pad& pad, const QString& id) const;
    QString hand_name;
    PadNames::Names hand_names = PadNames::OfFamily(PadNames::Xbox);
    bool hand_steam{};
    bool heard{}; ///< A press came from a controller that has no name here
    bool hand_grips{}; ///< Back grips heard beside the controller (reader_pad.h), drawn as the Steam Controller's are
    int tab{0};
    int row{0};
    int hover{-1};
    int hover_kind{-1}; ///< What under the pointer on the `hover` row: 1 the row, 2 its button, 7 its Combo, 9 the × that clears it
    int combos_for{-1};  ///< The row whose combo list is open; -1 none
    int combos_at{0};    ///< The list's entry in hand
    int combos_hover{-1};
    int learning{-1};
    double top{0};
    double strip{0};        ///< How far the line of consoles is moved to the left
    double strip_to{0};     ///< Where it is going
    int strip_tab{-1};      ///< The tab it was last moved for
    qint64 strip_at{0};
    qint64 learn_since{0};
    QSet<QString> lit;
    QHash<QString, qint64> lit_at; ///< When a button last went down, for its glow
    QString notice;
    qint64 notice_at{0};
    QElapsedTimer clock;
    PadPicture picture;
    QTimer frames;
    bool leaving{};
    qint64 left_at{0};
    struct Hit {
        QRectF area;
        int kind; ///< 0 a tab, 1 a row, 2 a row's button, 3 Same as all consoles, 7 a row's Combo, 8 a combo list's entry, 9 a row's ×, 10 the tabs' arrow (-1, 1)
        int index;
    };
    QList<Hit> hits;
};

} // namespace Home
