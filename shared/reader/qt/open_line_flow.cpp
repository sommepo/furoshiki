// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/qt/open_line_flow.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <QFontMetricsF>
#include <QPointer>
#include <QWidget>
#include "reader/desktop/glossary.h"
#include "reader/desktop/japanese_text.h"
#include "reader/desktop/names.h"
#include "reader/desktop/reader_database.h"
#include "reader/lookup/function_words.h"
#include "reader/qt/lookup_flow.h"
#include "reader/qt/reader_controller.h"
#include "reader/qt/reader_overlay.h"
#include "reader/qt/reader_session.h"
#include "reader/qt/reduced_motion.h"
#include "text/letter_cut.h"

namespace ReaderUi {

using ReaderApp::LineWord;
using ReaderApp::LookupResult;
using ReaderApp::PlacedText;

namespace {

OpenLine::Box BoxOf(const QRectF& rect) {
    return {static_cast<float>(rect.x()), static_cast<float>(rect.y()), static_cast<float>(rect.width()), static_cast<float>(rect.height())};
}
QRectF RectOf(const OpenLine::Box& box) {
    return QRectF(box.x, box.y, box.width, box.height);
}

/// The letters of a line's text from `offset` on, one code point each.
QString LetterAt(const QString& text, int offset) {
    const bool pair = offset + 1 < text.size() && text.at(offset).isHighSurrogate() && text.at(offset + 1).isLowSurrogate();
    return text.mid(offset, pair ? 2 : 1);
}
char32_t CodeOf(const QString& letter) {
    return letter.size() == 2 ? QChar::surrogateToUcs4(letter.at(0), letter.at(1)) : letter.isEmpty() ? U' ' : letter.at(0).unicode();
}
bool HasKanji(const QString& text) {
    const auto codes = text.toUcs4();
    return std::any_of(codes.begin(), codes.end(), [](char32_t code) { return ReaderApp::JapaneseText::IsKanji(code); });
}

/// 来る is read by its ending, not as its dictionary form is: 来て is きて and 来ない is こない.
QString ReadingOfComing(const QString& rest) {
    for (const char16_t* const after : {u"な", u"ら", u"さ", u"い", u"よ", u"ず", u"ぬ"}) {
        if (rest.startsWith(QStringView(after))) {
            return QStringLiteral("こ");
        }
    }
    return rest.startsWith(u'る') || rest.startsWith(u'れ') ? QStringLiteral("く") : QStringLiteral("き");
}

/// A reading over the letters [first, last] of a word as it is written.
struct Over {
    int first{};
    int last{};
    QString reading;
};
/// Where the reading of a dictionary form goes in the word as the line has it, which may be inflected.
QList<Over> ReadingsOver(const QString& written, const QString& expression, const QString& reading) {
    QList<Over> out;
    if (reading.isEmpty() || !HasKanji(written)) {
        return out;
    }
    if (expression.endsWith(QStringLiteral("来る")) && reading.endsWith(QStringLiteral("くる"))) {
        const int at = static_cast<int>(written.indexOf(u'来', expression.size() - 2));
        if (at >= 0) {
            out = ReadingsOver(written.left(at), expression.chopped(2), reading.chopped(2));
            out.append({at, at, ReadingOfComing(written.mid(at + 1))});
            return out;
        }
    }
    int at = 0;
    for (const ReaderApp::JapaneseText::FuriganaSegment& part : ReaderApp::JapaneseText::DistributeFurigana(expression, reading)) {
        const int length = static_cast<int>(part.text.size());
        if (written.mid(at, length) != part.text) {
            break; // the ending is inflected from here on
        }
        if (part.reading && !part.reading->isEmpty()) {
            out.append({at, at + length - 1, *part.reading});
        }
        at += length;
    }
    return out;
}

QString MeaningOf(const LookupResult& word) {
    for (const ReaderApp::TermEntry& entry : word.entries) {
        if (const ReaderApp::Names::Card card = ReaderApp::Names::CardOf(entry.glossary_json); card.found) {
            // Its reading stands above it: below goes who or what it is.
            return QString::fromStdString(OpenLine::ShortMeaning(card.role.toLower().toStdString()));
        }
        for (const ReaderApp::Glossary::Compact& definition : ReaderApp::Glossary::CompactDefinitions(entry.glossary_json)) {
            const QString meaning = QString::fromStdString(OpenLine::ShortMeaning(definition.glosses.toStdString()));
            if (!meaning.isEmpty()) {
                return meaning;
            }
        }
    }
    return {};
}

QColor ColourOf(std::uint32_t pixel) {
    return QColor::fromRgb(static_cast<QRgb>(pixel));
}

} // namespace

OpenLineFlow::OpenLineFlow(ReaderController* controller_, const EmulatorHost* host_, QWidget* window_)
    : QObject(controller_), controller{controller_}, host{host_}, window{window_}, heard{std::make_shared<Heard>()} {
    worker.setMaxThreadCount(2);
    timer.setTimerType(Qt::PreciseTimer);
    timer.setInterval(1000 / 120);
    connect(&timer, &QTimer::timeout, this, &OpenLineFlow::Step);
}

OpenLineFlow::~OpenLineFlow() {
    worker.waitForDone();
}

void OpenLineFlow::Press() {
    if (IsOpen()) {
        Close();
        return;
    }
    held = true;
    pressed.restart();
    if (state == State::Closing) {
        state = State::Open; // on its way back: it turns round
        Start();
        return;
    }
    Ask();
}

void OpenLineFlow::Release() {
    if (!held) {
        return;
    }
    held = false;
    waits = waits && pressed.elapsed() <= TapMs;
    if (IsOpen() && (pressed.elapsed() > TapMs || (state == State::Open && view.Now().opened.Empty()))) {
        Close();
    }
}

void OpenLineFlow::LineCame() {
    if (waits && state == State::Off && (held || pressed.elapsed() < WaitMs)) {
        Ask();
    }
}

void OpenLineFlow::Ask() {
    std::optional<Pick> found = pick ? pick() : std::nullopt;
    if (!found || found->text.characters.isEmpty()) {
        // The game is still typing it, maybe: it opens when it is there.
        waits = true;
        return;
    }
    waits = false;
    chosen = std::move(*found);
    state = State::Asking;
    line_id = chosen.text.presented.backlog_id;
    taken.reset();
    picture_came = false;
    words.reset();
    told.reset();
    opened_after_ms = -1;
    progress = 0;
    const int asked = ++request;
    controller->Lookups().Close();
    controller->Voice().End(); // both have the game stand still, and one of them has to have it go on

    // The game's picture first, while the game still runs: a core that stands still draws none.
    const QRectF whole(window->rect());
    const QPointer<OpenLineFlow> self(this);
    const auto from_picture = [self, asked] {
        self->controller->CaptureFrame(4096, [self, asked](const QImage& picture) {
            if (self) {
                self->OnPicture(asked, picture, self->controller->PictureArea());
            }
        });
    };
    if (host->grab_window_part) {
        host->grab_window_part(QRectF(0, 0, 1, 1), [self, asked, whole, from_picture](const QImage& picture) {
            if (!self || self->request != asked) {
                return;
            }
            picture.isNull() ? from_picture() : self->OnPicture(asked, picture, whole);
        });
    } else {
        from_picture();
    }
    QTimer::singleShot(PictureMs, this, [this, asked] { OnPicture(asked, QImage(), QRectF()); });

    controller->WordsOf(chosen.text.presented, [this, asked](const QList<LineWord>& line_words) {
        if (request == asked && state == State::Asking) {
            words = line_words;
            Build();
        }
    });
    auto& session = ReaderSession::Instance();
    ReaderApp::ReaderDatabase* database = &session.Database();
    const QString game = chosen.text.presented.game.isEmpty() ? session.GameKey() : chosen.text.presented.game;
    worker.start([self, asked, heard = heard, database, game] {
        auto book = std::make_shared<ToldReadings::Book>();
        {
            QMutexLocker lock(&heard->mutex);
            if (heard->game != game) {
                heard->game = game;
                heard->last = 0;
                heard->book = {};
            }
            try {
                for (const auto& line : database->LinesWithReadings(game, heard->last)) {
                    std::vector<ToldReadings::Span> spans;
                    for (const ReaderApp::RubySpan& span : line.ruby) {
                        spans.push_back({span.start, span.length, span.reading.toStdString()});
                    }
                    heard->book.Add(line.text.toStdString(), spans);
                    heard->last = line.id;
                }
            } catch (const std::exception&) {
                // No readings of the game's own, then: the dictionaries have theirs.
            }
            *book = heard->book;
        }
        PostToGui([self, asked, book] {
            if (self && self->request == asked && self->state == State::Asking) {
                self->told = book;
                self->Build();
            }
        });
    });
}

void OpenLineFlow::OnPicture(int asked, const QImage& picture, const QRectF& shows) {
    if (asked != request || state != State::Asking || picture_came) {
        return;
    }
    picture_came = true;
    Pause();
    if (picture.isNull() || shows.isEmpty()) {
        taken = Taken{false, {}, {}, {}, QColor(0xF4, 0xF4, 0xF2), QColor(0x1A, 0x1F, 0x27), chosen.text.box, {}, {}, {}};
        Build();
        return;
    }
    Cut(picture, shows);
}

void OpenLineFlow::Pause() {
    if (!paused && host->is_running && host->is_running() && host->pause) {
        host->pause();
        paused = true;
    }
}

void OpenLineFlow::Cut(const QImage& picture, const QRectF& shows) {
    const qreal per_x = picture.width() / shows.width();
    const qreal per_y = picture.height() / shows.height();
    const PlacedText& text = chosen.text;
    const qreal em = text.characters.first().drawn.height();
    const QRectF around = (chosen.box_known ? text.box : text.rows).adjusted(-em * 0.7, -em * 0.7, em * 0.7, em * 0.7).intersected(shows);
    const auto pixels = [&](const QRectF& rect) {
        return QRectF((rect.x() - shows.x()) * per_x, (rect.y() - shows.y()) * per_y, rect.width() * per_x, rect.height() * per_y).toAlignedRect();
    };
    const QRect crop = pixels(around).intersected(picture.rect());
    if (crop.width() < 8 || crop.height() < 8) {
        taken = Taken{false, {}, {}, {}, QColor(0xF4, 0xF4, 0xF2), QColor(0x1A, 0x1F, 0x27), text.box, {}, {}, {}};
        Build();
        return;
    }
    const auto area = [&](const QRectF& rect) {
        const QRect at = pixels(rect).translated(-crop.topLeft());
        return LetterCut::Area{at.x(), at.y(), at.width(), at.height()};
    };
    std::vector<LetterCut::Area> cells;
    std::vector<LetterCut::Area> erase;
    // The game's own readings are printed right above their letters; they are set anew with the others.
    QList<int> starts;
    const QString& written = text.presented.line.text;
    for (int at = 0; at < written.size(); at += static_cast<int>(LetterAt(written, at).size())) {
        starts.append(at);
    }
    for (const PlacedText::Glyph& glyph : text.characters) {
        cells.push_back(area(glyph.drawn));
        const int code = static_cast<int>(starts.indexOf(glyph.offset));
        for (const ReaderApp::RubySpan& span : text.presented.line.ruby) {
            if (code >= span.start && code < span.start + span.length) {
                const QRectF& drawn = glyph.drawn;
                erase.push_back(area(QRectF(drawn.left() - drawn.width() * 0.25, drawn.top() - drawn.height() * 0.55, drawn.width() * 1.5,
                                            drawn.height() * 0.55)));
            }
        }
    }
    std::size_t written_to = 0;
    for (qsizetype i = 0; i < text.characters.size(); ++i) {
        written_to = LetterAt(written, text.characters.at(i).offset).trimmed().isEmpty() ? written_to : static_cast<std::size_t>(i) + 1;
    }
    const LetterCut::Area box = area(chosen.box_known ? text.box : text.rows);
    const QImage part = picture.copy(crop).convertToFormat(QImage::Format_RGB32);
    const QRectF part_at(shows.x() + crop.x() / per_x, shows.y() + crop.y() / per_y, crop.width() / per_x, crop.height() / per_y);
    const QPointer<OpenLineFlow> self(this);
    worker.start([self, asked = request, part, part_at, cells, erase, box, per_x, per_y, written_to, own = own_type] {
        const int width = part.width();
        const int height = part.height();
        LetterCut::Cut cut = LetterCut::Take(reinterpret_cast<const std::uint32_t*>(part.constBits()), width, height,
                                             static_cast<int>(part.bytesPerLine() / 4), cells, erase, box);
        // Letters that the game has yet to type cannot be cut out: then all of them are set in our type.
        cut.clean = cut.clean && cut.written >= written_to && !own;
        Taken result;
        result.clean = cut.clean;
        result.at = part_at;
        result.ink = ColourOf(cut.ink);
        result.average = ColourOf(cut.average);
        result.inside = QRectF(part_at.x() + cut.inside.x / per_x, part_at.y() + cut.inside.y / per_y, cut.inside.width / per_x,
                               cut.inside.height / per_y);
        result.framed = QRectF(part_at.x() + cut.framed.x / per_x, part_at.y() + cut.framed.y / per_y, cut.framed.width / per_x,
                               cut.framed.height / per_y);
        if (cut.clean) {
            const auto image = [&](const std::vector<std::uint32_t>& from, QImage::Format format) {
                return QImage(reinterpret_cast<const uchar*>(from.data()), width, height, static_cast<qsizetype>(width) * 4, format).copy();
            };
            result.ground = image(cut.ground, QImage::Format_RGB32);
            result.letters = image(cut.letters, QImage::Format_ARGB32_Premultiplied);
            result.aside = QPointF(cut.aside_x / per_x, cut.aside_y / per_y);
            for (const LetterCut::Area& place : cut.places) {
                result.places.append(QRectF(place.x, place.y, place.width, place.height));
            }
        }
        PostToGui([self, asked, result] {
            if (self && self->request == asked && self->state == State::Asking) {
                self->taken = result;
                self->Build();
            }
        });
    });
}

void OpenLineFlow::Build() {
    if (state != State::Asking || !taken || !words || !told) {
        return;
    }
    const PlacedText& text = chosen.text;
    const QString& written = text.presented.line.text;
    OpenLineView::Content content;
    OpenLine::Line& line = content.line;

    // The letters where they were found in the picture, so that a reading stands in the middle above them.
    QList<QRectF> cells;
    for (const PlacedText::Glyph& glyph : text.characters) {
        cells.append(glyph.drawn.translated(taken->aside));
    }
    line.vertical = ReaderApp::WordWalk::Vertical(cells);
    line.separate = text.presented.line.IsChoice();
    offsets.clear();
    int row = 0;
    QHash<int, int> letter_at;
    for (int i = 0; i < text.characters.size(); ++i) {
        const PlacedText::Glyph& glyph = text.characters.at(i);
        if (i > 0) {
            const QRectF& before = text.characters.at(i - 1).drawn;
            row += line.vertical ? (glyph.drawn.center().y() < before.center().y() ? 1 : 0) : (glyph.row != text.characters.at(i - 1).row ? 1 : 0);
        }
        const QString letter = LetterAt(written, glyph.offset);
        line.letters.push_back({CodeOf(letter), row, BoxOf(cells.at(i))});
        content.letters.append(letter);
        letter_at.insert(glyph.offset, i);
        offsets.append(glyph.offset);
    }
    const auto letters_of = [&](int first, int last) {
        std::pair<int, int> range{-1, -1};
        for (int at = first; at <= last; ++at) {
            if (const auto found = letter_at.constFind(at); found != letter_at.constEnd()) {
                range.first = range.first < 0 ? *found : range.first;
                range.second = *found;
            }
        }
        return range;
    };
    for (int at = 0; at < offsets.size(); ++at) {
        line.at = chosen.at >= 0 && offsets.at(at) <= chosen.at ? at : line.at;
    }

    // Readings the game prints above this very line, by where they are in its text.
    QList<Over> printed;
    {
        QList<int> starts;
        for (int at = 0; at < written.size(); at += static_cast<int>(LetterAt(written, at).size())) {
            starts.append(at);
        }
        for (const ReaderApp::RubySpan& span : text.presented.line.ruby) {
            if (span.start >= 0 && span.length > 0 && span.start + span.length <= starts.size()) {
                const int end = span.start + span.length < starts.size() ? starts.at(span.start + span.length) : static_cast<int>(written.size());
                printed.append({starts.at(span.start), end - 1, span.reading});
            }
        }
    }
    const LookupFlow::NewWordRule rule = LookupFlow::NewWordRule::Now();
    const bool ranked = std::any_of(words->begin(), words->end(), [](const LineWord& word) {
        return ReaderApp::DictionaryLookup::ShownRank(word.head.frequencies).has_value();
    });
    const QFontMetricsF reading_type(OpenLineView::ReadingFont(100));
    const QFontMetricsF meaning_type(OpenLineView::MeaningFont(100));
    for (const LineWord& word : std::as_const(*words)) {
        const auto [first, last] = letters_of(word.first, word.last);
        if (first < 0) {
            continue;
        }
        const LookupResult& head = word.head;
        const QString here = written.mid(word.first, word.last - word.first + 1);
        OpenLine::Word out{first, last, {}, 0};
        QStringList readings;
        QString meaning;
        const auto read = [&](const Over& over) {
            const auto [from, to] = letters_of(over.first, over.last);
            if (from < 0 || over.reading.isEmpty()) {
                return;
            }
            out.readings.push_back({from, to,
                                    static_cast<float>(line.vertical ? static_cast<double>(over.reading.size())
                                                                     : reading_type.horizontalAdvance(over.reading) / 100)});
            readings.append(over.reading);
        };
        bool prints = false;
        for (const Over& over : std::as_const(printed)) {
            if (over.first >= word.first && over.first <= word.last) {
                read({over.first, std::min(over.last, word.last), over.reading});
                prints = true;
            }
        }

        OpenLine::Facts facts;
        facts.found = !head.expression.isEmpty();
        facts.function = ReaderLookup::IsFunctionWord(head.expression.toStdU16String(), head.reading.toStdU16String());
        facts.ignored = rule.ignored.contains(ReaderApp::ReaderSettings::IgnoredWord(head.expression, head.reading));
        facts.kanji = HasKanji(here);
        facts.one_kana = !facts.kanji && first == last;
        if (const auto rank = ReaderApp::DictionaryLookup::ShownRank(head.frequencies)) {
            facts.rank = *rank;
        }
        if (facts.found && !facts.function && !facts.ignored) {
            const LookupFlow::Judged judged = controller->Lookups().Judge(text.presented, head, word.first, word.last, rule);
            facts.anki = controller->Lookups().DeckKnows(text.presented, head, word.first, word.last);
            facts.is_new = judged.is_new;
        }
        if (OpenLine::NeedsHelp(facts, std::max(rule.skip_rank, rule.step_skip_rank), ranked)) {
            if (!prints) {
                std::optional<std::string> said;
                QString form = here;
                for (const QString& candidate : {here, head.expression}) {
                    if (!said) {
                        said = told->Of(candidate.toStdString(), {head.reading.toStdString()});
                        form = candidate;
                    }
                }
                for (const Over& over : ReadingsOver(here, said ? form : head.expression, said ? QString::fromStdString(*said) : head.reading)) {
                    read({word.first + over.first, word.first + over.last, over.reading});
                }
            }
            meaning = line.vertical ? QString() : MeaningOf(head);
            out.meaning_ems = meaning.isEmpty() ? 0 : static_cast<float>(meaning_type.horizontalAdvance(meaning) / 100);
        }
        line.words.push_back(std::move(out));
        content.readings.append(readings);
        content.meanings.append(meaning);
    }

    const QRectF picture = controller->PictureArea();
    const qreal em = text.characters.first().drawn.height();
    line.limits = BoxOf(picture.adjusted(em * 0.25, em * 0.2, -em * 0.25, -em * 0.2));
    QRectF rows;
    for (const QRectF& cell : cells) {
        rows = rows.united(cell);
    }
    QRectF inside;
    if (chosen.box_known) {
        inside = taken->inside.adjusted(em * 0.12, em * 0.1, -em * 0.12, -em * 0.1).united(rows);
    } else {
        // No box to stay in: as far to the right as the text stands from the left, and no further down.
        const qreal right = std::max(rows.right(), picture.right() - std::max(em * 0.5, rows.left() - picture.left()));
        inside = QRectF(rows.topLeft(), QPointF(line.vertical ? rows.right() : right, rows.bottom()));
    }
    line.inside = BoxOf(inside.intersected(picture));
    content.opened = OpenLine::Open(line);
    content.ground = taken->ground;
    content.cut = taken->letters;
    content.places = taken->places;
    content.picture_at = taken->at;
    content.ink = taken->ink;
    content.average = taken->average;
    content.box = text.box;
    content.ground_inside = taken->inside;
    content.ground_framed = taken->framed;
    content.box_known = chosen.box_known;
    content.ratio = window->devicePixelRatioF();
    const bool empty = content.opened.Empty();
    view.Set(std::move(content));
    taken.reset();
    state = State::Open;
    opened_after_ms = static_cast<int>(pressed.elapsed());
    if (empty) {
        controller->Notify(tr("No new words in this line"));
        if (!held) {
            Close(true);
        }
        return;
    }
    Start();
}

void OpenLineFlow::Start() {
    controller->Overlay()->SetOpened(&view, progress);
    emit Changed();
    if (ReducedMotion()) {
        progress = state == State::Closing ? 0 : 1;
        Step();
        return;
    }
    clock.restart();
    timer.start();
}

void OpenLineFlow::Step() {
    const qreal to = state == State::Closing ? 0 : 1;
    if (timer.isActive()) {
        // By the clock: a frame that comes late moves everything further.
        const qreal by = static_cast<qreal>(clock.nsecsElapsed()) / 1e6 / MoveMs;
        clock.restart();
        progress = to > progress ? std::min(to, progress + by) : std::max(to, progress - by);
    }
    controller->Overlay()->SetOpened(&view, progress);
    if (progress != to) {
        return;
    }
    timer.stop();
    if (state == State::Closing) {
        Finish();
    }
}

void OpenLineFlow::StandAt(qreal at) {
    if (state == State::Open) {
        timer.stop();
        progress = std::clamp(at, 0.0, 1.0);
        controller->Overlay()->SetOpened(&view, progress);
    }
}

void OpenLineFlow::Close(bool at_once) {
    if (state == State::Off) {
        return;
    }
    held = false;
    if (at_once || state == State::Asking || view.Now().opened.Empty()) {
        Finish();
        return;
    }
    if (state != State::Closing) {
        state = State::Closing;
        Start();
    }
}

void OpenLineFlow::Finish() {
    timer.stop();
    ++request;
    held = false;
    state = State::Off;
    line_id = -1;
    progress = 0;
    controller->Overlay()->SetOpened(nullptr, 0);
    view.Set({});
    if (paused) {
        paused = false;
        if (!controller->GamePausedByUser() && host->resume) {
            host->resume();
        }
    }
    emit Changed();
}

void OpenLineFlow::Place(QList<PlacedText>& placed) const {
    if (state != State::Open || view.Now().opened.Empty()) {
        return;
    }
    const OpenLine::Opened& opened = view.Now().opened;
    for (PlacedText& text : placed) {
        if (text.presented.backlog_id != line_id || text.characters.size() != static_cast<qsizetype>(opened.letters.size())) {
            continue;
        }
        QRectF rows;
        for (qsizetype i = 0; i < text.characters.size(); ++i) {
            PlacedText::Glyph& glyph = text.characters[i];
            const QRectF at = RectOf(opened.letters[static_cast<std::size_t>(i)]);
            glyph.drawn = at;
            // With its reading above it, and its meaning below.
            glyph.touch = at.adjusted(0, -at.height() * 0.45, 0, at.height() * 0.45);
            glyph.row = opened.rows[static_cast<std::size_t>(i)];
            rows = rows.united(at);
        }
        text.rows = rows;
        text.box = text.box.united(view.Area());
    }
}

QString OpenLineFlow::Said() const {
    static constexpr const char* States[] = {"off", "asking", "open", "closing"};
    const OpenLine::Opened& opened = view.Now().opened;
    QStringList help;
    for (const OpenLine::Set& set : opened.meanings) {
        help.append(QStringLiteral("%1=%2").arg(view.Now().readings.value(set.word).join(u'/'), view.Now().meanings.value(set.word)));
    }
    return QStringLiteral("%1 held=%2 paused=%3 progress=%4 after=%5ms scale=%6 rows=%7 part=%8 cut=%9 | ")
               .arg(QLatin1String(States[static_cast<int>(state)]))
               .arg(held)
               .arg(paused)
               .arg(progress, 0, 'f', 2)
               .arg(opened_after_ms)
               .arg(opened.scale, 0, 'f', 2)
               .arg(opened.rows.empty() ? 0 : opened.rows.back() + 1)
               .arg(opened.in_part)
               .arg(!view.Now().cut.isNull()) +
           help.join(QStringLiteral(" | "));
}

} // namespace ReaderUi
