// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <QString>
#include <QWidget>

class QTextDocument;
namespace ReaderUi {
class PopupWeb;
}

namespace Home {

/**
 * The front and the back of a card side by side (Anki::CardPage), in the popup's web engine. Each side
 * is in a frame that runs no script. Without an engine Qt's own HTML draws them, which knows less CSS.
 */
class CardPreview : public QWidget {
public:
    explicit CardPreview(QWidget* parent);
    ~CardPreview() override;

    void SetPages(const QString& front, const QString& back);
    void ScrollBy(int pixels);

    static constexpr int Gap = 12;

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    void Send();
    [[nodiscard]] QRect Side(int index) const;

    ReaderUi::PopupWeb* web{};
    std::array<QString, 2> pages;
    std::array<QTextDocument*, 2> plain{};
    std::array<int, 2> scrolled{};
};

} // namespace Home
