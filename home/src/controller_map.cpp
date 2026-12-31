// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include "controller_map.h"
#include "reader/core/console.h"
#include "reader/desktop/settings.h"

namespace Home::ControllerMap {

namespace {

const QString ButtonAction = QStringLiteral("reader_button_action_");
const QString BackButton = QStringLiteral("reader_back_button_");
const QString PadButton = QStringLiteral("pad_button_");
const QString ChordAction = QStringLiteral("reader_chord_action_");

/// Every two buttons that can be held together (the numbered inputs, not the back grips): their
/// key ("reader_chord_action_108_109", the lower number first) and their id ("start+select").
struct ChordSlot {
    QString key, id;
};
const QList<ChordSlot>& ChordSlots();

QList<Key> KeysOf(const QJsonArray& array) {
    QList<Key> out;
    for (const QJsonValue& value : array) {
        const QJsonObject o = value.toObject();
        Key key;
        key.id = o.value(QStringLiteral("id")).toString();
        key.label = o.value(QStringLiteral("label")).toString();
        key.glyph = ParsePath(o.value(QStringLiteral("glyph")).toString());
        key.quiet = o.value(QStringLiteral("quiet")).toBool();
        key.size = o.value(QStringLiteral("size")).toDouble(key.size);
        out.append(key);
    }
    return out;
}

/// The key a binding of `action` to the input numbered `number` is kept in.
QString NoneOf(const QString& key) {
    return key.startsWith(ButtonAction) || key.startsWith(BackButton) || key.startsWith(ChordAction) ? QStringLiteral("none")
                                                                                                    : QStringLiteral("-1");
}

QString DefaultOf(const QString& key) {
    if (key == ReaderApp::ReaderSettings::KeyCursorButton) {
        return QString::number(Reader::ConsoleTraits::CursorButtonDefault);
    }
    if (key == ReaderApp::ReaderSettings::KeyMenuButton) {
        return QString::number(Reader::ConsoleTraits::MenuButtonDefault);
    }
    if (key == ReaderApp::ReaderSettings::KeyStatsButton) {
        return QStringLiteral("-1");
    }
    if (key.startsWith(BackButton)) {
        const QString action = ReaderApp::ReaderSettings::DefaultBackButtonAction(key.mid(BackButton.size()).toInt());
        return action.isEmpty() ? QStringLiteral("none") : action;
    }
    if (key.startsWith(PadButton)) {
        return key.mid(PadButton.size()); // each console button on its own
    }
    return QStringLiteral("none");
}

const QList<ChordSlot>& ChordSlots() {
    static const QList<ChordSlot> pairs = [] {
        QList<ChordSlot> out;
        QList<const Input*> numbered;
        for (const Input& input : Load().inputs) {
            if (input.number >= 0) {
                numbered.append(&input);
            }
        }
        std::sort(numbered.begin(), numbered.end(), [](const Input* a, const Input* b) { return a->number < b->number; });
        for (int i = 0; i < numbered.size(); ++i) {
            for (int j = i + 1; j < numbered.size(); ++j) {
                out.append({ChordAction + QString::number(numbered[i]->number) + QLatin1Char('_') + QString::number(numbered[j]->number),
                            numbered[i]->id + QLatin1Char('+') + numbered[j]->id});
            }
        }
        return out;
    }();
    return pairs;
}

/// The slot of two buttons by their ids, in either order; null where it is no chord.
const ChordSlot* ChordOf(const QString& id) {
    const QStringList parts = id.split(QLatin1Char('+'));
    if (parts.size() != 2) {
        return nullptr;
    }
    for (const ChordSlot& slot : ChordSlots()) {
        if (slot.id == parts[0] + QLatin1Char('+') + parts[1] || slot.id == parts[1] + QLatin1Char('+') + parts[0]) {
            return &slot;
        }
    }
    return nullptr;
}

/// A chord as it is said: in the order a preset has it ("select+l1", not "l1+select").
QString ShownId(const ChordSlot& slot) {
    for (const QString& preset : Load().combos) {
        if (ChordOf(preset) == &slot) {
            return preset;
        }
    }
    return slot.id;
}

} // namespace

QList<ChordBinding> Chords(const Store& store, const QString& console) {
    QList<ChordBinding> out;
    for (const ChordSlot& slot : ChordSlots()) {
        const QString action = Resolved(store, slot.key, console);
        if (!action.isEmpty() && action != QStringLiteral("none")) {
            const QStringList parts = slot.id.split(QLatin1Char('+'));
            out.append({InputById(parts[0])->number, InputById(parts[1])->number, slot.id, action});
        }
    }
    return out;
}

QString Pad::LabelOf(const QString& id) const {
    for (const Key& key : keys) {
        if (key.id == id) {
            return key.label;
        }
    }
    return {};
}

QPainterPath ParsePath(const QString& text) {
    QPainterPath path;
    static const QRegularExpression token(QStringLiteral("[MLCQZmlcqz]|-?[0-9]*\\.?[0-9]+"));
    QStringList parts;
    for (auto it = token.globalMatch(text); it.hasNext();) {
        parts.append(it.next().captured(0));
    }
    QChar command;
    int i = 0;
    const auto number = [&]() { return i < parts.size() ? parts[i++].toDouble() : 0.0; };
    while (i < parts.size()) {
        if (parts[i].size() == 1 && parts[i][0].isLetter()) {
            command = parts[i][0].toUpper();
            ++i;
        }
        if (command == QLatin1Char('M')) {
            const double x = number(), y = number();
            path.moveTo(x, y);
            command = QLatin1Char('L'); // more pairs after M are lines
        } else if (command == QLatin1Char('L')) {
            const double x = number(), y = number();
            path.lineTo(x, y);
        } else if (command == QLatin1Char('C')) {
            const double a = number(), b = number(), c = number(), d = number(), x = number(), y = number();
            path.cubicTo(a, b, c, d, x, y);
        } else if (command == QLatin1Char('Q')) {
            const double a = number(), b = number(), x = number(), y = number();
            path.quadTo(a, b, x, y);
        } else if (command == QLatin1Char('Z')) {
            path.closeSubpath();
        } else {
            ++i; // something this reader does not draw
        }
    }
    return path;
}

const Data& Load() {
    static const Data data = [] {
        Data out;
        QFile file(QStringLiteral(":/controllers/controllers.json"));
        if (!file.open(QIODevice::ReadOnly)) {
            return out;
        }
        const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        for (const QJsonValue& value : root.value(QStringLiteral("inputs")).toArray()) {
            const QJsonObject o = value.toObject();
            out.inputs.append({o.value(QStringLiteral("id")).toString(), o.value(QStringLiteral("number")).toInt(-1),
                               o.value(QStringLiteral("back")).toInt(0), o.value(QStringLiteral("label")).toString()});
        }
        for (const QJsonValue& value : root.value(QStringLiteral("actions")).toArray()) {
            const QJsonObject o = value.toObject();
#ifdef READER_NO_EXPLAIN
            if (o.value(QStringLiteral("id")).toString() == QStringLiteral("reader_explain")) {
                continue;
            }
#endif
#ifndef READER_ROADMAP_FEATURES
            if (o.value(QStringLiteral("roadmap")).toBool()) {
                continue;
            }
#endif
#ifdef READER_NO_DEV_FEATURES
            if (o.value(QStringLiteral("dev")).toBool()) {
                continue;
            }
#endif
            // What the desktop calls it, where that is not Android's word.
            const QString own = o.value(QStringLiteral("desktop_label")).toString();
            out.actions.append({o.value(QStringLiteral("id")).toString(), own.isEmpty() ? o.value(QStringLiteral("label")).toString() : own,
                                o.value(QStringLiteral("setting")).toString(), o.value(QStringLiteral("held")).toBool(),
                                o.value(QStringLiteral("desktop")).toBool()});
        }
        for (const QJsonValue& value : root.value(QStringLiteral("combos")).toArray()) {
            out.combos.append(value.toString());
        }
        const QJsonObject consoles = root.value(QStringLiteral("consoles")).toObject();
        for (auto it = consoles.begin(); it != consoles.end(); ++it) {
            out.pad_of.insert(it.key(), it.value().toString());
        }
        const QJsonObject pads = root.value(QStringLiteral("pads")).toObject();
        for (auto it = pads.begin(); it != pads.end(); ++it) {
            QJsonObject o = it.value().toObject();
            const QString name = o.value(QStringLiteral("name")).toString();
            QString model = it.key();
            if (o.contains(QStringLiteral("same_as"))) {
                model = o.value(QStringLiteral("same_as")).toString();
                o = pads.value(o.value(QStringLiteral("same_as")).toString()).toObject();
            }
            Pad pad;
            pad.id = it.key();
            pad.name = name;
            pad.model = model;
            pad.keys = KeysOf(o.value(QStringLiteral("keys")).toArray());
            out.pads.insert(pad.id, pad);
        }
        return out;
    }();
    return data;
}

const Pad& PadOf(const QString& console) {
    const Data& data = Load();
    const QString id = data.pad_of.value(console.isEmpty() ? QStringLiteral("all") : console, data.pad_of.value(QStringLiteral("all")));
    static const Pad none;
    const auto found = data.pads.constFind(id);
    if (found != data.pads.constEnd()) {
        return *found;
    }
    const auto steam = data.pads.constFind(data.pad_of.value(QStringLiteral("all")));
    return steam != data.pads.constEnd() ? *steam : none;
}

const Input* InputById(const QString& id) {
    for (const Input& input : Load().inputs) {
        if (input.id == id) {
            return &input;
        }
    }
    return nullptr;
}

const Input* InputByNumber(int number) {
    for (const Input& input : Load().inputs) {
        if (input.number >= 0 && input.number == number) {
            return &input;
        }
    }
    return nullptr;
}

QString NameOf(const Pad& pad, const QString& id) {
    const QString own = pad.LabelOf(id);
    if (!own.isEmpty()) {
        return own;
    }
    if (const Input* input = InputById(id); input != nullptr && !input->label.isEmpty()) {
        return input->label;
    }
    static const QHash<QString, QString> arrows{{QStringLiteral("up"), QStringLiteral("↑")}, {QStringLiteral("down"), QStringLiteral("↓")},
                                                {QStringLiteral("left"), QStringLiteral("←")}, {QStringLiteral("right"), QStringLiteral("→")}};
    return arrows.value(id, id.toUpper());
}

QString SpotOf(const Pad& pad, const QString& id, const QString& mark) {
    for (const Key& key : pad.keys) {
        if (!mark.isEmpty() && key.label == mark) {
            return key.id;
        }
    }
    return id;
}

QStringList Keys() {
    QStringList keys{ReaderApp::ReaderSettings::KeyCursorButton, ReaderApp::ReaderSettings::KeyMenuButton,
                     ReaderApp::ReaderSettings::KeyStatsButton};
    for (const Input& input : Load().inputs) {
        keys.append(input.back > 0 ? BackButton + QString::number(input.back) : ButtonAction + QString::number(input.number));
    }
    for (const Input& input : Load().inputs) {
        if (input.number >= 0) {
            keys.append(PadButton + input.id);
        }
    }
    for (const ChordSlot& slot : ChordSlots()) {
        keys.append(slot.key);
    }
    return keys;
}

QStringList GameButtons(const Pad& pad) {
    QStringList out;
    for (const Key& key : pad.keys) {
        if (!out.contains(key.id)) {
            out.append(key.id);
        }
    }
    // As a hand goes over a pad: the directions, the four, the shoulders, the sticks, the two in the middle.
    static const QStringList order{QStringLiteral("up"), QStringLiteral("down"), QStringLiteral("left"), QStringLiteral("right"),
                                   QStringLiteral("south"), QStringLiteral("east"), QStringLiteral("west"), QStringLiteral("north"),
                                   QStringLiteral("l1"), QStringLiteral("r1"), QStringLiteral("l2"), QStringLiteral("r2"),
                                   QStringLiteral("l3"), QStringLiteral("r3"), QStringLiteral("select"), QStringLiteral("start")};
    std::sort(out.begin(), out.end(), [](const QString& a, const QString& b) { return order.indexOf(a) < order.indexOf(b); });
    return out;
}

QString GameSource(const Store& store, const QString& button, const QString& console, bool* inherited, bool* changed) {
    const QString source = Resolved(store, PadButton + button, console, inherited);
    if (changed != nullptr) {
        *changed = source != button;
    }
    return source;
}

bool AssignGame(const Store& store, const QString& button, const QString& input, const QString& console, bool backs) {
    const Input* physical = InputById(input);
    if (physical == nullptr || (physical->number < 0 && !(backs && physical->back > 0))) {
        return false;
    }
    if (physical->back > 0) {
        store.set(BackButton + QString::number(physical->back), QStringLiteral("none"), console);
    }
    const QString before = GameSource(store, button, console);
    // The console's button that was on that input takes the one this leaves.
    for (const Input& other : Load().inputs) {
        if (other.number >= 0 && other.id != button && GameSource(store, other.id, console) == input) {
            store.set(PadButton + other.id, before, console);
        }
    }
    store.set(PadButton + button, input, console);
    if (store.save) {
        store.save();
    }
    return true;
}

void SetGame(const Store& store, const QHash<QString, QString>& given, const QString& console) {
    QHash<QString, QString> before;
    for (const Input& input : Load().inputs) {
        if (input.number >= 0) {
            before.insert(input.id, GameSource(store, input.id, console));
        }
    }
    const QList<QString> taken = given.values();
    for (auto it = given.cbegin(); it != given.cend(); ++it) {
        store.set(PadButton + it.key(), it.value(), console);
        if (const Input* input = InputById(it.value()); input != nullptr && input->back > 0) {
            store.set(BackButton + QString::number(input->back), QStringLiteral("none"), console);
        }
    }
    for (auto it = before.cbegin(); it != before.cend(); ++it) {
        if (!given.contains(it.key()) && taken.contains(it.value())) {
            store.set(PadButton + it.key(), QStringLiteral("none"), console);
        }
    }
    if (store.save) {
        store.save();
    }
}

void ClearGame(const Store& store, const QString& button, const QString& console) {
    // Its own again; in a console's layer, said outright where all consoles have it elsewhere.
    const QString all = console.isEmpty() ? QString() : Resolved(store, PadButton + button, {});
    store.set(PadButton + button, console.isEmpty() || all == button ? QString() : button, console);
    if (store.save) {
        store.save();
    }
}

QString Resolved(const Store& store, const QString& key, const QString& console, bool* inherited) {
    if (inherited != nullptr) {
        *inherited = false;
    }
    if (!console.isEmpty()) {
        const QString own = store.get(key, console);
        if (!own.isEmpty()) {
            return own;
        }
        if (inherited != nullptr) {
            *inherited = true;
        }
    }
    const QString all = store.get(key, {});
    return all.isEmpty() ? DefaultOf(key) : all;
}

QList<Binding> BindingsOf(const Store& store, const Action& action, const QString& console) {
    QList<Binding> out;
    bool inherited = false;
    if (!action.setting.isEmpty()) {
        const int number = Resolved(store, action.setting, console, &inherited).toInt();
        if (const Input* input = InputByNumber(number)) {
            out.append({input->id, inherited});
        }
    }
    for (const Input& input : Load().inputs) {
        const QString key = input.back > 0 ? BackButton + QString::number(input.back) : ButtonAction + QString::number(input.number);
        if (Resolved(store, key, console, &inherited) == action.id) {
            out.append({input.id, inherited});
        }
    }
    for (const ChordSlot& slot : ChordSlots()) {
        if (Resolved(store, slot.key, console, &inherited) == action.id) {
            out.append({ShownId(slot), inherited});
        }
    }
    return out;
}

QString ActionOn(const Store& store, const QString& id, const QString& console) {
    for (const Action& action : Load().actions) {
        for (const Binding& binding : BindingsOf(store, action, console)) {
            if (binding.input == id) {
                return action.id;
            }
        }
    }
    return {};
}

namespace {

/// Takes the action off every single input in that layer; its combo stays.
void ClearButtons(const Store& store, const Action& action, const QString& console) {
    if (!action.setting.isEmpty() && Resolved(store, action.setting, console).toInt() >= 0) {
        store.set(action.setting, QStringLiteral("-1"), console);
    }
    for (const Input& input : Load().inputs) {
        const QString key = input.back > 0 ? BackButton + QString::number(input.back) : ButtonAction + QString::number(input.number);
        if (Resolved(store, key, console) == action.id) {
            store.set(key, QStringLiteral("none"), console);
        }
    }
}

} // namespace

void Clear(const Store& store, const Action& action, const QString& console) {
    ClearButtons(store, action, console);
    for (const ChordSlot& slot : ChordSlots()) {
        if (Resolved(store, slot.key, console) == action.id) {
            store.set(slot.key, QStringLiteral("none"), console);
        }
    }
}

bool Assign(const Store& store, const Action& action, const QString& id, const QString& console) {
    // Two buttons held together: the action leaves where it was, and what was on them leaves them.
    if (const ChordSlot* chord = ChordOf(id)) {
        Clear(store, action, console);
        store.set(chord->key, action.id, console);
        if (store.save) {
            store.save();
        }
        return true;
    }
    const Input* input = InputById(id);
    if (input == nullptr || (action.held && input->back > 0)) {
        return false;
    }
    // The action leaves the button it was on (its combo stays), and what was on the input leaves it.
    ClearButtons(store, action, console);
    if (input->back > 0) {
        for (const Input& other : Load().inputs) {
            if (other.number >= 0 && GameSource(store, other.id, console) == id) {
                store.set(PadButton + other.id, other.id, console); // the game's button is on its own again
            }
        }
    }
    if (input->number >= 0) {
        for (const Action& other : Load().actions) {
            if (!other.setting.isEmpty() && Resolved(store, other.setting, console).toInt() == input->number) {
                store.set(other.setting, QStringLiteral("-1"), console);
            }
        }
    }
    const QString key = input->back > 0 ? BackButton + QString::number(input->back) : ButtonAction + QString::number(input->number);
    if (!action.setting.isEmpty() && input->number >= 0) {
        store.set(key, QStringLiteral("none"), console);
        store.set(action.setting, QString::number(input->number), console);
    } else {
        store.set(key, action.id, console);
    }
    if (store.save) {
        store.save();
    }
    return true;
}

QString ComboOf(const Store& store, const Action& action, const QString& console, bool* inherited) {
    if (inherited != nullptr) {
        *inherited = false;
    }
    for (const ChordSlot& slot : ChordSlots()) {
        bool from_all = false;
        if (Resolved(store, slot.key, console, &from_all) == action.id) {
            if (inherited != nullptr) {
                *inherited = from_all;
            }
            return ShownId(slot);
        }
    }
    return {};
}

bool SetCombo(const Store& store, const Action& action, const QString& combo, const QString& console) {
    const ChordSlot* chord = combo.isEmpty() ? nullptr : ChordOf(combo);
    if (!combo.isEmpty() && chord == nullptr) {
        return false;
    }
    for (const ChordSlot& slot : ChordSlots()) {
        if (&slot != chord && Resolved(store, slot.key, console) == action.id) {
            store.set(slot.key, QStringLiteral("none"), console);
        }
    }
    if (chord != nullptr) {
        store.set(chord->key, action.id, console);
    }
    if (store.save) {
        store.save();
    }
    return true;
}

QString NextCombo(const QString& combo) {
    const QStringList& combos = Load().combos;
    if (combos.isEmpty()) {
        return {};
    }
    if (combo.isEmpty()) {
        return combos.first();
    }
    const ChordSlot* now = ChordOf(combo);
    for (int i = 0; i < combos.size(); ++i) {
        if (ChordOf(combos[i]) == now) {
            return i + 1 < combos.size() ? combos[i + 1] : QString();
        }
    }
    return combos.first(); // a combo learnt elsewhere: the presets from their start
}

void Reset(const Store& store, const QString& console) {
    if (console.isEmpty()) {
        return;
    }
    for (const QString& key : Keys()) {
        store.set(key, {}, console);
    }
    if (store.save) {
        store.save();
    }
}

bool HasOwn(const Store& store, const QString& console) {
    if (console.isEmpty()) {
        return false;
    }
    for (const QString& key : Keys()) {
        if (!store.get(key, console).isEmpty()) {
            return true;
        }
    }
    return false;
}

} // namespace Home::ControllerMap
