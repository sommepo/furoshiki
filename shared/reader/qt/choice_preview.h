// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QAbstractItemView>
#include <QComboBox>
#include <QEvent>
#include <QObject>

namespace ReaderUi {

/**
 * Live-previews combo box items while the drop-down is open. Calls [preview] with the
 * highlighted item index as the pointer or keyboard moves through [box], and calls [preview]
 * with -1 when the drop-down closes so callers can restore the active setting.
 */
inline void PreviewWhileOpen(QComboBox* box, std::function<void(int index)> preview) {
    class Closed : public QObject {
    public:
        Closed(QObject* parent, std::function<void()> told) : QObject(parent), told(std::move(told)) {}
        bool eventFilter(QObject*, QEvent* event) override {
            if (event->type() == QEvent::Hide) {
                told();
            }
            return false;
        }

    private:
        std::function<void()> told;
    };
    QObject::connect(box, &QComboBox::highlighted, box, [box, preview](int index) {
        if (box->view() != nullptr && box->view()->isVisible()) {
            preview(index);
        }
    });
    if (box->view() != nullptr) {
        QWidget* list = box->view()->window(); // the drop-down's own window
        list->installEventFilter(new Closed(box, [preview] { preview(-1); }));
    }
}

} // namespace ReaderUi
