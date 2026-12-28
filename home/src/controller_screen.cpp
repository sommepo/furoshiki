// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include "controller_screen.h"
#include "paint_util.h"
#include "reader/qt/reduced_motion.h"

namespace Home {

namespace {

constexpr double SheetW = 1280, SheetH = 720;
constexpr double Left = 40, Right = 1240;
constexpr double TabsTop = 84, TabsHeight = 32, TabGap = 30, TabsEnd = 56;
constexpr double ListLeft = 690, ListTop = 132, RowH = 29, ListBottom = 626;
constexpr qint64 OpenTime = 180, CloseTime = 120, LearnWait = 6000, GlowTime = 450, WizardWait = 10000;

double Ease(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return 1 - std::pow(1 - t, 3);
}

} // namespace

ControllerScreen::ControllerScreen(QWidget* over, Look look_, ControllerMap::Store store_, QList<Console> consoles_,
                                   std::function<void()> closed_)
    : QWidget(over), look(std::move(look_)), store(std::move(store_)), consoles(std::move(consoles_)), closed(std::move(closed_)) {
    setObjectName(QStringLiteral("controller-screen"));
    // Lookup mode's one button is Settings › Controls › Lookup mode with (read_start); its row
    // here shows that and takes a combo beside it.
    actions = ControllerMap::Load().actions;
    Build();
    setGeometry(over->rect());
    over->installEventFilter(this);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    frames.setInterval(16);
    connect(&frames, &QTimer::timeout, this, [this] {
        const qint64 now = clock.elapsed();
        if (leaving && now - left_at >= CloseTime) {
            frames.stop();
            hide();
            if (closed) {
                closed();
            }
            deleteLater();
            return;
        }
        if (!wizard_steps.isEmpty() && now - wizard_since >= WizardWait) {
            WizardStep({}); // not pressed in time: passed over
        }
        if (learning >= 0 && now - learn_since >= LearnWait) {
            Stop();
            Say(QStringLiteral("No button pressed, so nothing changed"));
        }
        update();
    });
    clock.start();
    frames.start();
    show();
    raise();
    setFocus(Qt::PopupFocusReason);
}

bool ControllerScreen::eventFilter(QObject* watched, QEvent* event) {
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        setGeometry(parentWidget()->rect());
    }
    return QWidget::eventFilter(watched, event);
}

double ControllerScreen::Scale() const {
    return std::min(width() / SheetW, height() / SheetH);
}

QPointF ControllerScreen::ToSheet(const QPointF& at) const {
    const double s = Scale();
    return {(at.x() - (width() - SheetW * s) / 2) / s, (at.y() - (height() - SheetH * s) / 2) / s};
}

void ControllerScreen::ScriptPointer(const QPointF& sheet, bool click) {
    const double s = Scale();
    const QPointF at((width() - SheetW * s) / 2 + sheet.x() * s, (height() - SheetH * s) / 2 + sheet.y() * s);
    QMouseEvent move(QEvent::MouseMove, at, mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    mouseMoveEvent(&move);
    if (click) {
        QMouseEvent press(QEvent::MouseButtonPress, at, mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        mousePressEvent(&press);
    }
}

QString ControllerScreen::ConsoleKey() const {
    return consoles.value(tab).key;
}

const ControllerMap::Action& ControllerScreen::ActionAt(int index) const {
    const int action = lines.value(index).action;
    return actions[std::clamp(action, 0, static_cast<int>(actions.size()) - 1)];
}

int ControllerScreen::Rows() const {
    return static_cast<int>(lines.size());
}

const ControllerMap::Pad& ControllerScreen::HandPad() const {
    // The Steam Controller when connected via the bridge, otherwise the generic gamepad layout
    // with the connected controller's own face-button labels.
    const ControllerMap::Data& data = ControllerMap::Load();
    if (hand_steam) {
        return ControllerMap::PadOf({});
    }
    const auto generic = data.pads.constFind(QStringLiteral("generic"));
    return generic != data.pads.constEnd() ? *generic : ControllerMap::PadOf({});
}

bool ControllerScreen::HasConsolePad() const {
    const QString console = ConsoleKey();
    return !console.isEmpty() && ControllerMap::Load().pad_of.contains(console);
}

const ControllerMap::Pad& ControllerScreen::ConsolePad() const {
    return HasConsolePad() ? ControllerMap::PadOf(ConsoleKey()) : HandPad();
}

QString ControllerScreen::SpotOf(const QString& id) const {
    return HasConsolePad() ? ControllerMap::SpotOf(ConsolePad(), id, PadNames::ConsoleFaceName(ConsoleKey(), id)) : id;
}

QString ControllerScreen::LabelIn(const ControllerMap::Pad& pad, const QString& id) const {
    // Generic gamepad uses face-button labels matching the connected controller (pad_names.h).
    if (pad.id == QStringLiteral("generic")) {
        if (const QString own = PadNames::Label(hand_names, id); !own.isEmpty()) {
            return own;
        }
    }
    return pad.LabelOf(id);
}

void ControllerScreen::SetHand(const QString& name, const PadNames::Names& names, bool steam, bool grips) {
    if (name == hand_name && names == hand_names && steam == hand_steam && grips == hand_grips) {
        return;
    }
    hand_grips = grips;
    const bool redraw_list = steam != hand_steam || !(names == hand_names);
    hand_name = name;
    hand_names = names;
    hand_steam = steam;
    if (redraw_list && wizard_steps.isEmpty()) {
        Build();
    }
    update();
}

QString ControllerScreen::HandName(const QString& input) const {
    if (input.contains(QLatin1Char('+'))) { // two buttons held together
        QStringList names;
        for (const QString& part : input.split(QLatin1Char('+'))) {
            names.append(HandName(part));
        }
        return names.join(QStringLiteral(" + "));
    }
    // What the controller in the hand calls a button, whatever the tab draws: the Steam
    // Controller's own names (its grips) while the bridge has one, else the pad's letters.
    if (hand_steam) {
        return ControllerMap::NameOf(ControllerMap::PadOf({}), input);
    }
    if (const QString own = PadNames::Label(hand_names, input); !own.isEmpty()) {
        return own;
    }
    return ControllerMap::NameOf(HandPad(), input);
}

QString ControllerScreen::GameName(const QString& id) const {
    static const QHash<QString, QString> words{{QStringLiteral("up"), QStringLiteral("Up")}, {QStringLiteral("down"), QStringLiteral("Down")},
                                               {QStringLiteral("left"), QStringLiteral("Left")}, {QStringLiteral("right"), QStringLiteral("Right")},
                                               {QStringLiteral("l3"), QStringLiteral("Left stick click")},
                                               {QStringLiteral("r3"), QStringLiteral("Right stick click")}};
    QString name = words.value(id);
    if (name.isEmpty()) {
        // A face button by what the console's core is handed for that place (the bottom one
        // is the Switch's and the 3DS's A, by name), not by where the console's own pad has it.
        name = PadNames::ConsoleFaceName(ConsoleKey(), id);
        if (name.isEmpty()) {
            name = LabelIn(ConsolePad(), id);
        }
        if (name.size() > 2) {
            name = name.left(1).toUpper() + name.mid(1).toLower(); // SELECT as Select
        }
    }
    return name;
}

void ControllerScreen::StartWizard() {
    Stop();
    if (!Connected()) {
        Say(QStringLiteral("Connect a controller to map all buttons"));
        update();
        return;
    }
    wizard_steps = ControllerMap::GameButtons(ConsolePad());
    wizard_at = 0;
    wizard_got.clear();
    wizard_held.clear();
    lit.clear(); // the press that started it: its release is the wizard's
    wizard_note.clear();
    wizard_since = clock.elapsed();
    notice.clear();
    update();
}

void ControllerScreen::WizardStep(const QString& input) {
    if (wizard_steps.isEmpty()) {
        return;
    }
    const QString id = wizard_steps[wizard_at];
    if (input.isEmpty()) {
        wizard_got.remove(id);
    } else {
        wizard_got.insert(id, input);
        lit_at.insert(input, clock.elapsed());
    }
    wizard_note.clear();
    wizard_since = clock.elapsed();
    if (++wizard_at >= wizard_steps.size()) {
        EndWizard(true);
    }
    update();
}

void ControllerScreen::WizardBack() {
    if (wizard_steps.isEmpty() || wizard_at == 0) {
        return;
    }
    --wizard_at;
    wizard_got.remove(wizard_steps[wizard_at]);
    wizard_note.clear();
    wizard_since = clock.elapsed();
    update();
}

void ControllerScreen::EndWizard(bool keep) {
    if (wizard_steps.isEmpty()) {
        return;
    }
    const int asked = static_cast<int>(wizard_steps.size());
    const int count = static_cast<int>(wizard_got.size());
    wizard_steps.clear();
    if (keep && count > 0) {
        ControllerMap::SetGame(store, wizard_got, ConsoleKey());
        Say(QStringLiteral("%1 of %2 buttons set for %3").arg(count).arg(asked).arg(consoles.value(tab).name.toLower()));
    } else {
        Say(QStringLiteral("Nothing changed"));
    }
    wizard_got.clear();
    Build();
    update();
}

void ControllerScreen::Build() {
    lines.clear();
    const ControllerMap::Pad& pad = ConsolePad();
    lines.append({Line::Head, {}, ConsoleKey().isEmpty() ? QStringLiteral("Game buttons") : QStringLiteral("%1's buttons").arg(consoles.value(tab).name)});
    for (const QString& id : ControllerMap::GameButtons(pad)) {
        lines.append({Line::Game, id, GameName(id)});
    }
    lines.append({Line::Head, {}, QStringLiteral("Shortcuts")});
    for (int i = 0; i < actions.size(); ++i) {
        lines.append({Line::Shortcut, {}, actions[i].label, i});
    }
    row = std::clamp(row, 1, static_cast<int>(lines.size()) - 1);
    if (lines[row].kind == Line::Head) {
        ++row;
    }
    top = std::clamp(top, 0.0, std::max(0.0, static_cast<double>(lines.size()) - (ListBottom - ListTop) / RowH));
}

void ControllerScreen::Say(const QString& text) {
    notice = text;
    notice_at = clock.elapsed();
}

void ControllerScreen::ShowShortcuts() {
    for (int i = 0; i < Rows(); ++i) {
        if (lines[i].kind == Line::Shortcut) {
            row = i; // go down to it, so that its head shows above it
            const int visible = static_cast<int>((ListBottom - ListTop) / RowH);
            top = std::max(0, std::min(i - 1, Rows() - visible));
            update();
            return;
        }
    }
}

void ControllerScreen::ShowRow(int index) {
    const int step = index < row ? -1 : 1;
    index = std::clamp(index, 1, Rows() - 1);
    if (lines[index].kind == Line::Head) {
        index = std::clamp(index + step, 1, Rows() - 1); // a head is passed over
    }
    row = index;
    const int visible = static_cast<int>((ListBottom - ListTop) / RowH);
    if (row - 1 < top) {
        top = row - 1; // its head with it
    } else if (row >= top + visible) {
        top = row - visible + 1;
    }
    update();
}

bool ControllerScreen::Clearable(const QString& console, int index) const {
    const Line& one = lines[index];
    if (one.kind == Line::Game) {
        bool inherited = false, changed = false;
        static_cast<void>(ControllerMap::GameSource(store, one.id, console, &inherited, &changed));
        return changed && !inherited;
    }
    const QList<ControllerMap::Binding> bindings = ControllerMap::BindingsOf(store, actions[one.action], console);
    return std::any_of(bindings.cbegin(), bindings.cend(), [](const ControllerMap::Binding& binding) { return !binding.inherited; });
}

void ControllerScreen::Learn(int index) {
    ShowRow(index);
    if (!Connected()) {
        Say(QStringLiteral("Connect a controller to remap buttons"));
        return;
    }
    learning = row;
    learn_since = clock.elapsed();
    lit.clear();
    notice.clear();
}

void ControllerScreen::Stop() {
    learning = -1;
}

QList<ControllerMap::Binding> ControllerScreen::RowBindings(int action, const QString& console) const {
    if (action < 0 || action >= actions.size()) {
        return {};
    }
    QList<ControllerMap::Binding> out;
    if (actions[action].id == QStringLiteral("furoshiki_read") && read_start) {
        if (const QString start = read_start(); !start.isEmpty()) {
            out.append({start, false});
        }
    }
    out.append(ControllerMap::BindingsOf(store, actions[action], console));
    return out;
}

namespace {
/// Two combos written either way round ("select+l1", "l1+select") are the same.
bool SameCombo(const QString& a, const QString& b) {
    QStringList x = a.split(QLatin1Char('+')), y = b.split(QLatin1Char('+'));
    x.sort();
    y.sort();
    return x == y;
}
} // namespace

void ControllerScreen::OpenCombos(int index) {
    ShowRow(index);
    if (lines[row].kind != Line::Shortcut) {
        return; // the console's own buttons take one button each
    }
    const QString now = ControllerMap::ComboOf(store, ActionAt(row), ConsoleKey());
    const QStringList& presets = ControllerMap::Load().combos;
    combos_for = row;
    combos_at = 0;
    combos_hover = -1;
    for (int i = 0; i < presets.size(); ++i) {
        if (!now.isEmpty() && SameCombo(presets[i], now)) {
            combos_at = i + 1;
        }
    }
    update();
}

void ControllerScreen::ChooseCombo(int at) {
    const int chosen_row = combos_for;
    combos_for = -1;
    combos_hover = -1;
    update();
    if (chosen_row < 0) {
        return;
    }
    const QStringList& presets = ControllerMap::Load().combos;
    const QString next = at > 0 && at <= presets.size() ? presets[at - 1] : QString();
    const ControllerMap::Action& action = ActionAt(chosen_row);
    const QString before = next.isEmpty() ? QString() : ControllerMap::ActionOn(store, next, ConsoleKey());
    ControllerMap::SetCombo(store, action, next, ConsoleKey());
    if (next.isEmpty()) {
        Say(QStringLiteral("%1 has no combo now").arg(action.label));
        return;
    }
    QString was;
    for (const ControllerMap::Action& other : actions) {
        if (other.id == before && before != action.id) {
            was = other.label;
        }
    }
    Say(was.isEmpty() ? QStringLiteral("%1 on %2").arg(action.label, HandName(next))
                      : QStringLiteral("%1 on %2 (was %3)").arg(action.label, HandName(next), was));
}

void ControllerScreen::PaintCombos(QPainter& p) {
    if (combos_for < 0) {
        return;
    }
    const ControllerMap::Action& action = ActionAt(combos_for);
    const QStringList& presets = ControllerMap::Load().combos;
    const QString console = ConsoleKey();
    // Over the map, which stays in sight behind it, as the pages' choice lists are.
    QColor veil = look.ground;
    veil.setAlphaF(0.82);
    p.fillRect(QRectF(0, 0, SheetW, SheetH), veil);
    const int count = static_cast<int>(presets.size()) + 1;
    constexpr double W = 460, Head = 50, EntryH = 38;
    const double h = Head + count * EntryH;
    const QRectF box((SheetW - W) / 2, std::max(40.0, (SheetH - h) / 2), W, h);
    p.setBrush(look.raised);
    p.setPen(QPen(look.rule, 1));
    p.drawRect(box);
    p.setBrush(Qt::NoBrush);
    const QFont head_face = look.font(2, 11, 0.14);
    const QFont entry_face = look.font(1, 15, 0);
    const QFont side_face = look.font(2, 10, 0.1);
    p.setFont(head_face);
    p.setPen(look.muted);
    p.drawText(QRectF(box.left() + 20, box.top(), W - 40, Head), Qt::AlignVCenter | Qt::AlignLeft,
               QStringLiteral("COMBO FOR %1").arg(action.label.toUpper()));
    p.fillRect(QRectF(box.left(), box.top() + Head - 1, W, 1), look.rule);
    for (int i = 0; i < count; ++i) {
        const QRectF entry(box.left(), box.top() + Head + i * EntryH, W, EntryH);
        const bool in_hand = i == combos_at;
        const bool over = i == combos_hover;
        if (over) {
            p.fillRect(entry.adjusted(0, 0, 0, -1), Faded(look.ink, 0.08));
        }
        if (in_hand) {
            p.fillRect(QRectF(entry.left(), entry.top() + 1, 3, EntryH - 2), look.accent);
        }
        if (i + 1 < count) {
            p.fillRect(QRectF(entry.left(), entry.bottom() - 1, W, 1), Faded(look.rule, 0.7));
        }
        p.setFont(entry_face);
        p.setPen(in_hand || over ? look.ink : Faded(look.ink, 0.66));
        p.drawText(entry.adjusted(20, 0, -20, 0), Qt::AlignVCenter | Qt::AlignLeft,
                   i == 0 ? QStringLiteral("No combo") : HandName(presets[i - 1]));
        if (i > 0) {
            // What the combo does now, so that a choice that takes it from another shortcut is seen first.
            const QString on = ControllerMap::ActionOn(store, presets[i - 1], console);
            for (const ControllerMap::Action& other : actions) {
                if (!on.isEmpty() && other.id == on) {
                    p.setFont(side_face);
                    p.setPen(look.muted);
                    p.drawText(entry.adjusted(20, 0, -20, 0), Qt::AlignVCenter | Qt::AlignRight, other.label.toUpper());
                }
            }
        }
        hits.append({entry, 8, i});
    }
}

void ControllerScreen::Close() {
    if (leaving) {
        return;
    }
    leaving = true;
    left_at = clock.elapsed();
    setAttribute(Qt::WA_TransparentForMouseEvents);
    frames.start();
}

void ControllerScreen::Pressed(const QString& input, bool down, bool from_pad) {
    if (leaving) {
        return;
    }
    heard = heard || from_pad;
    if (!wizard_steps.isEmpty()) {
        // The wizard has every button: one at a time, each an answer and nothing else.
        if (!down) {
            wizard_held.remove(input);
            return;
        }
        const bool busy = !wizard_held.isEmpty();
        const ControllerMap::Input* pressed = ControllerMap::InputById(input);
        if (pressed != nullptr && pressed->back == 0) {
            wizard_held.insert(input); // a back button says no release
        }
        if (busy) {
            return;
        }
        if (pressed == nullptr || pressed->back > 0) {
            wizard_note = QStringLiteral("Game buttons can't use back buttons");
            wizard_since = clock.elapsed();
            return;
        }
        WizardStep(input);
        return;
    }
    if (learning >= 0) {
        if (!down) {
            return;
        }
        const QString name = HandName(input);
        if (lines[learning].kind == Line::Game) {
            const Line line = lines[learning];
            Stop();
            if (!ControllerMap::AssignGame(store, line.id, input, ConsoleKey())) {
                Say(QStringLiteral("Game buttons can't use back buttons"));
                return;
            }
            Say(QStringLiteral("%1 on %2").arg(line.label, name));
            lit_at.insert(input, clock.elapsed());
            return;
        }
        const ControllerMap::Action& action = ActionAt(learning);
        const QString before = ControllerMap::ActionOn(store, input, ConsoleKey());
        Stop();
        if (action.id == QStringLiteral("furoshiki_read")) {
            // Lookup mode's one button is the setting Lookup mode with, for all consoles: a tap
            // of Select, L3 or R3, which the game never gets.
            if (!set_read_start || !set_read_start(input)) {
                Say(QStringLiteral("%1 starts with %2, %3 or %4, or a combo")
                        .arg(action.label, HandName(QStringLiteral("select")), HandName(QStringLiteral("l3")), HandName(QStringLiteral("r3"))));
                return;
            }
            Say(QStringLiteral("%1 on %2").arg(action.label, name));
            lit_at.insert(input, clock.elapsed());
            return;
        }
        if (!ControllerMap::Assign(store, action, input, ConsoleKey())) {
            Say(QStringLiteral("%1 can't use a back button").arg(action.label));
            return;
        }
        QString was;
        for (const ControllerMap::Action& other : actions) {
            if (other.id == before && before != action.id) {
                was = other.label;
            }
        }
        Say(was.isEmpty() ? QStringLiteral("%1 on %2").arg(action.label, name)
                          : QStringLiteral("%1 set to %2 (was %3)").arg(action.label, name, was));
        lit_at.insert(input, clock.elapsed());
        return;
    }
    if (down) {
        lit.insert(input);
        lit_at.insert(input, clock.elapsed());
    } else {
        lit.remove(input);
    }
    update();
    if (!from_pad || !down) {
        return;
    }
    // The controller works the screen: the d-pad along the rows and the tabs, A learns, B goes
    // back, X takes a button off, Y is all consoles' again, the shoulders change console.
    static const QHash<QString, int> keys{
        {QStringLiteral("up"), Qt::Key_Up},       {QStringLiteral("down"), Qt::Key_Down},
        {QStringLiteral("left"), Qt::Key_Left},   {QStringLiteral("right"), Qt::Key_Right},
        {QStringLiteral("south"), Qt::Key_Return}, {QStringLiteral("east"), Qt::Key_Escape},
        {QStringLiteral("west"), Qt::Key_Backspace}, {QStringLiteral("north"), Qt::Key_Y},
        {QStringLiteral("l1"), Qt::Key_Q},        {QStringLiteral("r1"), Qt::Key_E},
        {QStringLiteral("start"), Qt::Key_W},     {QStringLiteral("select"), Qt::Key_C}};
    if (const int key = keys.value(input, 0); key != 0) {
        Key(key);
    }
}

void ControllerScreen::Key(int key) {
    if (leaving) {
        return;
    }
    if (combos_for >= 0) {
        // The combo list has the keys while it is open.
        const int count = static_cast<int>(ControllerMap::Load().combos.size()) + 1;
        if (key == Qt::Key_Up) {
            combos_at = std::max(0, combos_at - 1);
        } else if (key == Qt::Key_Down) {
            combos_at = std::min(count - 1, combos_at + 1);
        } else if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space) {
            ChooseCombo(combos_at);
        } else if (key == Qt::Key_Escape || key == Qt::Key_Backspace || key == Qt::Key_C || key == Qt::Key_F2) {
            combos_for = -1;
            combos_hover = -1;
        }
        update();
        return;
    }
    if (!wizard_steps.isEmpty()) {
        // The keyboard's own: Escape ends it as it was, Space passes one over, Backspace goes back one.
        if (key == Qt::Key_Escape) {
            EndWizard(false);
        } else if (key == Qt::Key_Space) {
            WizardStep({});
        } else if (key == Qt::Key_Backspace) {
            WizardBack();
        }
        return;
    }
    if (learning >= 0) {
        if (key == Qt::Key_Escape) {
            Stop();
            Say(QStringLiteral("Nothing changed"));
        }
        return;
    }
    switch (key) {
    case Qt::Key_Up:
        ShowRow(row - 1);
        break;
    case Qt::Key_Down:
        ShowRow(row + 1);
        break;
    case Qt::Key_Left:
    case Qt::Key_Q:
    case Qt::Key_PageUp:
        tab = (tab + static_cast<int>(consoles.size()) - 1) % static_cast<int>(consoles.size());
        notice.clear();
        Build();
        break;
    case Qt::Key_Right:
    case Qt::Key_E:
    case Qt::Key_PageDown:
    case Qt::Key_Tab:
        tab = (tab + 1) % static_cast<int>(consoles.size());
        notice.clear();
        Build();
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        Learn(row);
        break;
    case Qt::Key_Backspace:
    case Qt::Key_Delete:
        if (lines[row].kind == Line::Game) {
            ControllerMap::ClearGame(store, lines[row].id, ConsoleKey());
            Say(QStringLiteral("%1 reset").arg(lines[row].label));
            break;
        }
        ControllerMap::Clear(store, ActionAt(row), ConsoleKey());
        if (store.save) {
            store.save();
        }
        // Lookup mode keeps its own button (Lookup mode with), which this row cannot take away.
        Say(ActionAt(row).id == QStringLiteral("furoshiki_read") && read_start && !read_start().isEmpty()
                ? QStringLiteral("%1 is still bound to %2").arg(ActionAt(row).label, HandName(read_start()))
                : QStringLiteral("Cleared binding for %1").arg(ActionAt(row).label));
        break;
    case Qt::Key_W:
        StartWizard();
        break;
    case Qt::Key_C:
        OpenCombos(row);
        break;
    case Qt::Key_Y:
        if (!ConsoleKey().isEmpty()) {
            ControllerMap::Reset(store, ConsoleKey());
            Build();
            Say(QStringLiteral("Reset %1 buttons to default").arg(consoles.value(tab).name));
        }
        break;
    case Qt::Key_Escape:
    case Qt::Key_F2:
        Close();
        break;
    default:
        break;
    }
    update();
}

void ControllerScreen::keyPressEvent(QKeyEvent* event) {
    Key(event->key());
}

void ControllerScreen::mouseMoveEvent(QMouseEvent* event) {
    const QPointF at = ToSheet(event->position());
    bool clickable = false;
    if (combos_for >= 0) {
        int entry = -1;
        for (const Hit& hit : hits) {
            if (hit.kind == 8 && hit.area.contains(at)) {
                entry = hit.index;
            }
        }
        if (entry != combos_hover) {
            combos_hover = entry;
            update();
        }
        setCursor(entry >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        return;
    }
    // The row under the pointer, and which of its parts: each of its buttons lights alone.
    int now = -1, kind = -1;
    for (const Hit& hit : hits) {
        if (hit.area.contains(at) && (hit.kind == 1 || hit.kind == 2 || hit.kind == 7 || hit.kind == 9)) {
            now = hit.index;
            kind = hit.kind;
        }
    }
    if (now != hover || kind != hover_kind) {
        hover = now;
        hover_kind = kind;
        update();
    }
    for (const Hit& hit : hits) {
        clickable = clickable || hit.area.contains(at);
    }
    setCursor(clickable ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

void ControllerScreen::mousePressEvent(QMouseEvent* event) {
    const QPointF at = ToSheet(event->position());
    if (combos_for >= 0) {
        // A click on an entry chooses it; anywhere else closes the list as it was.
        int chosen = -1;
        for (const Hit& hit : hits) {
            if (hit.kind == 8 && hit.area.contains(at)) {
                chosen = hit.index;
            }
        }
        if (chosen >= 0 && event->button() == Qt::LeftButton) {
            ChooseCombo(chosen);
        } else {
            combos_for = -1;
            combos_hover = -1;
        }
        update();
        return;
    }
    if (!wizard_steps.isEmpty()) {
        for (const Hit& hit : hits) {
            if (hit.area.contains(at) && hit.kind == 6) {
                Key(hit.index == 0 ? Qt::Key_Backspace : hit.index == 1 ? Qt::Key_Space : Qt::Key_Escape);
            }
        }
        update();
        return;
    }
    if (learning >= 0) {
        Stop();
        Say(QStringLiteral("Nothing changed"));
        update();
        return;
    }
    // The hits are kept in drawing order: a row's button is after its row.
    const Hit* found = nullptr;
    for (const Hit& hit : hits) {
        if (hit.area.contains(at)) {
            found = &hit;
        }
    }
    if (found == nullptr) {
        return;
    }
    if (found->kind == 0) {
        tab = found->index;
        notice.clear();
        Build();
    } else if (found->kind == 1) {
        if (event->button() == Qt::RightButton) {
            ShowRow(found->index);
            Key(Qt::Key_Backspace);
        } else if (row == found->index) {
            Learn(found->index);
        } else {
            ShowRow(found->index);
        }
    } else if (found->kind == 2) {
        Learn(found->index);
    } else if (found->kind == 3) {
        Key(Qt::Key_Y);
    } else if (found->kind == 4) {
        Close();
    } else if (found->kind == 5) {
        StartWizard();
    } else if (found->kind == 9) {
        ShowRow(found->index);
        Key(Qt::Key_Backspace);
    } else if (found->kind == 10) {
        strip_to += found->index * (Right - Left) * 0.6;
    } else if (found->kind == 7) {
        OpenCombos(found->index);
    }
    update();
}

void ControllerScreen::wheelEvent(QWheelEvent* event) {
    const QPointF at = ToSheet(event->position());
    if (at.y() >= TabsTop && at.y() <= TabsTop + TabsHeight && combos_for < 0) {
        const QPoint by = event->angleDelta();
        strip_to -= std::abs(by.x()) > std::abs(by.y()) ? by.x() : by.y();
        update();
        return;
    }
    const int visible = static_cast<int>((ListBottom - ListTop) / RowH);
    top = std::clamp(top - event->angleDelta().y() / 120.0, 0.0, std::max(0.0, static_cast<double>(Rows() - visible)));
    top = std::round(top);
    update();
}

void ControllerScreen::PaintTabs(QPainter& p, bool asking) {
    const QFont face = look.font(2, 12, 0.14);
    const QFontMetricsF metrics(face);
    QList<double> widths;
    double whole = -TabGap, middle = 0;
    for (int i = 0; i < consoles.size(); ++i) {
        widths.append(metrics.horizontalAdvance(consoles[i].name.toUpper()));
        if (i == tab) {
            middle = whole + TabGap + widths[i] / 2;
        }
        whole += TabGap + widths[i];
    }
    const double shown = Right - Left, most = std::max(0.0, whole - shown);
    const qint64 now = clock.elapsed();
    const bool first = strip_tab < 0;
    if (strip_tab != tab) {
        strip_tab = tab;
        strip_to = middle - shown / 2;
    }
    strip_to = std::clamp(strip_to, 0.0, most);
    const double passed = static_cast<double>(now - strip_at) / 1000;
    strip = first || ReaderUi::ReducedMotion() ? strip_to : strip + (strip_to - strip) * (1 - std::exp(-passed * 14));
    strip = std::clamp(strip, 0.0, most);
    strip_at = now;

    const QRectF line(Left, TabsTop, shown, TabsHeight);
    p.save();
    p.setClipRect(line);
    p.setFont(face);
    double x = Left - strip;
    for (int i = 0; i < consoles.size(); ++i) {
        const bool on = i == tab;
        p.setPen(on ? look.ink : asking ? Faded(look.muted, 0.35) : look.muted);
        p.drawText(QPointF(x, 102), consoles[i].name.toUpper());
        if (on) {
            p.fillRect(QRectF(x, 110, widths[i], 2), look.ink);
        }
        if (const QRectF area = QRectF(x - 6, TabsTop, widths[i] + 12, TabsHeight).intersected(line); !asking && !area.isEmpty()) {
            hits.append({area, 0, i});
        }
        x += widths[i] + TabGap;
    }
    // An end with more consoles past it fades out under an arrow.
    for (const int side : {-1, 1}) {
        const double more = side < 0 ? strip : most - strip;
        if (more < 1) {
            continue;
        }
        const double seen = std::min(1.0, more / 24), edge = side < 0 ? Left : Right;
        const QRectF end(side < 0 ? Left : Right - TabsEnd, TabsTop, TabsEnd, TabsHeight);
        QLinearGradient fade(QPointF(edge, 0), QPointF(edge - side * TabsEnd, 0));
        fade.setColorAt(0, Faded(look.ground, seen));
        fade.setColorAt(0.45, Faded(look.ground, seen));
        fade.setColorAt(1, Faded(look.ground, 0));
        p.fillRect(end, fade);
        if (!asking) {
            const QRectF arrow(side < 0 ? Left : Right - 24, TabsTop, 24, TabsHeight);
            p.setPen(QPen(Faded(look.ink, seen), 1.5));
            const QPointF tip(side < 0 ? Left + 2 : Right - 2, 97.5);
            p.drawPolyline(QPolygonF{tip + QPointF(-side * 5, -5), tip, tip + QPointF(-side * 5, 5)});
            hits.append({arrow, 10, side});
        }
    }
    p.restore();
}

void ControllerScreen::PaintPad(QPainter& p, const QRectF& area) {
    const ControllerMap::Pad& pad = ConsolePad();
    const bool own_pad = HasConsolePad();
    const qint64 now = clock.elapsed();
    // On a console's controller, the button of the controller in the hand that presses each of the
    // drawn ones: a press and a shortcut show on the button that the game would get.
    QHash<QString, QString> pressed_by;
    if (own_pad) {
        for (const QString& id : ControllerMap::GameButtons(pad)) {
            pressed_by.insert(SpotOf(id), wizard_steps.isEmpty() ? ControllerMap::GameSource(store, id, ConsoleKey()) : wizard_got.value(id));
        }
    }
    const auto input_of = [&](const QString& id) { return own_pad ? pressed_by.value(id) : id; };
    QSet<QString> asked; // drawn buttons
    QSet<QString> chosen; // buttons of the controller in the hand
    QSet<QString> given;
    if (!wizard_steps.isEmpty()) {
        asked.insert(SpotOf(wizard_steps[wizard_at]));
        for (auto it = wizard_got.cbegin(); it != wizard_got.cend(); ++it) {
            given.insert(own_pad ? SpotOf(it.key()) : it.value());
        }
    } else if (lines.value(row).kind == Line::Game) {
        if (own_pad) {
            asked.insert(SpotOf(lines[row].id));
        } else {
            chosen.insert(ControllerMap::GameSource(store, lines[row].id, ConsoleKey()));
        }
    } else {
        for (const ControllerMap::Binding& binding : RowBindings(lines.value(row).action, ConsoleKey())) {
            for (const QString& part : binding.input.split(QLatin1Char('+'))) {
                chosen.insert(part); // a combo lights both of its buttons
            }
        }
    }
    const auto glow = [&](const QString& id) {
        return lit.contains(id) ? 1.0 : std::clamp(1.0 - static_cast<double>(now - lit_at.value(id, -GlowTime * 2)) / GlowTime, 0.0, 1.0);
    };
    picture.Paint(
        p, area, pad, look,
        [&](const QString& id) {
            PadKeyLook key;
            // The button the wizard asks for breathes; those it has are outlined in the accent.
            const QString input = input_of(id);
            key.chosen = !asked.contains(id) && !chosen.contains(input) ? 0 : wizard_steps.isEmpty() ? 1 : 0.55 + 0.45 * std::cos(now / 160.0);
            key.outlined = given.contains(id);
            key.lit = key.chosen > 0 ? 0 : glow(input);
            return key;
        },
        [&](const QString& id) { return LabelIn(pad, id); });

    // Under the drawing, its name; with a Steam Controller on the bridge, that one's back too: its
    // grips and its "..." button, under any console's pad and with the name of the one in the hand.
    // Back grips heard from elsewhere (the Steam Deck's four) are drawn too, without the "..." button.
    QList<const ControllerMap::Input*> back;
    if (hand_steam || hand_grips) {
        for (const ControllerMap::Input& input : ControllerMap::Load().inputs) {
            if (input.back > 0 && (hand_steam || input.back <= 4)) {
                back.append(&input);
            }
        }
    }
    const double chip_w = 86, gap = 10;
    double x = area.center().x() - (back.size() * chip_w + (back.size() - 1) * gap) / 2;
    const double y = area.bottom() + (own_pad ? 58 : 34);
    p.setFont(look.font(2, 10, 0.12));
    p.setPen(look.muted);
    const QString hand = hand_name.isEmpty() ? QStringLiteral("No controller found") : hand_name;
    const auto caption = [&](double top_edge, const QString& text) {
        p.drawText(QRectF(area.left(), top_edge, area.width(), 20), Qt::AlignHCenter | Qt::AlignVCenter, text.toUpper());
    };
    if (own_pad) {
        caption(area.bottom() + 6, pad.name);
    }
    if (!own_pad || !back.isEmpty()) {
        caption(y - 28, back.isEmpty() ? hand : hand + QStringLiteral(" · back buttons"));
    }
    for (const ControllerMap::Input* input : back) {
        const QRectF chip(x, y, chip_w, 26);
        const bool on = chosen.contains(input->id);
        const double lit_now = glow(input->id);
        p.setBrush(on ? look.accent : lit_now > 0 ? Faded(look.ink, 0.15 + 0.45 * lit_now) : look.ground);
        p.setPen(QPen(on ? look.accent : Faded(look.ink, 0.6), 1));
        p.drawRoundedRect(chip, 6, 6);
        p.setPen(on ? look.ground : look.ink);
        p.drawText(chip, Qt::AlignCenter, input->label.toUpper());
        x += chip_w + gap;
    }
}

void ControllerScreen::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const qint64 now = clock.elapsed();
    const double shown = ReaderUi::ShownNow(leaving, leaving ? 1 - Ease(static_cast<double>(now - left_at) / CloseTime) : Ease(static_cast<double>(now) / OpenTime));
    p.setOpacity(shown);
    p.fillRect(rect(), look.ground);
    const double s = Scale();
    p.translate((width() - SheetW * s) / 2, (height() - SheetH * s) / 2 + (1 - shown) * 10 * s);
    p.scale(s, s);
    hits.clear();
    const QString console = ConsoleKey();

    // The head, as the pages have it.
    const QFont small = look.font(2, 11, 0.14);
    p.setFont(small);
    p.setPen(look.muted);
    const QString back = QStringLiteral("‹  SETTINGS · ");
    p.drawText(QPointF(Left, 49), back);
    p.setPen(look.ink);
    p.drawText(QPointF(Left + QFontMetricsF(small).horizontalAdvance(back), 49), QStringLiteral("CONTROLLER"));
    hits.append({QRectF(Left, 30, 220, 26), 4, 0});
    p.fillRect(QRectF(Left, 64, Right - Left, 1), look.rule);
    const bool asking = !wizard_steps.isEmpty();
    if (!asking) {
        // The wizard's way in: every button of the tab's console asked for in turn.
        const QString setup = QStringLiteral("MAP ALL BUTTONS");
        const double w = QFontMetricsF(small).horizontalAdvance(setup) + 24;
        const QRectF button(Right - w, 32, w, 24);
        p.setPen(QPen(look.ink, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(button);
        p.drawText(button, Qt::AlignCenter, setup);
        hits.append({button, 5, 0});
        if (!console.isEmpty() && ControllerMap::HasOwn(store, console)) {
            // The console's own buttons given up for all consoles' again.
            const QString reset = QStringLiteral("RESET TO ALL CONSOLES");
            const double reset_w = QFontMetricsF(small).horizontalAdvance(reset);
            const QRectF area(button.left() - 24 - reset_w, 32, reset_w, 24);
            p.drawText(area, Qt::AlignCenter, reset);
            hits.append({area.adjusted(-6, 0, 6, 0), 3, 0});
        }
    }

    PaintTabs(p, asking);

    // The tab's controller.
    PaintPad(p, QRectF(Left, 140, 600, 380));

    // The actions.
    const QFont number_face = look.font(2, 10, 0.1);
    const QFont label_face = look.font(1, 15, 0);
    const QFont chip_face = look.font(2, 11, 0.06);
    if (asking) {
        // One button asked for at a time, with the time left to press it.
        const QString id = wizard_steps[wizard_at];
        p.setFont(number_face);
        p.setPen(look.muted);
        p.drawText(QPointF(ListLeft, 190), QStringLiteral("%1 / %2 · %3").arg(wizard_at + 1).arg(wizard_steps.size()).arg(consoles.value(tab).name.toUpper()));
        p.setFont(look.font(1, 20, 0));
        p.drawText(QPointF(ListLeft, 250), QStringLiteral("Press a button for"));
        p.setFont(look.font(0, 58, 0.01));
        p.setPen(look.ink);
        p.drawText(QRectF(ListLeft, 268, Right - ListLeft, 90), Qt::AlignLeft | Qt::AlignVCenter, GameName(id));
        p.setFont(look.font(1, 14, 0));
        p.setPen(look.accent);
        p.drawText(QPointF(ListLeft, 392), wizard_note);
        const double left_share = std::clamp(1.0 - static_cast<double>(now - wizard_since) / WizardWait, 0.0, 1.0);
        p.fillRect(QRectF(ListLeft, 414, Right - ListLeft, 2), look.rule);
        p.fillRect(QRectF(ListLeft, 414, (Right - ListLeft) * left_share, 2), look.ink);
        const char* const keys[] = {"BACKSPACE BACK ONE", "SPACE SKIP", "ESC CANCEL"};
        double kx = ListLeft;
        p.setFont(number_face);
        for (int i = 0; i < 3; ++i) {
            const QString text = QLatin1String(keys[i]);
            const double w = QFontMetricsF(number_face).horizontalAdvance(text) + 28;
            const QRectF chip(kx, 440, w, 30);
            const bool usable = i != 0 || wizard_at > 0;
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(Faded(look.ink, usable ? 0.45 : 0.15), 1));
            p.drawRect(chip);
            p.setPen(usable ? look.ink : Faded(look.ink, 0.3));
            p.drawText(chip, Qt::AlignCenter, text);
            if (usable) {
                hits.append({chip, 6, i});
            }
            kx += w + 10;
        }
    } else {
    p.save();
    p.setClipRect(QRectF(ListLeft - 10, ListTop - 4, Right - ListLeft + 20, ListBottom - ListTop + 6));
    for (int i = 0; i < Rows(); ++i) {
        const double y = ListTop + (i - top) * RowH;
        if (y + RowH < ListTop || y > ListBottom) {
            continue;
        }
        const Line& one = lines[i];
        if (one.kind == Line::Head) {
            p.setFont(number_face);
            p.setPen(look.muted);
            p.drawText(QRectF(ListLeft, y + 4, 400, RowH - 4), Qt::AlignBottom | Qt::AlignLeft, one.label.toUpper());
            p.fillRect(QRectF(ListLeft, y + RowH - 1, Right - ListLeft, 1), look.rule);
            continue;
        }
        const bool on = i == row;
        const bool over = i == hover;
        const QRectF line(ListLeft, y, Right - ListLeft, RowH);
        QList<Hit> row_hits; // the row's parts, over the row itself
        if (on) {
            p.fillRect(QRectF(ListLeft, y + 1, 3, RowH - 2), look.accent);
        }
        p.fillRect(QRectF(ListLeft, y + RowH - 1, Right - ListLeft, 1), Faded(look.rule, 0.7));
        p.setFont(label_face);
        p.setPen(on || over ? look.ink : Faded(look.ink, 0.8));
        p.drawText(QRectF(ListLeft + 16, y, 364, RowH), Qt::AlignVCenter | Qt::AlignLeft,
                   QFontMetricsF(label_face).elidedText(one.label, Qt::ElideRight, 364));
        p.setFont(number_face);
        if (learning == i) {
            const double pulse = 0.55 + 0.45 * std::sin(now / 160.0);
            p.setPen(Faded(look.accent, pulse));
            p.drawText(QRectF(ListLeft + 380, y, Right - ListLeft - 380, RowH), Qt::AlignVCenter | Qt::AlignRight,
                       QStringLiteral("PRESS A BUTTON · %1").arg(std::max<qint64>(1, (LearnWait - (now - learn_since) + 999) / 1000)));
            hits.append({line, 1, i});
            continue;
        }
        // What it is on is the button that changes it. Each part lights alone under the pointer: the
        // accent round it and a wash of it inside. At the end of the row, a × takes it off again.
        const auto box = [&](const QRectF& area, bool lit_up, const QColor& edge, const QColor& wash) {
            p.setBrush(lit_up ? QBrush(Faded(look.accent, 0.16)) : QBrush(wash));
            p.setPen(QPen(lit_up ? look.accent : edge, lit_up ? 1.5 : 1));
            p.drawRect(area);
            p.setBrush(Qt::NoBrush);
        };
        const QColor none(0, 0, 0, 0);
        double chip_right = Right - 28;
        if (on || over) {
            if (Clearable(console, i)) {
                const QRectF clear(Right - 22, y + 4, 22, RowH - 8);
                const bool over_clear = over && hover_kind == 9;
                const QPointF middle = clear.center();
                p.setPen(QPen(over_clear ? look.ink : look.muted, 1.4));
                p.drawLine(middle + QPointF(-4, -4), middle + QPointF(4, 4));
                p.drawLine(middle + QPointF(-4, 4), middle + QPointF(4, -4));
                row_hits.append({clear, 9, i});
            }
        }
        if (one.kind == Line::Shortcut) {
            // A shortcut can be on two buttons held together, beside its one button.
            const QRectF combo(chip_right - 74, y + 5, 74, RowH - 10);
            if (on || over) {
                const bool over_combo = over && hover_kind == 7;
                box(combo, over_combo, Faded(look.ink, on ? 0.7 : 0.35), none);
                p.setPen(over_combo || on ? look.ink : look.muted);
                p.drawText(combo, Qt::AlignCenter, QStringLiteral("COMBO"));
                row_hits.append({combo, 7, i});
            }
            chip_right = combo.left() - 10;
        }
        QList<ControllerMap::Binding> bindings;
        if (one.kind == Line::Game) {
            // The controller's button it is on: marked where that is not its own.
            bool inherited = false, changed = false;
            const QString from = ControllerMap::GameSource(store, one.id, console, &inherited, &changed);
            if (from != QStringLiteral("none")) {
                bindings.append({from, !changed || inherited});
            }
        } else {
            bindings = RowBindings(one.action, console);
        }
        const bool own_default = one.kind == Line::Game && !bindings.isEmpty() && bindings.first().input == one.id;
        p.setFont(chip_face);
        const bool over_button = over && hover_kind == 2;
        if (bindings.isEmpty()) {
            const QRectF chip(chip_right - 44, y + 5, 44, RowH - 10);
            box(chip, over_button, Faded(look.ink, on ? 0.7 : 0.3), none);
            p.setPen(on || over_button ? look.ink : look.muted);
            p.drawText(chip, Qt::AlignCenter, QStringLiteral("–"));
            row_hits.append({chip, 2, i});
            chip_right = chip.left() - 8;
        }
        for (auto it = bindings.crbegin(); it != bindings.crend(); ++it) {
            const QString name = HandName(it->input).toUpper();
            const double w = std::max(44.0, QFontMetricsF(chip_face).horizontalAdvance(name) + 18);
            const QRectF chip(chip_right - w, y + 5, w, RowH - 10);
            box(chip, over_button, !it->inherited ? look.accent : Faded(look.ink, on ? 0.7 : 0.3), it->inherited ? none : Faded(look.accent, 0.16));
            p.setPen(it->inherited && !on && !over_button ? look.muted : look.ink);
            p.drawText(chip, Qt::AlignCenter, name);
            row_hits.append({chip, 2, i});
            chip_right = chip.left() - 8;
        }
        if (!bindings.isEmpty() && bindings.first().inherited && !console.isEmpty() && !own_default) {
            p.setFont(number_face);
            p.setPen(look.muted);
            p.drawText(QRectF(chip_right - 140, y, 140, RowH), Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("ALL CONSOLES"));
        }
        hits.append({line, 1, i});
        hits.append(row_hits);
    }
    p.restore();

    }

    // The foot: what was done, and the keys.
    p.fillRect(QRectF(Left, 646, Right - Left, 1), look.rule);
    p.setFont(number_face);
    if (!notice.isEmpty() && now - notice_at < 5000) {
        p.setPen(look.ink);
        p.drawText(QRectF(Left, 656, 640, 28), Qt::AlignVCenter | Qt::AlignLeft, notice);
    }
    p.setPen(look.muted);
    // The controller's own hints only while there is one; else the keyboard's.
    const bool pad_hints = Connected();
    const QString keys = combos_for >= 0 ? (pad_hints ? QStringLiteral("%1 CHOOSE · %2 CANCEL").arg(hand_names.south, hand_names.east).toUpper()
                                                      : QStringLiteral("ENTER SELECT · ESC CANCEL"))
                         : asking ? QStringLiteral("WAIT TO SKIP A BUTTON")
                         : learning >= 0 ? QStringLiteral("PRESS ANY BUTTON · ESC OR CLICK CANCEL")
                         : !pad_hints ? QStringLiteral("ESC BACK")
                         : QStringLiteral("%1 CHANGE · %7 COMBO · %2 CLEAR · %3%4 %5 CONSOLE · %6 BACK")
                               .arg(hand_names.south, hand_names.west,
                                    console.isEmpty() || !ControllerMap::HasOwn(store, console) ? QString() : hand_names.north + QStringLiteral(" RESET · "), hand_names.l1,
                                    hand_names.r1, hand_names.east, hand_names.select)
                               .toUpper();
    p.drawText(QRectF(Left + 640, 656, Right - Left - 640, 28), Qt::AlignVCenter | Qt::AlignRight, keys);
    PaintCombos(p);
}

} // namespace Home
