// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
#include <utility>
#include <QList>
#include <QSet>
#include <QtGlobal>

namespace Home {

/**
 * The changes made to a list's order, to go back through and forward again. A dictionary that was
 * deleted or added since is no reason to forget them: an earlier order is given without the ones
 * that are gone, and with each new one after the one it follows now.
 */
class OrderHistory {
public:
    using Order = QList<qint64>;

    /// The order was changed from `before` to `after`: what was undone cannot be redone any more.
    void Changed(const Order& before, const Order& after) {
        if (before == after) {
            return;
        }
        back.append(before);
        if (back.size() > Most) {
            back.removeFirst();
        }
        forward.clear();
    }

    /// The order before the last change that still differs from `now`, for the list to take;
    /// nothing when there is none.
    [[nodiscard]] std::optional<Order> Undo(const Order& now) {
        return Step(back, forward, now);
    }

    [[nodiscard]] std::optional<Order> Redo(const Order& now) {
        return Step(forward, back, now);
    }

    [[nodiscard]] bool CanUndo(const Order& now) const {
        return Can(back, now);
    }
    [[nodiscard]] bool CanRedo(const Order& now) const {
        return Can(forward, now);
    }

    void Clear() {
        back.clear();
        forward.clear();
    }

    /// `order` for the things there are `now`.
    [[nodiscard]] static Order Fit(const Order& order, const Order& now) {
        const QSet<qint64> here(now.cbegin(), now.cend());
        Order out;
        for (const qint64 id : order) {
            if (here.contains(id)) {
                out.append(id);
            }
        }
        for (qsizetype i = 0; i < now.size(); ++i) {
            if (!order.contains(now[i])) {
                out.insert(i == 0 ? 0 : out.indexOf(now[i - 1]) + 1, now[i]);
            }
        }
        return out;
    }

private:
    static constexpr qsizetype Most = 200;

    [[nodiscard]] static std::optional<Order> Step(QList<Order>& from, QList<Order>& to, const Order& now) {
        while (!from.isEmpty()) {
            const Order order = Fit(from.takeLast(), now);
            if (order != now) {
                to.append(now);
                return order;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] static bool Can(const QList<Order>& from, const Order& now) {
        for (const Order& order : from) {
            if (Fit(order, now) != now) {
                return true;
            }
        }
        return false;
    }

    QList<Order> back, forward;
};

} // namespace Home
