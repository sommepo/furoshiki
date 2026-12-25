// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <utility>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QTextDocument>
#include <QTextLayout>
#include <QTextOption>
#include <QWheelEvent>
#include "ask_card.h"
#include "paint_util.h"
#include "panel_paint.h"
#include "reader/qt/reduced_motion.h"

namespace Home {

namespace {

constexpr qint64 OpenTime = 150, CloseTime = 110;
constexpr int SettleTime = 700;

/// `text` over as many lines as it takes in `width`: broken between words, and inside a word only
/// where the word alone is wider than the line. Draws them from `at` down where there is a painter.
/// Returns how tall they stand.
double Lines(QPainter* p, const QFont& font, const QPointF& at, double width, const QString& text) {
    QString said = text;
    said.replace(QLatin1Char('\n'), QChar::LineSeparator);
    QTextLayout layout(said, font);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    double y = 0;
    layout.beginLayout();
    for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(width);
        line.setPosition(QPointF(0, y));
        y += line.height();
    }
    layout.endLayout();
    if (p != nullptr) {
        layout.draw(p, at);
    }
    return y;
}

QPointer<AskCard>& Up() {
    static QPointer<AskCard> card;
    return card;
}

void Play(int which) {
    if (AskCard::Sound()) {
        AskCard::Sound()(which);
    }
}

} // namespace

QString QuotedName(const QString& name) {
    constexpr qsizetype Most = 72;
    const QString said = name.size() <= Most ? name : name.left(Most / 2) + QStringLiteral("…") + name.right(Most / 2 - 1);
    return QStringLiteral("“%1”").arg(said);
}

QString QuotedNames(const QStringList& names) {
    constexpr qsizetype Most = 3;
    QStringList said;
    for (qsizetype i = 0; i < std::min(Most, names.size()); ++i) {
        said.append(QuotedName(names[i]));
    }
    if (names.size() > Most) {
        return said.join(QStringLiteral(", ")) + QStringLiteral(" and %1 more").arg(names.size() - Most);
    }
    if (said.size() < 2) {
        return said.value(0);
    }
    const QString last = said.takeLast();
    return said.join(QStringLiteral(", ")) + QStringLiteral(" and ") + last;
}

AskCard* AskCard::Current() {
    return Up() != nullptr && !Up()->leaving ? Up().data() : nullptr;
}

AskCard* AskCard::Open(QWidget* over, const Question& question, std::function<void(const QString&)> accepted) {
    if (over == nullptr || !Theme()) {
        return nullptr;
    }
    if (Up() != nullptr) {
        // One at a time. It may be the one whose button opened this, so it goes a little later.
        Up()->frames.stop();
        Up()->hide();
        Up()->deleteLater();
    }
    auto* card = new AskCard(over, question, std::move(accepted));
    Up() = card;
    card->show();
    card->raise();
    card->Hold(question.field != Field::None                       ? -1
               : question.careful && card->CancelButton() >= 0 ? card->CancelButton()
                                                               : card->AcceptButton());
    return card;
}

int AskCard::Nearest(const QString& text, int low, int high, bool* ok) {
    QString figures = text.trimmed();
    for (const QChar gap : {QChar(','), QChar(' '), QChar(0x00A0), QChar(0x202F)}) {
        figures.remove(gap); // "10,000" as the pages say it
    }
    // Full-width figures, which a Japanese input method types.
    for (QChar& c : figures) {
        if (c.digitValue() >= 0) {
            c = QChar('0' + c.digitValue());
        }
    }
    bool number = false;
    const double value = figures.toDouble(&number);
    number = number && std::isfinite(value);
    if (ok != nullptr) {
        *ok = number;
    }
    return number ? static_cast<int>(std::lround(std::clamp(value, static_cast<double>(low), static_cast<double>(high)))) : low;
}

AskCard::Checked AskCard::CheckNumber(const QString& text, int low, int high) {
    bool ok = false;
    const int nearest = Nearest(text, low, high, &ok);
    if (!ok) {
        // An empty field is on its way to a number.
        return {QStringLiteral("Enter a number"), true, text.trimmed().isEmpty() || text.trimmed() == QStringLiteral("-")};
    }
    bool below = false, above = false;
    if (nearest == low || nearest == high) {
        const double typed = Nearest(text, -2000000000, 2000000000, nullptr);
        below = typed < low;
        above = typed > high;
    }
    const QLocale english(QLocale::English);
    if (above) {
        return {QStringLiteral("Max: %1").arg(english.toString(high)), false, false};
    }
    if (below) {
        return {QStringLiteral("Min: %1").arg(english.toString(low)), false, true};
    }
    return {};
}

AskCard* AskCard::Number(QWidget* over, const QString& title, int now, int low, int high, int step,
                         std::function<void(int)> accepted, const QString& more) {
    const QLocale english(QLocale::English);
    Question question;
    question.title = title;
    question.field = Field::Line;
    question.text = QString::number(now);
    question.hint = QStringLiteral("%1 to %2").arg(english.toString(low), english.toString(high)) + more;
    question.check = [low, high](const QString& text) { return CheckNumber(text, low, high); };
    question.step = [low, high, step = std::max(1, step)](const QString& text, int by) {
        const int value = Nearest(text, low, high, nullptr);
        // To the next whole step on that side, so that no value between two is passed over twice.
        const double at = static_cast<double>(value) / step;
        const double next = by > 0 ? std::floor(at) + by : std::ceil(at) + by;
        return QString::number(static_cast<int>(std::clamp(next * step, static_cast<double>(low), static_cast<double>(high))));
    };
    return Open(over, question, [low, high, accepted = std::move(accepted)](const QString& text) {
        if (accepted) {
            accepted(Nearest(text, low, high, nullptr));
        }
    });
}

AskCard::AskCard(QWidget* over, const Question& question_, std::function<void(const QString&)> accepted_)
    : QWidget(over), question(question_), accepted(std::move(accepted_)), had_page(question_.page != nullptr) {
    setObjectName(QStringLiteral("ask-card"));
    setGeometry(over->rect());
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(question.title);
    setAccessibleDescription(question.body);
    over->installEventFilter(this); // it covers the window at any size
    if (question.page != nullptr && question.page != over) {
        question.page->installEventFilter(this);
    }
    if (question.field == Field::Line || question.field == Field::Password) {
        line = new QLineEdit(question.text, this);
        line->setFrame(false);
        line->setPlaceholderText(question.placeholder);
        if (question.field == Field::Password) {
            line->setEchoMode(QLineEdit::Password);
        }
        line->installEventFilter(this);
        connect(line, &QLineEdit::textChanged, this, [this] { Check(false); });
    } else if (question.field == Field::Lines) {
        lines = new QPlainTextEdit(question.text, this);
        lines->setFrameShape(QFrame::NoFrame);
        lines->setPlaceholderText(question.placeholder);
        lines->setTabChangesFocus(true);
        lines->installEventFilter(this);
        connect(lines, &QPlainTextEdit::textChanged, this, [this] { Check(false); });
    }
    settle.setSingleShot(true);
    settle.setInterval(SettleTime);
    connect(&settle, &QTimer::timeout, this, [this] { Check(true); });
    for (int i = 0; i < question.others.size(); ++i) {
        buttons.append({question.others[i].label.toUpper(), {}, i});
    }
    if (!question.cancel.isEmpty()) {
        buttons.append({question.cancel.toUpper(), {}, -1});
    }
    buttons.append({question.accept.toUpper(), {}, -2});
    Lay();
    if (line != nullptr) {
        line->selectAll();
    }
    frames.setInterval(16);
    connect(&frames, &QTimer::timeout, this, [this] {
        const qint64 t = clock.elapsed();
        if (leaving && t - left_at >= CloseTime) {
            frames.stop();
            hide();
            deleteLater();
            return;
        }
        if (!leaving && t >= OpenTime) {
            frames.stop();
        }
        update();
    });
    clock.start();
    frames.start();
}

void AskCard::Lay() {
    colours = Theme()(parentWidget());
    const double s = colours.scale > 0 ? colours.scale : 1;
    const double pad = 24 * s;
    const QFontMetricsF head(colours.title), text(colours.body), note(colours.note), caps(colours.button), typed(colours.field_text);
    // The buttons' width decides a card with long answers; it never passes the window's edges.
    double row = 0;
    for (Button& button : buttons) {
        button.area = QRectF(0, 0, caps.horizontalAdvance(button.label) + 32 * s, std::max(36 * s, caps.height() + 18 * s));
        row += button.area.width() + 10 * s;
    }
    row -= 10 * s;
    const double most = std::max(200.0 * s, width() - 32 * s);
    const double usual = (question.field == Field::Lines ? 560 : question.body.isEmpty() && question.options.isEmpty() ? 400 : 460) * s *
                         (1 + (MenuText::Sizes[MenuText::chosen] - 1) * 0.7);
    const double wide = std::min(most, std::max({usual, row + 2 * pad, std::min(head.horizontalAdvance(question.title) + 2 * pad, usual * 1.3)}));
    const double inside = wide - 2 * pad;
    const auto tall = [&](const QFont& font, const QString& said) { return Lines(nullptr, font, {}, inside, said); };
    double y = pad - 2 * s;
    title_at = QRectF(pad, y, inside, tall(colours.title, question.title));
    y = title_at.bottom();
    body_at = {};
    if (!question.body.isEmpty()) {
        y += 12 * s;
        body_at = QRectF(pad, y, inside, tall(colours.body, question.body));
        y = body_at.bottom();
    }
    field_at = {};
    note_at = {};
    if (question.field != Field::None) {
        y += 14 * s;
        const double tall_field = question.field == Field::Lines ? std::max(120 * s, std::min(typed.lineSpacing() * 8 + 16 * s, height() * 0.42))
                                                                 : typed.height() + 16 * s;
        field_at = QRectF(pad, y, inside, tall_field);
        y = field_at.bottom();
        if (!question.hint.isEmpty() || question.check) {
            y += 9 * s;
            // Room for the hint, and for a mistake of the same length in its place.
            note_at = QRectF(pad, y, inside, std::max(note.height(), tall(colours.note, question.hint)));
            y = note_at.bottom();
        }
    }
    option_at.clear();
    if (!question.options.isEmpty()) {
        y += 14 * s;
        const double tall_row = std::max(34 * s, text.height() + 14 * s);
        for (int i = 0; i < question.options.size(); ++i) {
            option_at.append(QRectF(pad, y, inside, tall_row));
            y += tall_row;
        }
    }
    y += 22 * s;
    const double button_h = buttons.first().area.height();
    // Side by side from the right; one under the other where the window is too narrow for that.
    if (row <= inside) {
        double x = pad + inside;
        for (auto button = buttons.rbegin(); button != buttons.rend(); ++button) {
            x -= button->area.width();
            button->area.moveTopLeft({x, y});
            x -= 10 * s;
        }
        y += button_h;
    } else {
        for (Button& button : buttons) {
            button.area = QRectF(pad, y, inside, button_h);
            y += button_h + 8 * s;
        }
        y -= 8 * s;
    }
    const double tall_card = y + pad - 2 * s;
    const QRectF centre = question.page != nullptr && question.page != parentWidget()
                              ? QRectF(QPointF(question.page->mapTo(parentWidget(), QPoint(0, 0)).x(), 0), QSizeF(question.page->width(), height()))
                          : colours.centre.isEmpty() ? QRectF(rect())
                                                     : colours.centre;
    const double x = std::clamp(centre.center().x() - wide / 2, 16 * s, std::max(16 * s, width() - wide - 16 * s));
    const double top = std::clamp(centre.center().y() - tall_card / 2, 12 * s, std::max(12 * s, height() - tall_card - 12 * s));
    card = QRectF(std::round(x), std::round(top), std::round(wide), std::round(tall_card));
    for (QRectF* part : {&title_at, &body_at, &field_at, &note_at}) {
        if (!part->isEmpty()) {
            part->translate(card.topLeft());
        }
    }
    for (Button& button : buttons) {
        button.area.translate(card.topLeft());
    }
    for (QRectF& row_at : option_at) {
        row_at.translate(card.topLeft());
    }
    if (QWidget* edit = Edit(); edit != nullptr) {
        const QString style = QStringLiteral("background: transparent; color: %1; border: none; padding: 0; "
                                             "selection-background-color: %2; selection-color: %3;")
                                  .arg(colours.theme.ink.name(), colours.theme.accent.name(), colours.on_accent.name());
        edit->setStyleSheet(QStringLiteral("%1 { %2 }").arg(line != nullptr ? QStringLiteral("QLineEdit") : QStringLiteral("QPlainTextEdit"), style));
        edit->setFont(colours.field_text);
        QPalette palette = edit->palette();
        palette.setColor(QPalette::PlaceholderText, colours.theme.muted);
        edit->setPalette(palette);
        edit->setGeometry(field_at.adjusted(12 * s, 4 * s, -12 * s, -4 * s).toAlignedRect());
        edit->show();
        if (lines != nullptr) {
            lines->document()->setDocumentMargin(3 * s);
            lines->verticalScrollBar()->setStyleSheet(QStringLiteral(
                "QScrollBar:vertical { background: transparent; width: %1px; } QScrollBar::handle:vertical { background: %2; border-radius: %3px; min-height: 24px; } "
                "QScrollBar::add-line, QScrollBar::sub-line { height: 0; } QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }")
                                                          .arg(std::max(4, static_cast<int>(6 * s)))
                                                          .arg(Mix(colours.card, colours.theme.ink, 0.35).name())
                                                          .arg(std::max(2, static_cast<int>(3 * s))));
        }
    }
    update();
}

QWidget* AskCard::Edit() const {
    return line != nullptr ? static_cast<QWidget*>(line) : lines;
}

QString AskCard::Text() const {
    return line != nullptr ? line->text() : lines != nullptr ? lines->toPlainText() : QString();
}

void AskCard::Type(const QString& text) {
    if (line != nullptr) {
        line->setText(text);
    } else if (lines != nullptr) {
        lines->setPlainText(text);
    }
}

int AskCard::Options() const {
    return static_cast<int>(question.options.size());
}

int AskCard::AcceptButton() const {
    return Options() + static_cast<int>(buttons.size()) - 1;
}

int AskCard::CancelButton() const {
    return question.cancel.isEmpty() ? -1 : AcceptButton() - 1;
}

bool AskCard::CancelInHand() const {
    return held >= 0 && held == CancelButton();
}

QRectF AskCard::AcceptPlace() const {
    return buttons.last().area;
}

bool AskCard::Can() const {
    return question.options.isEmpty() ||
           std::any_of(question.options.cbegin(), question.options.cend(), [](const Option& option) { return option.on; });
}

void AskCard::Check(bool now) {
    settle.stop();
    const Checked said = question.check ? question.check(Text()) : Checked{};
    if (!said.mistake.isEmpty() && said.settling && !now) {
        mistake.clear();
        settle.start();
    } else {
        mistake = said.mistake;
    }
    update();
}

void AskCard::Hold(int part) {
    const int before = held;
    held = std::clamp(part, Edit() != nullptr ? -1 : 0, AcceptButton());
    if (held == -1) {
        Edit()->setFocus(Qt::OtherFocusReason);
    } else {
        setFocus(Qt::OtherFocusReason);
    }
    if (before != held && isVisible() && clock.elapsed() > OpenTime) {
        Play(0);
    }
    update();
}

void AskCard::Switch(int option, bool on) {
    if (question.options[option].on != on) {
        question.options[option].on = on;
        Play(1);
        update();
    }
}

void AskCard::Press(int part) {
    if (part < 0 || part > AcceptButton()) {
        return;
    }
    if (part < Options()) {
        Switch(part, !question.options[part].on);
        return;
    }
    const int does = buttons[part - Options()].does;
    if (does == -1) {
        Cancel();
    } else if (does == -2) {
        Accept();
    } else {
        Play(1);
        Leave(question.others[does].run);
    }
}

void AskCard::Accept() {
    if (leaving) {
        return;
    }
    const Checked said = question.check ? question.check(Text()) : Checked{};
    if (said.refused) {
        mistake = said.mistake;
        settle.stop();
        Play(3);
        Hold(-1);
        return;
    }
    if (!Can()) {
        Play(3);
        return;
    }
    Play(1);
    if (!question.options.isEmpty() && question.chosen) {
        QList<bool> on;
        for (const Option& option : std::as_const(question.options)) {
            on.append(option.on);
        }
        Leave([then = question.chosen, on] { then(on); });
        return;
    }
    Leave([then = std::move(accepted), text = Text()] {
        if (then) {
            then(text);
        }
    });
}

void AskCard::Cancel() {
    if (leaving) {
        return;
    }
    Play(2);
    Leave(question.cancelled);
}

void AskCard::Leave(std::function<void()> then) {
    if (leaving) {
        return;
    }
    leaving = true;
    left_at = clock.elapsed();
    settle.stop();
    const bool page_gone = had_page && question.page == nullptr;
    if (QWidget* edit = Edit(); edit != nullptr) {
        edit->hide();
    }
    setAttribute(Qt::WA_TransparentForMouseEvents);
    if (QWidget* window = parentWidget()) {
        window->setFocus();
    }
    frames.start();
    if (then && !page_gone) {
        then(); // may open another card, which deletes this one: nothing of it is used after
    }
}

bool AskCard::Key(int key) {
    if (leaving) {
        return true;
    }
    const bool in_field = held == -1 && Edit() != nullptr;
    // Whether the buttons stand side by side; where they are too wide for that, one under the other.
    const bool in_row = buttons.first().area.top() == buttons.last().area.top();
    switch (key) {
    case Qt::Key_Up:
    case Qt::Key_Down: {
        const int by = key == Qt::Key_Up ? 1 : -1;
        if (line != nullptr && question.step && in_field) {
            const QString next = question.step(line->text(), by);
            if (next != line->text()) {
                line->setText(next);
                line->selectAll();
                Play(0);
            }
        } else if (held >= Options()) {
            // From the buttons: up to the last row, else the field, else the button above.
            Hold(by < 0 ? held + (in_row ? 0 : 1) : Options() > 0 ? Options() - 1 : Edit() != nullptr ? -1 : held - 1);
        } else {
            Hold(held - by < Options() && !(in_field && Options() == 0) ? held - by : AcceptButton());
        }
        return true;
    }
    case Qt::Key_Left:
    case Qt::Key_Right:
        if (held >= 0 && held < Options()) {
            Switch(held, !question.options[held].on); // either way, as on the settings' rows
        } else if (in_field) {
            Hold(key == Qt::Key_Right || CancelButton() < 0 ? AcceptButton() : CancelButton());
        } else {
            Hold(std::max(Options(), held + (key == Qt::Key_Right ? 1 : -1)));
        }
        return true;
    case Qt::Key_Tab:
        Hold(held >= AcceptButton() ? -1 : held + 1);
        return true;
    case Qt::Key_Backtab:
        Hold(held <= (Edit() != nullptr ? -1 : 0) ? AcceptButton() : held - 1);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        in_field ? Accept() : Press(held);
        return true;
    case Qt::Key_Space:
        if (!in_field) {
            Press(held);
        }
        return true;
    case Qt::Key_Escape:
        Cancel();
        return true;
    default:
        return true;
    }
}

bool AskCard::eventFilter(QObject* watched, QEvent* event) {
    if (watched == parentWidget()) {
        if (event->type() == QEvent::Resize) {
            setGeometry(parentWidget()->rect());
        } else if (event->type() == QEvent::KeyPress && !leaving) {
            return Key(static_cast<QKeyEvent*>(event)->key()); // sent to the window itself
        }
        return false;
    }
    if (watched == question.page && event->type() == QEvent::Hide && !event->spontaneous()) {
        Leave(question.cancelled);
        return false;
    }
    if (watched != Edit() || leaving) {
        return QWidget::eventFilter(watched, event);
    }
    if (event->type() == QEvent::FocusIn && held != -1) {
        held = -1; // clicked into
        update();
    }
    if (event->type() == QEvent::ShortcutOverride) {
        event->accept(); // the window's one-letter shortcuts are letters here
        return true;
    }
    if (event->type() == QEvent::KeyPress) {
        auto* pressed = static_cast<QKeyEvent*>(event);
        const bool command = (pressed->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) != 0;
        switch (pressed->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            // In several lines Enter is a new one, and Ctrl+Enter saves.
            return lines != nullptr && !command ? false : Key(pressed->key());
        case Qt::Key_Up:
        case Qt::Key_Down:
            return lines != nullptr ? false : Key(pressed->key());
        case Qt::Key_Escape:
        case Qt::Key_Tab:
        case Qt::Key_Backtab:
            return Key(pressed->key());
        default:
            break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

bool AskCard::focusNextPrevChild(bool) {
    return false; // Tab goes along the card (Key)
}

void AskCard::keyPressEvent(QKeyEvent* event) {
    Key(event->key());
}

void AskCard::resizeEvent(QResizeEvent*) {
    Lay();
}

int AskCard::PartAt(const QPointF& at) const {
    for (int i = 0; i < option_at.size(); ++i) {
        if (option_at[i].contains(at)) {
            return i;
        }
    }
    for (int i = 0; i < buttons.size(); ++i) {
        if (buttons[i].area.contains(at)) {
            return Options() + i;
        }
    }
    return -1;
}

void AskCard::mouseMoveEvent(QMouseEvent* event) {
    const int at = PartAt(event->position());
    if (at != hover) {
        hover = at;
        update();
    }
    setCursor(at >= 0 ? Qt::PointingHandCursor : field_at.contains(event->position()) ? Qt::IBeamCursor : Qt::ArrowCursor);
}

void AskCard::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        return;
    }
    if (const int at = PartAt(event->position()); at >= 0) {
        held = at;
        Press(at);
    } else if (field_at.contains(event->position())) {
        Hold(-1);
    } else if (!card.contains(event->position()) && Text() == question.text) {
        Cancel(); // a click outside; with something typed the card stays
    }
}

void AskCard::wheelEvent(QWheelEvent* event) {
    event->accept(); // the page behind stays where it is
}

void AskCard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const double s = colours.scale > 0 ? colours.scale : 1;
    const qint64 t = clock.elapsed();
    const double shown = ReaderUi::ShownNow(leaving, leaving ? 1 - EaseOut(static_cast<double>(t - left_at) / CloseTime)
                                                             : EaseOut(static_cast<double>(t) / OpenTime));
    p.setOpacity(shown);
    p.fillRect(rect(), QColor(0, 0, 0, 120));

    const double round = 8 * s;
    for (int i = 4; i >= 1; --i) {
        const double by = i * 4 * s;
        QPainterPath shade;
        shade.addRoundedRect(card.adjusted(-by, -by + 8 * s, by, by + 8 * s), round + by, round + by);
        p.fillPath(shade, QColor(0, 0, 0, 16));
    }
    const ThemeColours& theme = colours.theme;
    const double line_w = std::max(1.0, s);
    p.setPen(QPen(theme.rule, line_w));
    p.setBrush(colours.card);
    p.drawRoundedRect(card, round, round);

    p.setFont(colours.title);
    p.setPen(theme.ink);
    Lines(&p, colours.title, title_at.topLeft(), title_at.width(), question.title);
    if (!body_at.isEmpty()) {
        p.setFont(colours.body);
        p.setPen(Mix(theme.muted, theme.ink, 0.35));
        Lines(&p, colours.body, body_at.topLeft(), body_at.width(), question.body);
    }
    if (!field_at.isEmpty()) {
        p.fillRect(field_at, theme.ground);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(held == -1 ? theme.ink : theme.rule, line_w));
        p.drawRect(field_at);
        p.setFont(colours.note);
        p.setPen(mistake.isEmpty() ? Mix(theme.muted, theme.ink, 0.2) : theme.ink);
        Lines(&p, colours.note, note_at.topLeft(), note_at.width(), mistake.isEmpty() ? question.hint : mistake);
    }
    for (int i = 0; i < option_at.size(); ++i) {
        const Option& option = question.options[i];
        const QRectF& row = option_at[i];
        if (hover == i) {
            p.fillRect(row, Faded(theme.ink, 0.05));
        }
        if (held == i) {
            p.fillRect(QRectF(row.left(), row.top(), 3 * s, row.height()), theme.accent);
        }
        p.fillRect(QRectF(row.left(), row.bottom() - 1, row.width(), 1), Faded(theme.rule, 0.6));
        const QRectF pill(row.right() - (SwitchWide + 6) * s, row.center().y() - SwitchTall * s / 2, SwitchWide * s, SwitchTall * s);
        const double base = row.center().y() + QFontMetricsF(colours.body).capHeight() / 2;
        const double detail = Put(p, colours.small, pill.left() - 14 * s, base, option.detail, Mix(theme.muted, theme.ink, 0.2), 1);
        const double left = row.left() + 12 * s;
        Put(p, colours.body, left, base, Fit(option.name, colours.body, pill.left() - 28 * s - detail - left), option.on ? theme.ink : theme.muted);
        PaintSwitch(p, pill, option.on, theme);
    }
    p.setFont(colours.button);
    for (int i = 0; i < buttons.size(); ++i) {
        const Button& button = buttons[i];
        const bool in_hand = Options() + i == held;
        const bool main = button.does == -2;
        const bool pointed = Options() + i == hover;
        QColor said = theme.ink;
        if (main && !Can()) {
            said = Faded(theme.muted, 0.7);
        } else if (main) {
            p.fillRect(button.area, pointed ? Mix(theme.accent, theme.ink, 0.15) : theme.accent);
            said = colours.on_accent;
        } else if (pointed) {
            p.fillRect(button.area, Faded(theme.ink, 0.07));
        }
        p.setBrush(Qt::NoBrush);
        if (!main || !Can()) {
            p.setPen(QPen(in_hand && !main ? theme.ink : theme.rule, line_w));
            p.drawRect(button.area);
        }
        if (in_hand && main) {
            // The one that Enter takes: an ink line round the filled button.
            p.setPen(QPen(theme.ink, line_w));
            p.drawRect(button.area.adjusted(-3 * s, -3 * s, 3 * s, 3 * s));
        }
        p.setPen(said);
        p.drawText(button.area, Qt::AlignCenter, button.label);
    }
}

} // namespace Home
