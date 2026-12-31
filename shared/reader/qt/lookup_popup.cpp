// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <utility>
#include <algorithm>
#include <cmath>
#include <QApplication>
#include <QRegularExpression>
#include <QPainterPath>
#include <QBuffer>
#include <QMouseEvent>
#include <QDateTime>
#include <QTimer>
#include <QImage>
#include <QResizeEvent>
#include <QShowEvent>
#if defined(_WIN32)
#include <windows.h>
#endif
#include <QJsonDocument>
#include <QLocale>
#include <QPainter>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QWheelEvent>
#include "reader/desktop/glossary.h"
#include "reader/desktop/text_line.h"
#include "reader/desktop/names.h"
#include "reader/desktop/popup_model.h"
#include "reader/qt/reduced_motion.h"
#include "reader/qt/host.h"
#include "reader/qt/lookup_popup.h"
#include "reader/qt/popup_web.h"
#include "reader/qt/reader_session.h"
#include "reader/core/console.h"
#include "reader/qt/reader_overlay.h"

namespace ReaderUi {

using ReaderApp::EscapeHtml;
using ReaderApp::LookupResult;
using ReaderApp::TermEntry;

namespace {

constexpr int PadLeft = 7;
constexpr int PadTop = 5;
constexpr int PadRight = 5;
constexpr int PadBottom = 4;
constexpr int EntryTop = 3;
constexpr int EntryBottom = 4;
constexpr int BoxGap = 6;
constexpr double HeadPx = 17;
constexpr double SensePx = 13;
constexpr double SmallPx = 11;
constexpr double BoxPx = 24;
constexpr int NormalMaxWidth = 420;
/// The page's default: wider than the classic popup, as a dictionary's own layout wants room.
constexpr int PageMaxWidth = 480;

constexpr int KindAdd = 1;
constexpr int KindBook = 2;
constexpr int KindLink = 3;

QString Hex(const QColor& colour) {
    return colour.name(QColor::HexRgb);
}

QString Span(const QString& text, int pixels, const QColor& colour, bool bold = false) {
    return QStringLiteral("<span style=\"font-size:%1px;color:%2;%3\">%4</span>")
        .arg(pixels)
        .arg(Hex(colour), bold ? QStringLiteral("font-weight:600;") : QString(), text);
}

/// JMdict lists a word's other spellings as an entry of its own; that is not a sense.
bool IsFormsList(const TermEntry& entry) {
    return entry.definition_tags.split(u' ').contains(QStringLiteral("forms"));
}

} // namespace

// Where the layer over the game is kept out of the window manager's hands
// (READER_OVERLAY_UNMANAGED=1), so is the popup: a window manager places a window whose
// parent it does not manage where it likes.
static bool Unmanaged() {
    return qEnvironmentVariableIntValue("READER_OVERLAY_UNMANAGED") != 0;
}

/// The popup belongs to a window that floats over another program's (OcrOverlay, CompanionWindow).
static bool OverFloating(const QWidget* parent) {
    return parent != nullptr && parent->window() != nullptr &&
           (parent->window()->windowFlags() & Qt::WindowStaysOnTopHint);
}

static Qt::WindowFlags PopupFlags(QWidget* parent) {
    Qt::WindowFlags flags = Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint;
    const bool over_floating = OverFloating(parent);
    if (over_floating) {
        flags |= Qt::WindowStaysOnTopHint;
    }
#ifdef _WIN32
    // Over a floating layer (OcrOverlay / CompanionWindow) on Windows, keep WA_ShowWithoutActivating
    // so hovering never steals focus from the game, but omit WindowDoesNotAcceptFocus so clicking
    // inside the popup activates it and deactivates games that poll global mouse state while foreground.
    if (!over_floating) {
        flags |= Qt::WindowDoesNotAcceptFocus;
    }
#else
    flags |= Qt::WindowDoesNotAcceptFocus;
#endif
    if (Unmanaged()) {
        flags |= Qt::X11BypassWindowManagerHint;
    }
    return flags;
}

LookupPopup::LookupPopup(QWidget* parent)
    : QWidget(parent, PopupFlags(parent)), may_cover{Unmanaged() || !OverFloating(parent)} {
    setAttribute(Qt::WA_ShowWithoutActivating);
    if (windowFlags() & Qt::WindowDoesNotAcceptFocus) {
        setFocusPolicy(Qt::NoFocus);
    }
    setMouseTracking(true);
    spin.setInterval(40);
    connect(&spin, &QTimer::timeout, this, qOverload<>(&QWidget::update));
}

LookupPopup::~LookupPopup() = default;

void LookupPopup::UpdateSpin() {
    const bool turning = std::any_of(entries.begin(), entries.end(), [](const Entry& entry) {
        return entry.state == CardState::Checking;
    });
    if (turning && !spin.isActive()) {
        spun.start();
        spin.start();
    } else if (!turning) {
        spin.stop();
    }
}

void LookupPopup::SetTextScale(int percent) {
    text_scale = std::clamp(percent, 50, 250);
}

void LookupPopup::SetCardCorner(Corner corner) {
    card_corner = corner;
}

LookupPopup::Corner LookupPopup::CornerOf(const QString& value) {
    // Match every saved corner explicitly so an unknown or empty value falls back to TopRight.
    if (value == QStringLiteral("bottom_left")) {
        return Corner::BottomLeft;
    }
    if (value == QStringLiteral("bottom_right")) {
        return Corner::BottomRight;
    }
    if (value == QStringLiteral("top_left")) {
        return Corner::TopLeft;
    }
    return Corner::TopRight;
}

void LookupPopup::Earlier(int index, const QJsonArray& lines, bool done) {
    if (web) {
        web->Call(QStringLiteral("Reader.earlier(%1, %2, %3)")
                      .arg(index)
                      .arg(QString::fromUtf8(QJsonDocument(lines).toJson(QJsonDocument::Compact)), done ? QStringLiteral("true") : QStringLiteral("false")));
    }
}

void LookupPopup::LinePlaying(qint64 id) {
    if (web) {
        web->Call(QStringLiteral("Reader.linePlaying(\"%1\")").arg(id));
    }
}

void LookupPopup::Said(int index, const QString& address) {
    if (web) {
        web->Call(QStringLiteral("Reader.said(%1, \"%2\")").arg(index).arg(address));
    }
}

void LookupPopup::Heard(const QString& id, int at, const QString& address) {
    if (web) {
        web->Call(QStringLiteral("Reader.heard(...%1)")
                      .arg(QString::fromUtf8(QJsonDocument(QJsonArray{id, at, address}).toJson(QJsonDocument::Compact))));
    }
}

void LookupPopup::SetTrail(const QStringList& words, const QString& here) {
    trail = words;
    trail_here = here;
}

void LookupPopup::SetAllowDuplicates(bool allow) {
    allow_duplicates = allow;
}

int LookupPopup::Scaled(double value) const {
    return std::max(1, static_cast<int>(std::lround(value * text_scale / 100.0)));
}

int LookupPopup::MaxWidth() const {
    // The page's width as set (the look's "width", 280 to 1000 px at 100 %); the classic popup's own.
    const int set = web ? look.value(QStringLiteral("width")).toInt() : 0;
    return Scaled(set > 0 ? std::clamp(set, 280, 1000) : (web ? PageMaxWidth : NormalMaxWidth));
}

QFont LookupPopup::BaseFont() const {
    QFont base = font();
    base.setFamilies(Style::JapaneseFamilies());
    base.setPixelSize(Scaled(SensePx));
    return base;
}

void LookupPopup::Clear() {
    entries.clear();
    scroll = 0;
    pad_chosen = 0;
    pressed_index = -1;
    pressed_kind = 0;
    ease_hold = -1;
    if (ease_hold_timer) {
        ease_hold_timer->stop();
    }
    UpdateSpin();
}

void LookupPopup::ShowAgain() {
    std::vector<std::pair<CardState, bool>> marks;
    for (const Entry& entry : entries) {
        marks.emplace_back(entry.state, entry.unknown);
    }
    if (const auto again = shown) { // a copy: the call sets it anew
        again();
    }
    for (std::size_t i = 0; i < marks.size() && i < entries.size(); ++i) {
        SetUnknown(static_cast<int>(i), marks[i].second);
        SetCardState(static_cast<int>(i), marks[i].first);
    }
}

/// The word, its reading, how it was inflected, and what frequency and pitch lists say.
QString LookupPopup::HistoryLine(const ReaderApp::LookupHistory& history, bool with_where) {
    // The app has no translations: "time(s)" would be shown as it is.
    QString line = history.count == 1 ? tr("Looked up once")
                                      : tr("Looked up %1 times").arg(history.count);
    if (with_where && history.first_ts > 0) {
        const QString when =
            QLocale().toString(QDateTime::fromMSecsSinceEpoch(history.first_ts).date(),
                               QStringLiteral("d MMM"));
        const QString where =
            history.first_title.isEmpty() ? history.first_game : history.first_title;
        line += where.isEmpty() ? tr(" · first %1").arg(when) : tr(" · first %1 in %2").arg(when, where);
    }
    return line;
}

QString LookupPopup::Headline(const LookupResult& result) const {
    const int small = Scaled(SmallPx);
    QString out = Span(EscapeHtml(result.expression), Scaled(HeadPx), Style::PopupText, true);
    const auto add_small = [&out, small](const QString& text, const QColor& colour) {
        out += Span(QStringLiteral("&nbsp;&nbsp;") + EscapeHtml(text), small, colour);
    };
    if (!result.DisplayReading().isEmpty()) {
        add_small(result.DisplayReading(), Style::PopupDim);
    }
    if (!result.reasons.isEmpty()) {
        add_small(QStringLiteral("« ") + result.reasons.join(QStringLiteral(" « ")), Style::PopupAccent);
    }
    for (const ReaderApp::PitchAccent& pitch : result.pitches) {
        QStringList positions;
        for (const int position : pitch.positions) {
            positions.append(QString::number(position));
        }
        add_small(u'[' + positions.join(u',') + u']', Style::PopupAccent);
    }
    for (const ReaderApp::Frequency& frequency : result.frequencies) {
        add_small(frequency.dictionary + u' ' + frequency.display, Style::PopupDim);
    }
    return out;
}

/**
 * One line per sense: its number, its tags where they differ from the sense before, its
 * glosses run together, and the dictionary's notes on it. With entries from several
 * dictionaries, each dictionary's senses are headed by its name.
 */
QString LookupPopup::Senses(const LookupResult& result) const {
    const int small = Scaled(SmallPx);
    const int sense = Scaled(SensePx);
    QList<TermEntry> shown;
    QStringList dictionaries;
    for (const TermEntry& entry : result.entries) {
        if (!IsFormsList(entry)) {
            shown.append(entry);
            if (!dictionaries.contains(entry.dictionary)) {
                dictionaries.append(entry.dictionary);
            }
        }
    }
    const bool several = dictionaries.size() > 1;
    const auto dim = [small](const QString& text) {
        return Span(EscapeHtml(text), small, Style::PopupDim);
    };
    QString out;
    QString dictionary;
    bool first = true;
    int number = 0;
    QString last_tags;
    for (const TermEntry& entry : shown) {
        const QList<ReaderApp::Glossary::Compact> definitions =
            ReaderApp::Glossary::CompactDefinitions(entry.glossary_json);
        if (definitions.isEmpty()) {
            continue;
        }
        if (!out.isEmpty()) {
            out += QStringLiteral("<br>");
        }
        if (first || entry.dictionary != dictionary) {
            first = false;
            dictionary = entry.dictionary;
            number = 0;
            last_tags.clear();
            if (several) {
                out += dim(entry.dictionary) + QStringLiteral("<br>");
            }
        }
        ++number;
        // Numbers among the tags only repeat the order of the senses.
        QStringList tag_list;
        for (const QString& tag : entry.definition_tags.split(u' ', Qt::SkipEmptyParts)) {
            bool is_number = false;
            tag.toInt(&is_number);
            if (!is_number) {
                tag_list.append(tag);
            }
        }
        const QString tags = tag_list.join(u',');
        out += dim(QString::number(number) + u' ');
        if (!tags.isEmpty() && tags != last_tags) {
            out += dim(tags + u' ');
        }
        last_tags = tags;
        QStringList glosses;
        QStringList notes;
        for (const ReaderApp::Glossary::Compact& definition : definitions) {
            glosses.append(definition.glosses);
            if (!definition.notes.isEmpty()) {
                notes.append(definition.notes);
            }
        }
        out += Span(EscapeHtml(glosses.join(QStringLiteral(" | "))), sense, Style::PopupText);
        if (!notes.isEmpty()) {
            out += dim(QStringLiteral(" (") + notes.join(QStringLiteral("; ")) + u')');
        }
    }
    return out;
}

namespace {
/// Each kanji's own term rows (FindTerms of the character alone), for the Kanji tab: a hover
/// from word to word asked the dictionaries again for every kanji of every word. Kept while a
/// popup stays open; one opened afresh starts it again, so that dictionaries changed in the
/// meantime (turned on or off, imported, deleted) are asked anew.
QHash<QString, QList<ReaderApp::TermEntry>>& KanjiTermCache() {
    static QHash<QString, QList<ReaderApp::TermEntry>> cache;
    return cache;
}
} // namespace

void LookupPopup::ShowResults(const QList<LookupResult>& results,
                              const QList<ReaderApp::LookupHistory>& history, bool with_where) {
    shown = [this, results, history, with_where] { ShowResults(results, history, with_where); };
    Clear();
    for (int i = 0; i < results.size(); ++i) {
        const LookupResult& result = results.at(i);
        Entry entry;
        entry.is_result = true;
        entry.head_length = static_cast<int>(result.expression.size());
        entry.document = std::make_unique<QTextDocument>();
        entry.document->setDocumentMargin(0);
        entry.document->setDefaultFont(BaseFont());
        const ReaderApp::LookupHistory said =
            i < history.size() ? history.at(i) : ReaderApp::LookupHistory{};
        // Who speaks a character, in words: the page has buttons for it instead.
        QString voiced;
        if (!result.entries.isEmpty() && result.entries.first().scoped) {
            const ReaderApp::Names::Card named = ReaderApp::Names::CardOf(result.entries.first().glossary_json);
            const QJsonObject card = voices.value(named.id).toObject();
            QStringList parts;
            for (const QJsonValue& one : card.value(QStringLiteral("heard")).toArray()) {
                parts.append(QStringLiteral("%1 (%2)").arg(one.toObject().value(QStringLiteral("name")).toString(),
                                                           one.toObject().value(QStringLiteral("title")).toString()));
            }
            if (!parts.isEmpty()) {
                voiced = tr("Voice: %1, also %2").arg(card.value(QStringLiteral("actor")).toString(), parts.join(QStringLiteral(", ")));
            } else if (!named.voice.isEmpty()) {
                voiced = tr("Voice: %1").arg(named.voice);
            }
        }
        auto html = [this, result, said, with_where, voiced] {
            QString out = Headline(result);
            if (!voiced.isEmpty()) {
                out += QStringLiteral("<br>") + Span(EscapeHtml(voiced), Scaled(SmallPx), Style::PopupDim);
            }
            if (said.count > 0) {
                out += QStringLiteral("<br>") +
                       Span(EscapeHtml(HistoryLine(said, with_where)), Scaled(SmallPx), Style::PopupDim);
            }
            const QString senses = Senses(result);
            if (!senses.isEmpty()) {
                out += QStringLiteral("<br>") + senses;
            }
            return out;
        };
        if (web) {
            // The page draws it: the text is made only if someone asks for it (PlainText).
            entry.html = html;
        } else {
            entry.document->setHtml(html());
        }
        entries.push_back(std::move(entry));
    }
    if (web) {
        // As JSON text: the glossaries go as they are stored, each headword's kept
        // (PopupModel::EntryText), each picture sent once.
        if (web_pictures.size() > 4000) {
            web_pictures.clear();
            web_forget_pictures = true;
        }
        const QHash<QString, QString> kinds = ReaderSession::Instance().Settings().DictionaryKinds();
        QByteArray model = "[";
        QJsonObject pictures;
        for (int i = 0; i < results.size(); ++i) {
            const bool counted = i < history.size() && history.at(i).count > 0;
            if (i > 0) {
                model += ',';
            }
            QByteArray entry = ReaderApp::PopupModel::EntryText(
                results.at(i), counted ? HistoryLine(history.at(i), with_where) : QString(), kinds, web_pictures,
                pictures);
            if (!offers_cards && entry.endsWith('}')) {
                entry.insert(entry.size() - 1, ",\"noCard\":true");
            }
            model += entry;
        }
        // Every unique kanji of the looked-up word, from the kanji dictionaries: on the Kanji tab.
        if (!results.isEmpty()) {
            const auto extract = [](const QString& text) {
                QStringList chars;
                QSet<QString> seen;
                const auto ucs4 = text.toUcs4();
                for (const uint raw : ucs4) {
                    const char32_t code = raw;
                    const bool ideograph = (code >= 0x4E00 && code <= 0x9FFF) || (code >= 0x3400 && code <= 0x4DBF) ||
                                           (code >= 0xF900 && code <= 0xFAFF) || (code >= 0x20000 && code <= 0x3134F) ||
                                           code == 0x3005;
                    if (!ideograph) {
                        continue;
                    }
                    const QString ch = QString::fromUcs4(&code, 1);
                    if (!seen.contains(ch)) {
                        seen.insert(ch);
                        chars.append(ch);
                    }
                }
                return chars;
            };
            QStringList chars = extract(results.first().matched_text);
            if (chars.isEmpty()) {
                chars = extract(results.first().expression);
            }
            if (!chars.isEmpty()) {
                auto& dictionaries = ReaderSession::Instance().Dictionaries();
                auto& kanji_terms = KanjiTermCache();
                if (!IsOpen() || kanji_terms.size() > 512) {
                    kanji_terms.clear();
                }
                QSet<QString> covered_term_kanji;
                for (const auto& r : results) {
                    for (const auto& e : r.entries) {
                        if (ReaderApp::PopupModel::KindOf(e, kinds) == QStringLiteral("kanji")) {
                            covered_term_kanji.insert(r.expression);
                            break;
                        }
                    }
                }
                for (const QString& character : chars) {
                    const QByteArray kanji = ReaderApp::PopupModel::KanjiText(dictionaries.FindKanji(character),
                                                                              dictionaries.FindKanjiMeta(character));
                    if (!kanji.isEmpty()) {
                        model += (model.size() > 1 ? "," : "") + kanji;
                    }
                    if (!covered_term_kanji.contains(character)) {
                        QList<ReaderApp::TermEntry> term_kanji;
                        auto found = kanji_terms.constFind(character);
                        if (found == kanji_terms.constEnd()) {
                            found = kanji_terms.insert(character, dictionaries.FindTerms(QStringList{character}));
                        }
                        for (const auto& e : *found) {
                            if (e.expression == character &&
                                ReaderApp::PopupModel::KindOf(e, kinds) == QStringLiteral("kanji")) {
                                term_kanji.append(e);
                            }
                        }
                        if (!term_kanji.isEmpty()) {
                            ReaderApp::LookupResult extra;
                            extra.expression = character;
                            extra.reading = term_kanji.first().reading;
                            extra.matched_text = character;
                            extra.entries = std::move(term_kanji);
                            QByteArray entry_json = ReaderApp::PopupModel::EntryText(
                                extra, {}, kinds, web_pictures, pictures);
                            if (entry_json.endsWith('}')) {
                                entry_json.insert(entry_json.size() - 1, ",\"noCard\":true");
                            }
                            if (!entry_json.isEmpty()) {
                                model += (model.size() > 1 ? "," : "") + entry_json;
                            }
                        }
                    }
                }
            }
        }
        model += ']';
        ShowOnPage(model, pictures);
    }
}

void LookupPopup::ShowMessage(const QString& message, bool offer_dictionaries) {
    shown = [this, message, offer_dictionaries] { ShowMessage(message, offer_dictionaries); };
    Clear();
    const auto add = [this](const QString& html, bool link) {
        Entry entry;
        entry.is_link = link;
        entry.document = std::make_unique<QTextDocument>();
        entry.document->setDocumentMargin(0);
        entry.document->setDefaultFont(BaseFont());
        entry.document->setHtml(html);
        entries.push_back(std::move(entry));
    };
    if (web) {
        ShowOnPage(QJsonArray(), QJsonObject{{QStringLiteral("text"), message},
                                   {QStringLiteral("dictionaries"), offer_dictionaries}});
    }
    add(Span(EscapeHtml(message), Scaled(SensePx), Style::PopupText), false);
    if (offer_dictionaries) {
        add(Span(EscapeHtml(tr("Open dictionaries")), Scaled(SensePx), Style::PopupAccent), true);
    }
}

// ---- Drawn by the popup page ----

namespace {
#include "reader/qt/popup_page.inc"

/// `text` as a string in the page's script.
QString JsString(const QString& text) {
    return QString::fromUtf8(QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact)).mid(1).chopped(1);
}

QString ThemeCss(const QString& name) {
    for (const PopupTheme& theme : PopupThemes) {
        if (name == QLatin1String(theme.name)) {
            return QString::fromUtf8(theme.css);
        }
    }
    return {}; // "console": the page's own stylesheet, in the console's colours
}
} // namespace

void LookupPopup::SetTheme(const QString& theme) {
    if (theme == theme_name && (web || theme == QStringLiteral("classic") || web_failed)) {
        return;
    }
    theme_name = theme;
    if (theme == QStringLiteral("classic") || web_failed) {
        if (web) {
            LeaveLayer();
            web->deleteLater();
            web = nullptr;
            update();
        }
        return;
    }
    if (!web) {
        // See-through around a theme's rounded corners; only possible before the window is made.
        if (!testAttribute(Qt::WA_WState_Created)) {
            setAttribute(Qt::WA_TranslucentBackground);
        }
        web = PopupWeb::Create(this, ReaderSession::DataDirectory() + QStringLiteral("/webview2"));
        if (!web) {
            web_failed = true;
            return;
        }
        if (InLayer() && !Unmanaged()) {
            // A window manager would give a window of the game's size a place, a frame or the
            // pointer of its own. What takes it away when another program comes to the front is
            // ReaderController.
            setWindowFlag(Qt::X11BypassWindowManagerHint);
        }
        web->setGeometry(rect());
        web->show();
        connect(web, &PopupWeb::Message, this, &LookupPopup::OnPageMessage);
        if (!user_css.isEmpty()) {
            web->SetUserStyle(user_css);
        }
        web->Call(QStringLiteral("Reader.setStyle(\"console\", %1)")
                      .arg(JsString(ConsoleCss())));
    }
    const QString css = ThemeCss(theme);
    web->Call(QStringLiteral("Reader.setStyle(\"theme\", %1)")
                  .arg(JsString(css)));
    UpdateBackdropBlur();
}

void LookupPopup::SetLook(const QJsonObject& look_) {
    look = look_;
    UpdateBackdropBlur();
}

bool LookupPopup::Translucent() const {
    const int opacity = look.value(QStringLiteral("opacity")).toInt(0);
    return opacity > 0 ? (opacity < 100)
                       : (theme_name == QStringLiteral("glass") || theme_name == QStringLiteral("kuro") ||
                          theme_name == QStringLiteral("furoshiki"));
}

bool LookupPopup::WantsBackdrop() const {
#if defined(_WIN32)
    return false; // the compositor blurs behind the window (UpdateBackdropBlur)
#else
    return web != nullptr && Translucent();
#endif
}

void LookupPopup::SetBackdrop(const QImage& picture) {
    if (picture.isNull()) {
        SetPictureBehind({}, {});
    }
    if (picture.isNull() && backdrop.isNull()) {
        return;
    }
    backdrop = picture;
    update();
}

int LookupPopup::CornerRadius() const {
    const int set = look.value(QStringLiteral("radius")).toInt(-1);
    if (set >= 0) {
        return std::min(set, 28);
    }
    // The theme's own --radius (base.css has 4px for a theme that says none).
    static const QRegularExpression radius(QStringLiteral("--radius:\\s*(\\d+)px"));
    const QRegularExpressionMatch match = radius.match(ThemeCss(theme_name));
    return match.hasMatch() ? match.captured(1).toInt() : 4;
}

void LookupPopup::UpdateBackdropBlur() {
#if !defined(_WIN32)
    if (!WantsBackdrop()) {
        SetBackdrop(QImage()); // solid again: nothing of the game under the page
    }
#endif
#if defined(_WIN32)
    if (!web || !testAttribute(Qt::WA_WState_Created)) {
        return;
    }
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    if (!hwnd) {
        return;
    }
    const bool translucent = Translucent();

    struct AccentPolicy {
        int accent_state;
        int accent_flags;
        unsigned int gradient_color;
        int animation_id;
    };
    struct WindowCompositionAttributeData {
        int attribute;
        void* data;
        std::size_t size;
    };
    using SetWcaFn = BOOL(WINAPI*)(HWND, WindowCompositionAttributeData*);
    static const SetWcaFn set_wca = [] {
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        return user32 ? reinterpret_cast<SetWcaFn>(
                            reinterpret_cast<void*>(GetProcAddress(user32, "SetWindowCompositionAttribute")))
                      : nullptr;
    }();
    if (set_wca) {
        AccentPolicy policy{translucent ? 3 /* ACCENT_ENABLE_BLURBEHIND */ : 0 /* ACCENT_DISABLED */, 0, 0, 0};
        WindowCompositionAttributeData data{19 /* WCA_ACCENT_POLICY */, &policy, sizeof(policy)};
        set_wca(hwnd, &data);
    }

    // Match Windows 11's DWM corner clip to the popup's rounded corners so the blur never bleeds outside.
    using DwmSetAttrFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static const DwmSetAttrFn dwm_set_attr = [] {
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        return dwm ? reinterpret_cast<DwmSetAttrFn>(
                         reinterpret_cast<void*>(GetProcAddress(dwm, "DwmSetWindowAttribute")))
                   : nullptr;
    }();
    if (dwm_set_attr) {
        DWORD corner_pref = 0; // DWMWCP_DEFAULT
        if (translucent) {
            const int radius = look.value(QStringLiteral("radius")).toInt(-1);
            if (radius == 0) {
                corner_pref = 1; // DWMWCP_DONOTROUND
            } else if (radius > 0 && radius <= 6) {
                corner_pref = 3; // DWMWCP_ROUNDSMALL
            } else if (radius > 6) {
                corner_pref = 2; // DWMWCP_ROUND
            } else if (theme_name == QStringLiteral("kuro") ||
                       theme_name == QStringLiteral("shoin")) {
                corner_pref = 1; // DWMWCP_DONOTROUND
            } else if (theme_name == QStringLiteral("paper") || theme_name == QStringLiteral("paper-dark") ||
                       theme_name == QStringLiteral("dense") ||
                       theme_name == QStringLiteral("console")) {
                corner_pref = 3; // DWMWCP_ROUNDSMALL
            } else {
                corner_pref = 2; // DWMWCP_ROUND
            }
        }
        dwm_set_attr(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner_pref, sizeof(corner_pref));
    }
#endif
}

namespace {
QString& ConsoleKeyHeld() {
    static QString key = QString::fromLatin1(Reader::ConsoleTraits::AppKey);
    return key;
}
} // namespace

QString LookupPopup::ThemeStyle(const QString& theme) {
    return ThemeCss(theme);
}

LookupPopup::Palette LookupPopup::ThemePalette(const QString& theme) {
    static QHash<QString, Palette> made;
    if (const auto found = made.constFind(theme); found != made.cend()) {
        return *found;
    }
    QHash<QString, QString> vars;
    const auto read = [&vars](const QString& css) {
        static const QRegularExpression variable(QStringLiteral("--([a-z-]+)\\s*:\\s*([^;}]+)"));
        QSet<QString> seen;
        for (auto it = variable.globalMatch(css); it.hasNext();) {
            const QRegularExpressionMatch match = it.next();
            if (!seen.contains(match.captured(1))) {
                seen.insert(match.captured(1));
                vars.insert(match.captured(1), match.captured(2).trimmed());
            }
        }
    };
    // The page's own :root (base.css comes first in it), then the theme's.
    read(QString::fromUtf8(PopupPage));
    read(theme == QStringLiteral("console") || theme == QStringLiteral("classic") ? ConsoleStyle() : ThemeCss(theme));
    static const QRegularExpression reference(QStringLiteral("^var\\(--([a-z-]+)\\)$"));
    static const QRegularExpression rgba(
        QStringLiteral("^rgba?\\(\\s*([\\d.]+)\\s*,\\s*([\\d.]+)\\s*,\\s*([\\d.]+)\\s*(?:,\\s*([\\d.]+)\\s*)?\\)$"));
    std::function<QColor(const QString&, int)> colour = [&](const QString& name, int depth) -> QColor {
        const QString value = vars.value(name);
        if (value.isEmpty()) {
            return {};
        }
        if (const QRegularExpressionMatch ref = reference.match(value); ref.hasMatch()) {
            return depth < 4 ? colour(ref.captured(1), depth + 1) : QColor();
        }
        if (const QRegularExpressionMatch m = rgba.match(value); m.hasMatch()) {
            const double alpha = m.captured(4).isEmpty() ? 1.0 : m.captured(4).toDouble();
            return QColor(m.captured(1).toDouble(), m.captured(2).toDouble(), m.captured(3).toDouble(),
                          std::clamp(static_cast<int>(alpha * 255), 0, 255));
        }
        const QColor plain = QColor::fromString(value);
        return plain.isValid() ? plain : QColor();
    };
    const auto first = [&](std::initializer_list<const char*> names) {
        for (const char* name : names) {
            const QColor found = colour(QString::fromLatin1(name), 0);
            if (found.isValid()) {
                return found;
            }
        }
        return QColor();
    };
    Palette palette;
    palette.ground = first({"raised", "ground"});
    palette.text = first({"text"});
    palette.valid = palette.ground.isValid() && palette.text.isValid();
    palette.dim = first({"dim", "text"});
    palette.accent = first({"accent", "text"});
    palette.rule = first({"rule", "edge", "dim", "text"});
    static const QRegularExpression radius(QStringLiteral("^(\\d+)px$"));
    if (const QRegularExpressionMatch m = radius.match(vars.value(QStringLiteral("radius"))); m.hasMatch()) {
        palette.radius = m.captured(1).toInt();
    }
    made.insert(theme, palette);
    return palette;
}

QString LookupPopup::ConsoleStyle() {
    QImage ground(64, 64, QImage::Format_ARGB32_Premultiplied);
    ground.fill(Qt::transparent);
    {
        QPainter painter(&ground);
        Style::PaintPopupGround(painter, ground.rect());
    }
    const QColor middle = ground.pixelColor(32, 32);
    return QStringLiteral(":root { --text: %1; --dim: %2; --accent: %3; --ground: %4; --edge: %5; "
                          "--box: %6; --box-pressed: %7; --sign: %8; --book: %9; }")
        .arg(Style::PopupText.name(), Style::PopupDim.name(), Style::PopupAccent.name(),
             middle.isValid() && middle.alpha() > 0 ? middle.name() : QStringLiteral("#f0f0f4"),
             Style::PopupEdge.name(), Style::PopupBox.name(), Style::PopupBoxPressed.name(),
             Style::PopupSign.name(), Style::PopupBookSign.name());
}

void LookupPopup::AskOnPage(int index) {
    if (web) {
        web->Call(QStringLiteral("Reader.ask(%1)").arg(index));
    }
}

void LookupPopup::AskPlaying(bool playing) {
    if (web) {
        web->Call(QStringLiteral("Reader.askPlaying(%1)").arg(playing ? "true" : "false"));
    }
}

void LookupPopup::AskDone() {
    if (web) {
        web->Call(QStringLiteral("Reader.askDone()"));
    }
}

namespace {
bool& PadInUseHeld() {
    static bool in_use = false;
    return in_use;
}
bool& PadInsideHeld() {
    static bool inside = false;
    return inside;
}
bool& PointerHiddenHeld() {
    static bool hidden = false;
    return hidden;
}
QJsonObject& PadKeysHeld() {
    static QJsonObject keys;
    return keys;
}
int& PadKeysCount() {
    static int count = 0;
    return count;
}
} // namespace

namespace {
std::function<void(const QString&)>& FeedbackHeld() {
    static std::function<void(const QString&)> feedback;
    return feedback;
}
} // namespace

void LookupPopup::SetFeedback(std::function<void(const QString& kind)> feedback) {
    FeedbackHeld() = std::move(feedback);
}

void LookupPopup::SetPadInUse(bool on) {
    PadInUseHeld() = on;
}

bool LookupPopup::PadInUse() {
    return PadInUseHeld();
}

void LookupPopup::SetPadInside(bool on) {
    PadInsideHeld() = on;
}

void LookupPopup::SetPointerHidden(bool on) {
    if (PointerHiddenHeld() == on) {
        return;
    }
    PointerHiddenHeld() = on;
    // Every popup there is: a game's, the strip's, the companion's.
    for (QWidget* const widget : QApplication::allWidgets()) {
        if (auto* const popup = qobject_cast<LookupPopup*>(widget)) {
            popup->ShowPad();
        }
    }
}

void LookupPopup::SetPadKeys(const QJsonObject& keys) {
    if (PadKeysHeld() != keys) {
        PadKeysHeld() = keys;
        ++PadKeysCount();
    }
}

void LookupPopup::ShowPad() {
    if (web && pointer_hidden_shown != PointerHiddenHeld()) {
        pointer_hidden_shown = PointerHiddenHeld();
        web->Call(QStringLiteral("Reader.setPointerHidden(%1)").arg(pointer_hidden_shown ? "true" : "false"));
    }
    if (web && inside_shown != PadInsideHeld()) {
        inside_shown = PadInsideHeld();
        web->Call(QStringLiteral("Reader.setInside(%1)").arg(inside_shown ? "true" : "false"));
    }
    if (web && (pad_shown != PadInUse() || pad_keys_shown != PadKeysCount())) {
        pad_shown = PadInUse();
        pad_keys_shown = PadKeysCount();
        web->Call(QStringLiteral("Reader.setPad(%1, %2)")
                      .arg(pad_shown ? "true" : "false",
                           QString::fromUtf8(QJsonDocument(PadKeysHeld()).toJson(QJsonDocument::Compact))));
    }
}

void LookupPopup::PadTab(int step) {
    if (web) {
        ShowPad();
        web->Call(QStringLiteral("Reader.tab(%1)").arg(step < 0 ? -1 : 1));
    }
}

void LookupPopup::PadKanji(int step) {
    if (web) {
        ShowPad();
        web->Call(QStringLiteral("Reader.kanjiStep(%1)").arg(step < 0 ? -1 : 1));
    }
}

void LookupPopup::PadToggleMore() {
    if (web) {
        ShowPad();
        web->Call(QStringLiteral("Reader.toggleMore()"));
    }
}

void LookupPopup::PadMore(bool down) {
    if (web) {
        if (down) {
            ShowPad();
        }
        web->Call(down ? QStringLiteral("Reader.morePress()") : QStringLiteral("Reader.moreRelease()"));
    }
}

void LookupPopup::PadPart(int step) {
    if (web) {
        web->Call(QStringLiteral("Reader.part(%1)").arg(step < 0 ? -1 : 1));
    }
}

void LookupPopup::PadCollapse() {
    if (web) {
        web->Call(QStringLiteral("Reader.collapse()"));
    }
}

void LookupPopup::PadPick() {
    if (web) {
        ShowPad();
        web->Call(QStringLiteral("Reader.pick()"));
    }
}

void LookupPopup::PadStick(float x, float y) {
    // Told only as it moves: the page goes on by itself while the stick is held.
    if (!web || (std::abs(x - stick_x) < 0.05F && std::abs(y - stick_y) < 0.05F)) {
        return;
    }
    stick_x = x;
    stick_y = y;
    web->Call(QStringLiteral("Reader.stick(%1, %2)").arg(static_cast<double>(x), 0, 'f', 2).arg(static_cast<double>(y), 0, 'f', 2));
}

void LookupPopup::PadSay() {
    if (web) {
        web->Call(QStringLiteral("Reader.sayChosen()"));
    }
}

bool LookupPopup::CopyChosen() {
    if (web) {
        web->Call(QStringLiteral("Reader.copy()"));
        return true;
    }
    return false;
}

void LookupPopup::PadEntry(int step) {
    if (web) {
        ShowPad();
        web->Call(QStringLiteral("Reader.entry(%1)").arg(step < 0 ? -1 : 1));
        return;
    }
    // Drawn here: from one result's top to the next.
    int results = 0;
    for (const Entry& entry : entries) {
        results += entry.is_result ? 1 : 0;
    }
    if (results == 0) {
        return;
    }
    pad_chosen = std::clamp(pad_chosen + (step < 0 ? -1 : 1), 0, results - 1);
    ScrollTo(pad_chosen == 0 ? 0 : entries[static_cast<std::size_t>(pad_chosen)].top);
}

void LookupPopup::PadAdd(bool audio) {
    if (web) {
        ShowPad();
        web->Call(QStringLiteral("Reader.addChosen(%1)").arg(audio ? "true" : "false"));
        return;
    }
    if (pad_chosen < ResultCount() && entries[static_cast<std::size_t>(pad_chosen)].is_result &&
        GetCardState(pad_chosen) != CardState::Working) {
        emit AddRequested(pad_chosen, audio ? 1 : 0);
    }
}

void LookupPopup::ScrollBy(int dy) {
    if (web) {
        web->Call(QStringLiteral("Reader.scrollBy(%1)").arg(dy));
        return;
    }
    ScrollTo(scroll + dy);
}

void LookupPopup::SetConsoleKey(const QString& key) {
    ConsoleKeyHeld() = key;
}

void LookupPopup::SetUserCss(const QString& css) {
    if (css == user_css && web) {
        return;
    }
    user_css = css;
    if (web) {
        web->SetUserStyle(css);
    }
}

QString LookupPopup::ConsoleCss() const {
    return ConsoleStyle();
}

namespace {
QJsonObject StylesOf(const QHash<QString, QString>& styles) {
    QJsonObject out;
    for (auto it = styles.cbegin(); it != styles.cend(); ++it) {
        out.insert(it.key(), it.value());
    }
    return out;
}
} // namespace

void LookupPopup::ShowOnPage(const QJsonArray& model_entries, const QJsonObject& message) {
    // Each picture once: the page keeps those it was given.
    QJsonArray shown_entries = model_entries;
    QJsonObject pictures;
    if (web_pictures.size() > 4000) {
        web_pictures.clear();
        web_forget_pictures = true;
    }
    ReaderApp::PopupModel::SharePictures(shown_entries, web_pictures, pictures);
    ShowOnPage(QJsonDocument(shown_entries).toJson(QJsonDocument::Compact), pictures, message);
}

void LookupPopup::ShowOnPage(const QByteArray& entries_json, const QJsonObject& pictures, const QJsonObject& message) {
    static const char* const corners[] = {"bottom_left", "bottom_right", "top_left", "top_right"};
    // A long session's pictures are let go now and then, and the page forgets them too.
    const bool forget_pictures = std::exchange(web_forget_pictures, false);
    QJsonObject model{
        {QStringLiteral("corner"), QString::fromLatin1(corners[static_cast<int>(card_corner)])},
        {QStringLiteral("duplicates"), allow_duplicates},
        {QStringLiteral("markUnknown"), mark_unknown},
        {QStringLiteral("scale"), text_scale},
        {QStringLiteral("look"), look},
        {QStringLiteral("still"), ReducedMotion()},
        {QStringLiteral("console"), ConsoleKeyHeld()},
        {QStringLiteral("game"), ReaderSession::Instance().GameKey()},
        // Hovering words inside definitions respects the reader's hover lookup mode ("always",
        // "shift", or "off").
        {QStringLiteral("hover"), ReaderSession::Instance().Settings().HoverLookup()},

        // A controller: the d-pad goes from entry to entry, and its buttons are marked.
        {QStringLiteral("choose"), true},
        // The word and its definitions can be copied, and web links in them opened.
        {QStringLiteral("copy"), true},
        {QStringLiteral("links"), true},
        {QStringLiteral("earlier"), earlier_offered ? QJsonValue(QJsonObject{{QStringLiteral("opens"), earlier_opens}}) : QJsonValue(false)},
        {QStringLiteral("pad"), PadInUse()},
        {QStringLiteral("inside"), PadInsideHeld()},
        {QStringLiteral("pointerHidden"), PointerHiddenHeld()},
        {QStringLiteral("keys"), PadKeysHeld()},
        {QStringLiteral("labels"),
         QJsonObject{{QStringLiteral("add"), tr("Add to Anki")},
                     {QStringLiteral("pick"), tr("Use on card")},
                     {QStringLiteral("picked"), tr("On card")},
                     {QStringLiteral("addAudio"), tr("Add to Anki with audio")},
                     {QStringLiteral("book"), tr("In Anki · Show card")},
                     {QStringLiteral("forms"), tr("forms")},
                     {QStringLiteral("more"), tr("more")},
                     {QStringLiteral("dictionaries"), tr("Open dictionaries")},
                     {QStringLiteral("copy"), tr("Copy")},
                     {QStringLiteral("back"), tr("Back")},
                     {QStringLiteral("say"), tr("Play audio")},
                     {QStringLiteral("linesWith"), tr("Lines with this word")},
                     {QStringLiteral("noLines"), tr("No other lines found")},
                     {QStringLiteral("searching"), tr("Searching…")},
                     {QStringLiteral("playLine"), tr("Play line")},
                     {QStringLiteral("noAudio"), tr("No recording")},
                     {QStringLiteral("profile"), tr("Profile")},
                     {QStringLiteral("voice"), tr("Voice")},
                     {QStringLiteral("birthday"), tr("Birthday")},
                     {QStringLiteral("age"), tr("Age")},
                     {QStringLiteral("height"), tr("Height")},
                     {QStringLiteral("blood"), tr("Blood type")},
                     {QStringLiteral("listen"), tr("Listen")},
                     {QStringLiteral("stop"), tr("Stop")},
                     {QStringLiteral("keep"), tr("With audio")},
                     {QStringLiteral("drop"), tr("Without audio")}}}};
    if (!message.isEmpty()) {
        model.insert(QStringLiteral("message"), message);
    }
    if (InLayer()) {
        model.insert(QStringLiteral("stage"), LayerModel());
    }
    if (!voices.isEmpty()) {
        model.insert(QStringLiteral("voices"), voices);
    }
    if (!trail.isEmpty()) {
        model.insert(QStringLiteral("trail"), QJsonArray::fromStringList(trail));
        model.insert(QStringLiteral("here"), trail_here);
    }
    if (!pictures.isEmpty()) {
        model.insert(QStringLiteral("pictures"), pictures);
    }
    if (forget_pictures) {
        model.insert(QStringLiteral("forgetPictures"), true);
    }
    // The dictionaries' own stylesheets (styles.css), each for its own senses: only when they
    // are not what the page has (it keeps them, scoped, between lookups).
    QHash<QString, QString> styles = ReaderSession::Instance().Dictionaries().Styles();
    // The user's CSS for a dictionary comes after that dictionary's own.
    const QJsonObject own_css = ReaderSession::Instance().Settings().DictionaryCss();
    for (auto it = own_css.begin(); it != own_css.end(); ++it) {
        const QString before = styles.value(it.key());
        styles.insert(it.key(), before.isEmpty() ? it.value().toString() : before + QLatin1Char('\n') + it.value().toString());
    }
    if (!web_styles_sent || styles != web_styles) {
        model.insert(QStringLiteral("styles"), StylesOf(styles));
        web_styles = styles;
        web_styles_sent = true;
    }
    pad_shown = PadInUse();
    inside_shown = PadInsideHeld();
    pointer_hidden_shown = PointerHiddenHeld();
    web_layout = false;
    web_part_before = web_part_after = false;
    web_add.clear();
    web_book.clear();
    // The entries go in as the text they are.
    QByteArray text = QJsonDocument(model).toJson(QJsonDocument::Compact);
    text.chop(1);
    text += ",\"entries\":";
    text += entries_json;
    text += '}';
    web->Call(QStringLiteral("Reader.show(%1)").arg(QString::fromUtf8(text)));
}

namespace {
/// Animate popup height transitions on Windows (WebView2) only. On Linux with Qt WebEngine, each
/// animation frame resizes the WebEngine view at 50-100 ms per frame, causing noticeable tab-switch
/// lag; snapping immediately to the new height keeps tab changes at 17 ms.
bool EaseHeight() {
#if defined(_WIN32)
    return true;
#else
    return false;
#endif
}
} // namespace

void LookupPopup::OnPageMessage(const QJsonObject& message) {
    const QString type = message.value(QStringLiteral("type")).toString();
    const int index = message.value(QStringLiteral("index")).toInt(-1);
    if (type == QStringLiteral("ready")) {
        // A page (loaded again) has none of what was sent before.
        web_pictures.clear();
        web_styles_sent = false;
        web_part_before = web_part_after = false;
        web_opened = false;
        picture_behind.clear();
        if (web && !EaseHeight() && !InLayer()) {
            web->Call(QStringLiteral("Reader.easeInPage(true, %1)").arg(fit_entry ? QStringLiteral("true") : QStringLiteral("false")));
            web->Call(QStringLiteral("Reader.anchor('%1')").arg(anchor_bottom ? QStringLiteral("bottom") : QStringLiteral("top")));
        }
    }
    if (type == QStringLiteral("eased")) {
        ApplyPendingFit();
        return;
    }
    if (type == QStringLiteral("feedback")) {
        if (FeedbackHeld()) {
            FeedbackHeld()(message.value(QStringLiteral("kind")).toString());
        }
        return;
    }
    if (type == QStringLiteral("earlier")) {
        if (index >= 0) {
            emit EarlierRequested(index, message.value(QStringLiteral("on")).toBool());
        }
        return;
    }
    if (type == QStringLiteral("line")) {
        // An ID goes through the page as text: a number there has 53 bits.
        if (const qint64 id = message.value(QStringLiteral("id")).toString().toLongLong(); id > 0) {
            emit LineRequested(id, message.value(QStringLiteral("play")).toBool());
        }
        return;
    }
    if (type == QStringLiteral("parts")) {
        web_part_before = message.value(QStringLiteral("before")).toBool();
        web_part_after = message.value(QStringLiteral("after")).toBool();
        return;
    }
    if (type == QStringLiteral("opened")) {
        web_opened = message.value(QStringLiteral("on")).toBool();
        return;
    }
    if (type == QStringLiteral("size")) {
        const bool was_layout = web_layout;
        const int prev_height = web_height;
        const int prev_fit = web_fit;
        const int prev_need = web_need;
        const int prev_hold = ease_hold;
        const int tall_before = WebTall();
        web_height = static_cast<int>(std::ceil(message.value(QStringLiteral("height")).toDouble()));
        const int fit = static_cast<int>(std::ceil(message.value(QStringLiteral("fit")).toDouble(web_height)));
        const bool running = fit_ease != nullptr && fit_ease->state() == QAbstractAnimation::Running;
        // The page eases its box itself (Reader.easeInPage) where the window cannot ease its
        // height: a taller window at once; a shorter one only once the page has eased ("eased",
        // or a moment later), the old height held meanwhile; what is behind the window not drawn
        // while the window is larger than the box.
        const bool page_eases = !EaseHeight() && !InLayer() && message.value(QStringLiteral("pageEase")).toBool() && web_layout &&
                                isVisible();
        if (page_eases) {
            HoldBackdrop(300);
        }
        if (running && fit_target == fit) {
            // Easing to it already: let it go on.
        } else if (EaseHeight() && message.value(QStringLiteral("ease")).toBool() && fit_entry && web_fit > 0 &&
                   isVisible() && fit != web_fit) {
            if (fit_ease == nullptr) {
                fit_ease = new QVariantAnimation(this);
                fit_ease->setDuration(200);
                fit_ease->setEasingCurve(QEasingCurve::OutCubic);
                connect(fit_ease, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
                    web_fit = value.toInt();
                    emit LayoutChanged();
                });
            }
            fit_ease->stop();
            fit_target = fit;
            fit_ease->setStartValue(web_fit);
            fit_ease->setEndValue(fit);
            fit_ease->start();
        } else {
            if (running) {
                fit_ease->stop();
            }
            web_fit = fit;
        }
        if (page_eases && WebTall() < tall_before) {
            ease_hold = std::max(ease_hold, tall_before);
            if (ease_hold_timer == nullptr) {
                ease_hold_timer = new QTimer(this);
                ease_hold_timer->setSingleShot(true);
                connect(ease_hold_timer, &QTimer::timeout, this, &LookupPopup::ApplyPendingFit);
            }
            ease_hold_timer->start(400);
        }
        web_need = static_cast<int>(std::ceil(message.value(QStringLiteral("need")).toDouble(0)));
        web_scrolled = message.value(QStringLiteral("scrolled")).toInt();
        web_tabs = message.value(QStringLiteral("tabs")).toInt();
        web_rail = message.value(QStringLiteral("rail")).toBool();
        web_text = message.value(QStringLiteral("text")).toString();
        web_add.clear();
        web_book.clear();
        for (const QJsonValue& value : message.value(QStringLiteral("boxes")).toArray()) {
            const QJsonObject box = value.toObject();
            const QRect place(qRound(box.value(QStringLiteral("x")).toDouble()),
                              qRound(box.value(QStringLiteral("y")).toDouble()),
                              qRound(box.value(QStringLiteral("w")).toDouble()),
                              qRound(box.value(QStringLiteral("h")).toDouble()));
            const int at = box.value(QStringLiteral("index")).toInt();
            // The first plus (without the line's audio) is the word's plus; the second has its own.
            const QString kind = box.value(QStringLiteral("kind")).toString();
            if (kind == QStringLiteral("book")) {
                web_book.insert(at, place);
            } else if (kind == QStringLiteral("add")) {
                web_add.insert(at, place);
            }
        }
        web_layout = true;
        const QRect prev_box = layer_box;
        if (const QJsonArray at = message.value(QStringLiteral("at")).toArray(); at.size() == 4) {
            layer_box = QRectF(at[0].toDouble(), at[1].toDouble(), at[2].toDouble(), at[3].toDouble()).toAlignedRect();
            if (layer_box != prev_box) {
                NoteGeometry();
                ShapeInput();
            }
        }
        if (!was_layout || web_height != prev_height || web_fit != prev_fit || web_need != prev_need ||
            ease_hold != prev_hold || layer_box != prev_box) {
            emit LayoutChanged();
        }
    } else if (type == QStringLiteral("add")) {
        if (GetCardState(index) != CardState::Working) {
            const QJsonValue audio = message.value(QStringLiteral("audio"));
            QList<int> chosen;
            for (const QJsonValue& one : message.value(QStringLiteral("entries")).toArray()) {
                chosen.append(one.toInt());
            }
            emit AddRequested(index, audio.isBool() ? (audio.toBool() ? 1 : 0) : -1, chosen);
        }
    } else if (type == QStringLiteral("book")) {
        emit NotesRequested(index);
    } else if (type == QStringLiteral("dictionaries")) {
        emit DictionariesRequested();
    } else if (type == QStringLiteral("say")) {
        emit SayRequested(index);
    } else if (type == QStringLiteral("voice")) {
        emit VoiceRequested(message.value(QStringLiteral("id")).toString(), message.value(QStringLiteral("at")).toInt(-1));
    } else if (type == QStringLiteral("copy")) {
        if (const QString text = message.value(QStringLiteral("text")).toString(); !text.isEmpty()) {
            emit CopyRequested(text);
        }
    } else if (type == QStringLiteral("open")) {
        emit OpenRequested(message.value(QStringLiteral("address")).toString());
    } else if (type == QStringLiteral("lookup")) {
        const QString text = message.value(QStringLiteral("text")).toString();
        if (!text.isEmpty()) {
            emit LookInsideRequested(text, message.value(QStringLiteral("whole")).toBool());
        }
    } else if (type == QStringLiteral("back")) {
        emit BackRequested(message.value(QStringLiteral("to")).toInt(-1));
    } else if (type == QStringLiteral("listen")) {
        emit ListenRequested();
    } else if (type == QStringLiteral("keep")) {
        emit KeepRequested();
    } else if (type == QStringLiteral("drop")) {
        emit DropRequested();
    } else if (type == QStringLiteral("failed")) {
        // No engine after all: drawn here from now on.
        web_failed = true;
        LeaveLayer();
        web->deleteLater();
        web = nullptr;
        ShowAgain();
        update();
        emit LayoutChanged();
    } else if (type == QStringLiteral("gone")) {
        // Another page is made, which has nothing of what this one was given; a second end within
        // a minute gives the engine up. The caches go first: what is shown again is sent whole.
        web_failed = web_ended.isValid() && web_ended.elapsed() < 60000;
        web_ended.start();
        LeaveLayer();
        web->hide();
        web->deleteLater();
        web = nullptr;
        web_pictures.clear();
        web_styles_sent = false;
        web_opened = false;
        web_layout = false;
        SetTheme(theme_name);
        ShowAgain();
        if (web == nullptr) {
            update();
            emit LayoutChanged();
        }
    }
}

// ---- Where the popup is ----

bool LookupPopup::InLayer() const {
    return web != nullptr && may_cover && web->CanCoverGame();
}

bool LookupPopup::IsOpen() const {
    return isVisible() && (layer_open || !InLayer());
}

void LookupPopup::Open() {
    if (!InLayer()) {
        show();
        update();
        return;
    }
    layer_open = true;
    if (!isVisible()) {
        show();
    }
    raise(); // over what was shown over the game in the meantime
    ShapeInput();
    update();
}

void LookupPopup::Dismiss() {
    if (!InLayer()) {
        hide();
        return;
    }
    if (!layer_open) {
        return;
    }
    layer_open = false;
    ShapeInput();
    web->Call(QStringLiteral("Reader.close()"));
    if (!keeps_window) {
        // Once the page has drawn itself closed, so that the window does not come up again with
        // the words before on it.
        QTimer::singleShot(100, this, [this] {
            if (!layer_open && InLayer()) {
                hide();
            }
        });
    }
}

void LookupPopup::PutAway() {
    Dismiss();
    hide();
}

void LookupPopup::OverOthers(bool shown) {
    if (!isVisible() || !InLayer()) {
        return;
    }
    if (!shown) {
        update();
    } else if (underlay) {
        // gamescope shows the window that came up last, whatever lies above the others.
        hide();
        show();
    } else {
        raise();
    }
}

QRect LookupPopup::BoxInWindow() const {
    return InLayer() ? layer_box : rect();
}

QRect LookupPopup::Box() const {
    return BoxInWindow().translated(geometry().topLeft());
}

QJsonObject LookupPopup::LayerModel() const {
    return QJsonObject{{QStringLiteral("w"), layer.window.width()}, {QStringLiteral("h"), layer.window.height()},
                       {QStringLiteral("keepTop"), layer.keep_top}, {QStringLiteral("keepBottom"), layer.keep_bottom},
                       {QStringLiteral("near"), layer.near_x},      {QStringLiteral("wide"), layer.width},
                       {QStringLiteral("share"), layer.share},      {QStringLiteral("entry"), layer.to_entry},
                       {QStringLiteral("margin"), layer.margin},    {QStringLiteral("rate"), web->FrameRate()}};
}

void LookupPopup::PlaceInLayer(const Layer& place, bool with_results) {
    if (geometry() != place.window) {
        setGeometry(place.window);
    }
    if (with_results) {
        layer = place; // ShowOnPage hands it over with the words
    } else if (!(place == layer)) {
        layer = place;
        web->Call(QStringLiteral("Reader.stage(%1)")
                      .arg(QString::fromUtf8(QJsonDocument(LayerModel()).toJson(QJsonDocument::Compact))));
    }
}

void LookupPopup::ShapeInput() {
    if (InLayer() && testAttribute(Qt::WA_WState_Created)) {
        web->SetInputArea(this, layer_open ? layer_box : QRect());
    }
}

void LookupPopup::LeaveLayer() {
    if (!InLayer()) {
        return;
    }
    if (testAttribute(Qt::WA_WState_Created)) {
        web->SetInputArea(this, QRect(0, 0, 32767, 32767));
    }
    if (!Unmanaged()) {
        setWindowFlag(Qt::X11BypassWindowManagerHint, false); // hides it
        if (layer_open) {
            show();
        }
    } else if (!layer_open) {
        hide();
    }
}

QByteArray LookupPopup::EncodePicture(const QImage& picture) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    picture.save(&buffer, "JPG", 85);
    return bytes;
}

void LookupPopup::SetPictureBehind(const QByteArray& picture, const QRectF& place) {
    if (!InLayer() || (picture == picture_behind && (picture.isEmpty() || place == picture_place))) {
        return;
    }
    picture_behind = picture;
    picture_place = place;
    if (picture.isEmpty()) {
        web->Call(QStringLiteral("Reader.behind(\"\")"));
        return;
    }
    web->Call(QStringLiteral("Reader.behind(\"data:image/jpeg;base64,%1\", %2, %3, %4, %5)")
                  .arg(QString::fromLatin1(picture.toBase64()))
                  .arg(place.x() - geometry().x())
                  .arg(place.y() - geometry().y())
                  .arg(place.width())
                  .arg(place.height()));
}

void LookupPopup::HoldBackdrop(int hold_ms) {
    if (!WantsBackdrop() || InLayer()) {
        return;
    }
    backdrop_held_until = QDateTime::currentMSecsSinceEpoch() + hold_ms;
    update(); // gone from now on: it would stand at the old height while the box eases to the new one
    QTimer::singleShot(hold_ms + 5, this, [this] { update(); });
}

void LookupPopup::ApplyPendingFit() {
    if (ease_hold_timer) {
        ease_hold_timer->stop();
    }
    if (ease_hold < 0) {
        return;
    }
    ease_hold = -1;
    emit LayoutChanged();
}

int LookupPopup::WebTall() const {
    return fit_entry ? std::min(web_fit, web_height) : web_height;
}

void LookupPopup::SetFitEntry(bool on) {
    if (on == fit_entry) {
        return;
    }
    fit_entry = on;
    if (web && !EaseHeight() && !InLayer()) {
        web->Call(QStringLiteral("Reader.easeInPage(true, %1)").arg(on ? QStringLiteral("true") : QStringLiteral("false")));
    }
}

void LookupPopup::SetAnchorBottom(bool bottom) {
    if (bottom == anchor_bottom) {
        return;
    }
    anchor_bottom = bottom;
    if (web && !EaseHeight() && !InLayer()) {
        web->Call(QStringLiteral("Reader.anchor('%1')").arg(bottom ? QStringLiteral("bottom") : QStringLiteral("top")));
    }
}

void LookupPopup::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    NoteGeometry();
    if (web) {
        web->setGeometry(rect());
    }
    if (event->size().width() != event->oldSize().width()) {
        HoldBackdrop(); // a new width: the page is laid out again
    }
}

void LookupPopup::moveEvent(QMoveEvent* event) {
    QWidget::moveEvent(event);
    NoteGeometry();
}

void LookupPopup::NoteGeometry() {
    const QRect now = Box();
    if (IsOpen() && last_geometry.isValid() && now != last_geometry) {
        const QPoint at = PointerPosition();
        if (now.contains(at)) {
            kept = QRect();
        } else if (last_geometry.contains(at)) {
            kept = last_geometry; // it left the pointer behind
        } else if (!kept.contains(at)) {
            kept = QRect();
        }
    }
    last_geometry = now;
}

bool LookupPopup::Covers(const QPoint& global) const {
    if (!IsOpen()) {
        return false;
    }
    if (Box().contains(global)) {
        kept = QRect();
        return true;
    }
    if (kept.isValid() && kept.contains(global)) {
        return true;
    }
    kept = QRect();
    return false;
}

void LookupPopup::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    kept = QRect();
    last_geometry = Box();
    ShapeInput();
    UpdateBackdropBlur();
    HoldBackdrop();
}

void LookupPopup::SetMarkUnknown(bool mark) {
    mark_unknown = mark;
}

void LookupPopup::SetUnknown(int index, bool unknown) {
    if (index < 0 || index >= static_cast<int>(entries.size()) ||
        entries[static_cast<std::size_t>(index)].unknown == unknown) {
        return;
    }
    entries[static_cast<std::size_t>(index)].unknown = unknown;
    if (web) {
        web->Call(QStringLiteral("Reader.setUnknown(%1, %2)").arg(index).arg(unknown ? "true" : "false"));
    }
    update();
}

bool LookupPopup::IsUnknown(int index) const {
    return index >= 0 && index < static_cast<int>(entries.size()) &&
           entries[static_cast<std::size_t>(index)].unknown;
}

LookupPopup::CardState LookupPopup::GetCardState(int index) const {
    if (index < 0 || index >= static_cast<int>(entries.size())) {
        return CardState::Add;
    }
    return entries[static_cast<std::size_t>(index)].state;
}

void LookupPopup::SetCardState(int index, CardState state) {
    if (index < 0 || index >= static_cast<int>(entries.size())) {
        return;
    }
    entries[static_cast<std::size_t>(index)].state = state;
    if (web) {
        web->Call(QStringLiteral("Reader.setBox(%1, \"%2\")")
                      .arg(index)
                      .arg(ReaderApp::PopupModel::StateName(static_cast<int>(state))));
        return; // the page lays itself out and says so (LayoutChanged)
    }
    UpdateSpin();
    if (last_max_width > 0) {
        // What a box offers can change the room the text has, and the popup's size with it.
        const QSize size = Fit(last_max_width, last_max_height);
        if (size != this->size()) {
            resize(size);
        }
    }
    update();
}

int LookupPopup::BoxCount(const Entry& entry) const {
    if (!entry.is_result || !offers_cards) {
        return 0;
    }
    const bool in_deck = entry.state == CardState::InDeck;
    return (in_deck ? 1 : 0) + (in_deck && !allow_duplicates ? 0 : 1);
}

void LookupPopup::Layout(int max_width, int max_height) {
    last_max_width = max_width;
    last_max_height = max_height;
    const int available = std::max(60, max_width - PadLeft - PadRight);
    const int box = Scaled(BoxPx);

    // Lookup results always expand to the full available width so popup width stays consistent
    // across lookups; status messages size to fit their text.
    const bool results = std::any_of(entries.begin(), entries.end(),
                                     [](const Entry& entry) { return entry.is_result; });
    int natural = 0;
    for (Entry& entry : entries) {
        entry.document->setTextWidth(-1);
        int width = static_cast<int>(std::ceil(entry.document->idealWidth()));
        width += BoxCount(entry) * (box + BoxGap);
        natural = std::max(natural, width);
    }
    content_width = results ? available : std::clamp(natural, 60, available);

    int y = 0;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        Entry& entry = entries[i];
        if (i > 0) {
            y += 1; // the line between two headwords
        }
        entry.top = y;
        entry.text_top = EntryTop;
        const int boxes = BoxCount(entry);
        const int boxes_width = boxes * (box + BoxGap);
        const bool top = card_corner == Corner::TopLeft || card_corner == Corner::TopRight;
        const bool left = card_corner == Corner::TopLeft || card_corner == Corner::BottomLeft;
        // Top left: the headline begins after the boxes (its first line is indented).
        {
            QTextCursor cursor{entry.document->firstBlock()};
            QTextBlockFormat format = cursor.blockFormat();
            const qreal indent = card_corner == Corner::TopLeft && boxes > 0 ? boxes_width : 0;
            if (format.textIndent() != indent) {
                format.setTextIndent(indent);
                cursor.setBlockFormat(format);
            }
        }
        entry.document->setTextWidth(content_width);
        const int text_height = static_cast<int>(std::ceil(entry.document->size().height()));
        int height = EntryTop + text_height + EntryBottom;
        entry.add_box = QRect();
        entry.book_box = QRect();
        if (boxes > 0) {
            // The boxes stand in the chosen corner. Bottom left: a row of their own under the
            // text. Bottom right and top right: beside the last or the first line, or a row of
            // their own where that line leaves them no room. Top left: before the headline.
            bool own_row = card_corner == Corner::BottomLeft;
            if (card_corner == Corner::BottomRight || card_corner == Corner::TopRight) {
                const QTextBlock block = top ? entry.document->firstBlock() : entry.document->lastBlock();
                qreal line = 0;
                if (const QTextLayout* layout = block.layout(); layout && layout->lineCount() > 0) {
                    line = layout->lineAt(top ? 0 : layout->lineCount() - 1).naturalTextWidth();
                }
                own_row = line + boxes_width > content_width;
            }
            if (own_row) {
                height += box + 2;
                if (top) {
                    entry.text_top += box + 2;
                }
            } else {
                height = std::max(height, EntryTop + box + EntryBottom);
            }
            const int box_top = top ? entry.top + EntryTop - 1 : entry.top + height - EntryBottom + 1 - box;
            // The plus is the one nearer the corner, the book beside it.
            int x = left ? 0 : content_width - box;
            const int step = left ? box + BoxGap : -(box + BoxGap);
            const bool in_deck = entry.state == CardState::InDeck;
            if (!in_deck || allow_duplicates) {
                entry.add_box = QRect(x, box_top, box, box);
                x += step;
            }
            if (in_deck) {
                entry.book_box = QRect(x, box_top, box, box);
            }
        }
        entry.height = height;
        y += height;
    }
    content_height = y;
    scroll = std::clamp(scroll, 0, std::max(0, PadTop + content_height + PadBottom - max_height));
}

QSize LookupPopup::Fit(int max_width, int max_height) {
    if (web) {
        // As wide as it may be; as tall as the page said its content is.
        last_max_width = max_width;
        last_max_height = max_height;
        const int tall = web_layout ? std::max(WebTall(), ease_hold) : std::max(height(), 56);
        return QSize(max_width, std::clamp(tall, 1, std::max(max_height, 1)));
    }
    Layout(max_width, max_height);
    return QSize(PadLeft + content_width + PadRight,
                 std::min(PadTop + content_height + PadBottom, std::max(max_height, 1)));
}

int LookupPopup::MaxScroll() const {
    return std::max(0, PadTop + content_height + PadBottom - height());
}

void LookupPopup::ScrollTo(int y) {
    if (web) {
        web->Call(QStringLiteral("Reader.scrollTo(%1)").arg(y));
        return;
    }
    const int next = std::clamp(y, 0, MaxScroll());
    if (next != scroll) {
        scroll = next;
        update();
    }
}

QRect LookupPopup::AddBox(int index) const {
    if (web) {
        return web_add.value(index);
    }
    if (index < 0 || index >= static_cast<int>(entries.size())) {
        return {};
    }
    const QRect box = entries[static_cast<std::size_t>(index)].add_box;
    return box.isNull() ? box : box.translated(PadLeft, PadTop - scroll);
}

QRect LookupPopup::BookBox(int index) const {
    if (web) {
        return web_book.value(index);
    }
    if (index < 0 || index >= static_cast<int>(entries.size())) {
        return {};
    }
    const QRect box = entries[static_cast<std::size_t>(index)].book_box;
    return box.isNull() ? box : box.translated(PadLeft, PadTop - scroll);
}

QString LookupPopup::PlainText() const {
    QStringList parts;
    for (const Entry& entry : entries) {
        if (entry.html && entry.document->isEmpty()) {
            entry.document->setHtml(entry.html());
        }
        parts.append(entry.document->toPlainText());
    }
    return parts.join(u'\n');
}

int LookupPopup::HitTest(const QPoint& point, int& index) const {
    const QPoint content = point - QPoint(PadLeft, PadTop - scroll);
    // A little beyond the box it shows, up and to the left of it.
    const auto grown = [](const QRect& box) { return box.adjusted(-6, -6, 2, 2); };
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const Entry& entry = entries[i];
        index = static_cast<int>(i);
        if (!entry.add_box.isNull() && grown(entry.add_box).contains(content)) {
            return KindAdd;
        }
        if (!entry.book_box.isNull() && grown(entry.book_box).contains(content)) {
            return KindBook;
        }
        if (entry.is_link &&
            QRect(0, entry.top, content_width, entry.height).contains(content)) {
            return KindLink;
        }
    }
    index = -1;
    return 0;
}

void LookupPopup::DrawBox(QPainter& painter, const QRect& box, Sign sign, bool pressed_,
                          bool enabled) const {
    const bool book = sign == Sign::Book;
    const QColor colour = book ? Style::PopupBookSign : Style::PopupSign;
    QColor edge = colour;
    edge.setAlpha(0xA0);
    painter.setOpacity(enabled ? 1.0 : 0.4);
    painter.setPen(QPen(edge, 1));
    // Filled, not see-through: text may pass under a box.
    painter.setBrush(pressed_ ? Style::PopupBoxPressed : Style::PopupBox);
    painter.drawRoundedRect(QRectF(box).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
    const QRectF inner = QRectF(box).adjusted(box.width() * 0.24, box.height() * 0.24,
                                              -box.width() * 0.24, -box.height() * 0.24);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(colour, std::max(1.6, box.width() / 12.0), Qt::SolidLine, Qt::RoundCap,
                        Qt::RoundJoin));
    const double stroke = std::max(1.6, box.width() / 12.0);
    if (sign == Sign::Ring) {
        // A quarter of the ring faint, the rest turning: it is still being found out.
        QColor faint = colour;
        faint.setAlpha(0x50);
        painter.setPen(QPen(faint, stroke, Qt::SolidLine, Qt::RoundCap));
        painter.drawEllipse(inner);
        painter.setPen(QPen(colour, stroke, Qt::SolidLine, Qt::RoundCap));
        const int turned = static_cast<int>((spun.isValid() ? spun.elapsed() : 0) * 360 / 900 % 360);
        painter.drawArc(inner, -turned * 16, 270 * 16);
    } else if (!book) {
        painter.setOpacity((enabled ? 1.0 : 0.4) * (sign == Sign::PlusAway ? 0.6 : 1.0));
        painter.drawLine(QPointF(inner.center().x(), inner.top()),
                         QPointF(inner.center().x(), inner.bottom()));
        painter.drawLine(QPointF(inner.left(), inner.center().y()),
                         QPointF(inner.right(), inner.center().y()));
        if (sign == Sign::PlusAway) {
            // Anki did not answer: a grey dot in the corner, the plus still works.
            painter.setOpacity(enabled ? 1.0 : 0.4);
            const double dot = box.width() * 0.3;
            painter.setPen(QPen(Style::PopupBox, 1.2));
            painter.setBrush(QColor(0x8A, 0x8A, 0xA0));
            painter.drawEllipse(QRectF(box.right() - dot * 0.8, box.top() - dot * 0.2, dot, dot));
        }
    } else {
        Style::DrawOpenBook(painter, inner, colour, stroke);
    }
    painter.setOpacity(1.0);
}

void LookupPopup::paintEvent(QPaintEvent*) {
    if (web) {
        // The page draws all of it. A see-through window lets a click through wherever its
        // pixels are wholly clear (on Windows, a layered window): a fill all but invisible keeps
        // the clicks on the popup, not on the game under it.
        QPainter painter(this);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        if (InLayer()) {
            painter.fillRect(rect(), Qt::transparent);
            if (underlay) {
                painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
                underlay(painter);
            }
            return;
        }
        painter.fillRect(rect(), QColor(0, 0, 0, 1));
        if (!backdrop.isNull() && QDateTime::currentMSecsSinceEpoch() >= backdrop_held_until) {
            // What is behind the popup, blurred, inside the page's own corners: the see-through
            // page is drawn over it (where the system blurs nothing behind a window).
            painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
            painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
            QPainterPath corners;
            const int radius = CornerRadius();
            corners.addRoundedRect(QRectF(rect()), radius, radius);
            painter.setClipPath(corners);
            painter.drawImage(QRectF(rect()), backdrop);
        }
        return;
    }
    QPainter painter(this);
    Style::PaintPopupGround(painter, rect());
    painter.setRenderHint(QPainter::Antialiasing);

    painter.save();
    painter.setClipRect(QRect(1, 1, width() - 2, height() - 2));
    painter.translate(PadLeft, PadTop - scroll);
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const Entry& entry = entries[i];
        if (i > 0) {
            Style::PaintPopupRule(painter, QRect(0, entry.top - 1, content_width, 1));
        }
        if (entry.is_result) {
            Style::PaintPopupEntry(painter, QRectF(0, entry.top, content_width, entry.height),
                                   QRectF(0, entry.top + entry.text_top, content_width, Scaled(HeadPx) * 1.35),
                                   i == 0);
        }
        painter.save();
        painter.translate(0, entry.top + entry.text_top);
        if (entry.unknown && mark_unknown && entry.head_length > 0) {
            // A soft tint behind the headword and a line under it: not in Anki yet.
            const QTextBlock block = entry.document->firstBlock();
            if (block.layout() && block.layout()->lineCount() > 0) {
                const QTextLine line = block.layout()->lineAt(0);
                const qreal from = line.cursorToX(0);
                const qreal to = line.cursorToX(std::min(entry.head_length, block.length() - 1));
                const QRectF mark(from - 3, line.y(), to - from + 6, line.height());
                QColor tint = Style::PopupAccent;
                tint.setAlpha(0x30);
                painter.setPen(Qt::NoPen);
                painter.setBrush(tint);
                painter.drawRoundedRect(mark, 4, 4);
                tint.setAlpha(0xA0);
                painter.setBrush(tint);
                painter.drawRoundedRect(QRectF(mark.left() + 2, mark.bottom() - 2, mark.width() - 4, 2),
                                        1, 1);
            }
        }
        entry.document->drawContents(&painter);
        painter.restore();
        const bool working = entry.state == CardState::Working;
        const int index = static_cast<int>(i);
        if (!entry.book_box.isNull()) {
            DrawBox(painter, entry.book_box, Sign::Book,
                    pressed_index == index && pressed_kind == KindBook, true);
        }
        if (!entry.add_box.isNull()) {
            DrawBox(painter, entry.add_box,
                    entry.state == CardState::Checking ? Sign::Ring
                    : entry.state == CardState::Away   ? Sign::PlusAway
                                                       : Sign::Plus,
                    pressed_index == index && pressed_kind == KindAdd, !working);
        }
    }
    painter.restore();

    // How far it is scrolled, when there is more than fits.
    const int most = MaxScroll();
    if (most > 0) {
        const qreal total = PadTop + content_height + PadBottom;
        const qreal bar = std::max(12.0, height() * height() / total);
        const qreal top = (height() - bar) * scroll / most;
        painter.setPen(Qt::NoPen);
        painter.setBrush(Style::PopupEdge);
        painter.drawRoundedRect(QRectF(width() - 4, top, 3, bar), 1.5, 1.5);
    }

    Style::PaintPopupEdge(painter, rect());
}

void LookupPopup::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        pressed_kind = HitTest(event->position().toPoint(), pressed_index);
        update();
    }
    event->accept(); // clicks in the popup never fall through to the game
}

void LookupPopup::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        int index = -1;
        const int kind = HitTest(event->position().toPoint(), index);
        const bool same = kind != 0 && kind == pressed_kind && index == pressed_index;
        pressed_kind = 0;
        pressed_index = -1;
        update();
        if (same) {
            if (kind == KindAdd) {
                if (GetCardState(index) != CardState::Working) {
                    emit AddRequested(index, -1);
                }
            } else if (kind == KindBook) {
                emit NotesRequested(index);
            } else if (kind == KindLink) {
                emit DictionariesRequested();
            }
        }
    }
    event->accept();
}

void LookupPopup::mouseMoveEvent(QMouseEvent* event) {
    // The console's pointer here too, on a box as beside it: the system's hand and arrow are
    // another machine's.
    if (!pointer_set) {
        pointer_set = true;
        // A window that keeps the system's pointer (readerSystemPointer) keeps it over the popup too.
        const QWidget* host = parentWidget() != nullptr ? parentWidget()->window() : nullptr;
        if (host == nullptr || !host->property("readerSystemPointer").toBool()) {
            setCursor(Style::PointerCursor(Style::PointerSize(parentWidget()), devicePixelRatioF()));
        }
    }
    event->accept();
}

void LookupPopup::wheelEvent(QWheelEvent* event) {
    // Drawn here: a click of the wheel goes to the entry after or before, as a controller's stick
    // does (popup.js has the same for the page); an entry taller than the popup scrolls first.
    constexpr int Remnant = 20;
    const int delta = event->angleDelta().y();
    const int free = scroll - delta / 3;
    event->accept();
    if (delta == 0 || delta % QWheelEvent::DefaultDeltasPerStep != 0) {
        ScrollTo(free);
        return;
    }
    int at = -1;
    for (int i = 0; i < static_cast<int>(entries.size()) && entries[static_cast<std::size_t>(i)].is_result; ++i) {
        if (i == 0 || entries[static_cast<std::size_t>(i)].top <= scroll + 2) {
            at = i;
        }
    }
    if (at < 0) {
        ScrollTo(free);
        return;
    }
    const auto top = [this](int i) { return i == 0 ? 0 : entries[static_cast<std::size_t>(i)].top; };
    if (delta < 0) {
        const Entry& entry = entries[static_cast<std::size_t>(at)];
        const int end = PadTop + entry.top + entry.height + PadBottom - height(); // the scroll that shows its end
        const bool more = at + 1 < static_cast<int>(entries.size()) && entries[static_cast<std::size_t>(at + 1)].is_result;
        // What would be left for a next click to scroll is taken with this one when it is small.
        ScrollTo(end > scroll + 4 ? (free + Remnant > end ? end : free) : more ? top(at + 1) : free);
    } else if (scroll > top(at) + 4) {
        ScrollTo(free - Remnant < top(at) ? top(at) : free);
    } else {
        ScrollTo(at > 0 ? top(at - 1) : 0);
    }
}

void LookupPopup::leaveEvent(QEvent*) {
    if (pressed_kind != 0) {
        pressed_kind = 0;
        pressed_index = -1;
        update();
    }
}

} // namespace ReaderUi
