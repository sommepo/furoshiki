// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <vector>
#include "choice_picker.h"

namespace Home {

/// A row of a section: what it is called, what it stands at ("ON"), whether it opens a list in
/// the rows' place, and what it does.
struct MenuRow {
    QString label;
    QString value;
    bool opens{};
    std::function<void()> take;
};

struct MenuSection {
    QString name;
    std::vector<MenuRow> rows;
};

/**
 * The Game menu: its sections at the left, the rows of the one in hand beside them, in a card that
 * keeps its size. Left and Right, Q and E, or L1 and R1 change section and stop at both ends.
 *
 * A list that belongs to a row (the save slots, a question before something is lost) stands in the
 * rows' place with its own title (ShowList). Its first row goes back, and so do Left and Escape.
 *
 * Taking a row starts the menu's way out, as with every picker. What the row does may call
 * SetSections or ShowList, and the menu then stays up with the new rows.
 */
class SectionMenu : public ChoicePicker {
public:
    /// The foot's words while a controller is the input, as PadFoot; `turns`: with the buttons
    /// that change section.
    static std::function<QString(bool turns)>& PadKeys() {
        static std::function<QString(bool)> keys;
        return keys;
    }

    /// Opens over `over` at the section and row named; the first of each where there is none.
    static SectionMenu* Open(QWidget* over, const Colours& colours, std::vector<MenuSection> sections, const QString& section,
                             const QString& row);

    /// Other rows, with the section and row in hand kept where none is named. Closes a list.
    void SetSections(std::vector<MenuSection> now, const QString& section = {}, const QString& row = {});
    /// The rows as they are now, for a menu that stands as it is: nothing while a list is up.
    void Refresh(std::vector<MenuSection> now);
    /// A list in the rows' place. A label's part after the first "  ·  " stands at the right.
    /// `picked` hears the row taken; 0 is the way back.
    void ShowList(const QString& title, const QStringList& labels, int now, const std::function<void(int)>& picked, const QString& note);
    bool Key(int key) override;

    [[nodiscard]] bool InList() const {
        return list != nullptr;
    }
    /// The list's title, or the menu's.
    [[nodiscard]] const QString& Title() const {
        return title;
    }
    /// The section in hand.
    [[nodiscard]] QString Section() const;
    /// "Game › Resume", or "Save state › Slot 1" in a list, for the tests.
    [[nodiscard]] QString Said() const;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    using ChoicePicker::ChoicePicker;
    void Place(const QString& section, const QString& row);
    void Turn(int to);
    void Choose(int index);
    void Take(int index);
    /// Up again, after a row was taken.
    void Stay();
    [[nodiscard]] double RowTall() const;
    [[nodiscard]] double NoteTall() const;
    [[nodiscard]] int Shown() const;
    [[nodiscard]] double RailWide() const;
    [[nodiscard]] QRectF Card() const;
    [[nodiscard]] QRectF Rail(int index) const;
    [[nodiscard]] QRectF RowsArea() const;
    [[nodiscard]] int RailAt(const QPointF& at) const;
    [[nodiscard]] int RowAt(const QPointF& at) const;
    [[nodiscard]] const std::vector<MenuRow>& Rows() const;

    std::vector<MenuSection> sections;
    int section_now{};
    int row_kept{}; ///< The section's row that the list was opened from
    QString row_kept_label;
    std::unique_ptr<std::vector<MenuRow>> list; ///< The list in the rows' place, or none
    QString list_note;
    QPointF pointer_at{-1, -1};
    qint64 stepped_at{-1000}; ///< When Up or Down last came, to tell a held key
    qint64 turned_at{-1000};  ///< The same of the keys that change section
    bool turned_back{};       ///< The last of those left a list
};

} // namespace Home
