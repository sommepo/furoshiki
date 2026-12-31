// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Furoshiki 3 library shelf page. Each library title renders as a vertical
// spine; the selected title expands to show its cover art, title, reading progress, and play
// button. Uses typography and hairlines without drop shadows or unnecessary icons. Themes define
// seven colors and three fonts (shelf/*.json). Included by home_window.cpp inside namespace Home.

struct HomeWindow::ShelfLook {
    QString key, name;
    QColor ground, raised, ink, muted, accent, rule;
    QString display, text, mono; ///< Font files in fonts/
    bool beam{};                 ///< Nocturne: horizontal electric beam on active selection
};

namespace {

constexpr double ShelfLeft = 40, ShelfRight = SheetW - 40, ShelfTop = 86, ShelfBottom = 626;
constexpr double SpineOpen = 560, SpineGap = 6, SpineMin = 34, SpineMax = 64;
constexpr double ShelfGlide = 0.075; // seconds: the open spine is most of the way there in a tenth
constexpr double PlateShare = 0.44;  // of an open spine: its cover
constexpr double SpinePlate = 28;    // over a real spine's picture: its difficulty mark on the ground
constexpr double FloorColumn = 168;  // the shelves' floors, at the right of the shelf
constexpr double FloorPitch = 38;
/// From one console of the list to the next: closer together where there are too many for the page.
double FloorStep(qsizetype consoles) {
    return std::min(FloorPitch, (ShelfBottom + 14 - ShelfTop - 10) / static_cast<double>(consoles + 1));
}
constexpr double FloorFirst = FloorPitch + 14; // the shelves' floors, under the settings' one
// The springs of the case stage and the cover flow, {damping, stiffness}: the popup's and
// Android's rail's ("marks that move" in shared/popup/popup.js).
constexpr double SpringQuick[2] = {0.78, 620}, SpringSlow[2] = {0.86, 260}, SpringSmooth[2] = {0.9, 420},
                 SpringPop[2] = {0.48, 650};

struct ShelfFace {
    QString family;
    int weight{400};
};

ShelfFace ShelfFaceOf(const QString& file) {
    static QHash<QString, ShelfFace> faces;
    auto found = faces.find(file);
    if (found == faces.end()) {
        ShelfFace face{QGuiApplication::font().family(), 400};
        QFile data(QStringLiteral(":/fonts/") + file);
        if (data.open(QIODevice::ReadOnly)) {
            const QByteArray bytes = data.readAll();
            const QStringList families = QFontDatabase::applicationFontFamilies(QFontDatabase::addApplicationFontFromData(bytes));
            const QRawFont raw(bytes, 12);
            if (!families.isEmpty()) {
                face.family = families.first();
            }
            if (raw.isValid()) {
                face.weight = raw.weight();
            }
        }
        found = faces.insert(file, face);
    }
    return *found;
}

/// A face at exactly this size, its letters set apart by a share of it.
QFont PlainFont(const QString& file, double px, double spacing = 0) {
    const ShelfFace face = ShelfFaceOf(file);
    QFont font(face.family);
    if (file.startsWith(QStringLiteral("ZenKakuGothicNew"))) {
        const ShelfFace latin = ShelfFaceOf(QStringLiteral("SpaceGrotesk-Medium.ttf"));
        if (!latin.family.isEmpty()) {
            font.setFamilies({latin.family, face.family});
        }
    }
    if (file.startsWith(QStringLiteral("ChakraPetch"))) {
        font.setFeature(QFont::Tag("tnum"), 1);
    }
    font.setWeight(static_cast<QFont::Weight>(face.weight));
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(px))));
    font.setHintingPreference(QFont::PreferNoHinting); // it is drawn at the window's scale
    font.setStyleStrategy(QFont::NoSubpixelAntialias); // turned on its side, a screen's colour fringes show
    if (spacing != 0) {
        font.setLetterSpacing(QFont::AbsoluteSpacing, px * spacing);
    }
    return font;
}

/// A face at a size on the sheet, as large as the chosen menu text size makes it (menu_text.h);
/// `scale` for what is drawn in the window's own pixels.
QFont ShelfFont(const QString& file, double px, double spacing = 0, double scale = 1) {
    return PlainFont(file, MenuText::Px(px) * scale, spacing);
}

void PaintCornerTicks(QPainter& p, const QRectF& box, const QColor& colour, double arm = 7.0) {
    const QRectF r = box.adjusted(-3.5, -3.5, 3.5, 3.5);
    p.save();
    p.setPen(QPen(colour, 1.0));
    // Top-left, top-right, bottom-left, bottom-right registration brackets.
    p.drawLine(QPointF(r.left(), r.top()), QPointF(r.left() + arm, r.top()));
    p.drawLine(QPointF(r.left(), r.top()), QPointF(r.left(), r.top() + arm));
    p.drawLine(QPointF(r.right(), r.top()), QPointF(r.right() - arm, r.top()));
    p.drawLine(QPointF(r.right(), r.top()), QPointF(r.right(), r.top() + arm));
    p.drawLine(QPointF(r.left(), r.bottom()), QPointF(r.left() + arm, r.bottom()));
    p.drawLine(QPointF(r.left(), r.bottom()), QPointF(r.left(), r.bottom() - arm));
    p.drawLine(QPointF(r.right(), r.bottom()), QPointF(r.right() - arm, r.bottom()));
    p.drawLine(QPointF(r.right(), r.bottom()), QPointF(r.right(), r.bottom() - arm));
    p.restore();
}

bool HasJapanese(const QString& text) {
    for (const QChar c : text) {
        if (c.unicode() >= 0x2E80) {
            return true;
        }
    }
    return false;
}

/// A title as the shelf says it: without what stands in brackets after it (a console's name, the
/// name in another language), which the spine's foot and the title itself already say.
QString ShelfName(const QString& title) {
    QString name = title.trimmed();
    // Also what a dump's file name adds after the title: "(Japan)", "(Rev 1)", "(1)", "[!]".
    static const QRegularExpression tail(QStringLiteral("\\s*(?:[（(][^（()）]*[)）]|\\[[^\\[\\]]*\\])\\s*$"));
    for (int i = 0; i < 6; ++i) {
        const QString shorter = QString(name).remove(tail).trimmed();
        if (shorter.isEmpty() || shorter == name) {
            break;
        }
        name = shorter;
    }
    // A file's name cannot hold a colon: "Title_ Subtitle" is "Title: Subtitle".
    name.replace(QStringLiteral("_ "), QStringLiteral(": "));
    return name;
}

/// The look's colours, as the pages' shared drawing takes them (`l` is a HomeWindow::ShelfLook).
ThemeColours ColoursOf(const auto& l) {
    ThemeColours theme;
    theme.ground = l.ground;
    theme.raised = l.raised;
    theme.ink = l.ink;
    theme.muted = l.muted;
    theme.accent = l.accent;
    theme.rule = l.rule;
    return theme;
}

/// A row's name while it is not in hand: fainter than the ink, and darker on a light page, where
/// a thin face loses more.
QColor RowInk(const auto& l) {
    return l.ground.lightness() > 140 ? Faded(l.ink, 0.78) : SoftInk(ColoursOf(l));
}

/// What small type beside a row is written in: the theme's muted colour, or nearer to the ink
/// where that would be hard to read.
QColor QuietInk(const auto& l) {
    for (double by = 0; by < 1; by += 0.05) {
        if (const QColor tint = Mix(l.muted, l.ink, by); Contrast(tint, l.ground) >= ReadableContrast) {
            return tint;
        }
    }
    return l.ink;
}

/// The hits of these parts of the pages (HomeWindow::Hit::kind).
constexpr int SearchHit = 40, ResetHit = 41;

/// Text in capitals as the pages set it, but for what must keep its own case: an address
/// ("ws://localhost:6677", "127.0.0.1:8794"), a path, a time ("1h 05m").
QString Capitals(const QString& text) {
    static const QRegularExpression own(QStringLiteral("://|^[\\w.-]+:\\d+$|[/\\\\]|^\\d+[hms]$"));
    QStringList words = text.split(QLatin1Char(' '));
    for (QString& word : words) {
        if (!own.match(word).hasMatch()) {
            word = word.toUpper();
        }
    }
    return words.join(QLatin1Char(' '));
}

/// Metadata from a title's record (../titles/<key>.json, bundled as :/titles). The display font
/// has no Japanese glyphs, so spines default to English titles to keep typography consistent.
/// Fields are empty when no title record matches.
struct TitleRecord {
    QString key, english, guide, tracker_title;
    qint64 jiten{};
    QString vndb;
    QHash<QString, QString> gametdb; ///< Its games on GameTDB, by console as ArtPlatform names it ("swi", "n3d")
    Home::Jiten::Figures figures;    ///< Its difficulty and words on Jiten ("jiten_figures"), for the badge
    QString japanese;                ///< Its own title ("title"), as the game is called in Japan
    QString summary;                 ///< A short description for the game page (titles/summaries, dev line only)
    QString summary_ja;              ///< The same in Japanese, Wikipedia's lead (titles/summaries-ja)
    bool jiten_shared{}; ///< Further decks belong to it: a collection
};

TitleRecord RecordOf(const QString& id) {
    static QHash<QString, TitleRecord> records;
    static bool read = false;
    if (!read) {
        read = true;
        const QDir folder(QStringLiteral(":/titles"));
        for (const QString& file : folder.entryList({QStringLiteral("*.json")}, QDir::Files)) {
            QFile data(folder.filePath(file));
            if (!data.open(QIODevice::ReadOnly)) {
                continue;
            }
            const QJsonObject record = QJsonDocument::fromJson(data.readAll()).object();
            TitleRecord found{QFileInfo(file).completeBaseName(), record.value(QStringLiteral("english")).toString(),
                              record.value(QStringLiteral("guide")).toString(), record.value(QStringLiteral("tracker_title")).toString(),
                              record.value(QStringLiteral("jiten")).toInteger(),
                              record.value(QStringLiteral("vndb")).isArray() ? record.value(QStringLiteral("vndb")).toArray().first().toString()
                                                                             : record.value(QStringLiteral("vndb")).toString(),
                              {}};
            found.figures = Home::Jiten::Of(record);
            found.jiten_shared = !record.value(QStringLiteral("jiten_also")).toArray().isEmpty();
            found.japanese = record.value(QStringLiteral("title")).toString();
#ifndef HOME_PUBLIC
            found.summary = JsonFile::Read(folder.filePath(QStringLiteral("summaries/%1.json").arg(found.key))).value(QStringLiteral("text")).toString();
#endif
            found.summary_ja = JsonFile::Read(folder.filePath(QStringLiteral("summaries-ja/%1.json").arg(found.key))).value(QStringLiteral("text")).toString();
            const QJsonObject gametdb = record.value(QStringLiteral("gametdb")).toObject();
            for (auto at = gametdb.begin(); at != gametdb.end(); ++at) {
                found.gametdb.insert(at.key(), at.value().toString());
            }
            for (const QJsonValue game : record.value(QStringLiteral("ids")).toArray()) {
                records.insert(game.toString().toUpper(), found);
            }
            // Read from lines (another program's, the clipboard), the title's ID is made from its key.
            records.insert(Lines::GameId(QString(), found.key), found);
        }
    }
    TitleRecord record = records.value(id.toUpper());
    if (!ReadingMode()) {
        record.figures = {}; // how hard it is to read
    }
    return record;
}

/// The key of the title record whose name (its own, or its English one) is exactly `name`; empty
/// when none is, or more than one.
QString RecordNamed(const QString& name) {
    if (name.isEmpty()) {
        return {}; // nothing typed is no title's name
    }
    QStringList keys;
    const QDir folder(QStringLiteral(":/titles"));
    for (const QString& file : folder.entryList({QStringLiteral("*.json")}, QDir::Files)) {
        QFile data(folder.filePath(file));
        if (!data.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QJsonObject record = QJsonDocument::fromJson(data.readAll()).object();
        if (record.value(QStringLiteral("title")).toString() == name || record.value(QStringLiteral("english")).toString() == name) {
            keys.append(QFileInfo(file).completeBaseName());
        }
    }
    return keys.size() == 1 ? keys.first() : QString();
}

/// A title's people for its stage: the first few of its names (titles/names/<key>.json), the
/// leads first, none that is a spoiler; and how many there are besides.
struct CastMember {
    QString name, romaji, role;
};

QList<CastMember> CastOf(const QString& key, int most, int* more) {
    static QHash<QString, QList<CastMember>> casts;
    if (!casts.contains(key)) {
        QList<CastMember> cast;
        QFile data(QStringLiteral(":/titles/names/%1.json").arg(key));
        if (!key.isEmpty() && data.open(QIODevice::ReadOnly)) {
            const auto rank = [](const QString& role) {
                return role == QStringLiteral("main") ? 0 : role == QStringLiteral("primary") ? 1 : role == QStringLiteral("side") ? 2 : 3;
            };
            for (const QJsonValue value : QJsonDocument::fromJson(data.readAll()).object().value(QStringLiteral("entries")).toArray()) {
                const QJsonObject entry = value.toObject();
                if (entry.value(QStringLiteral("kind")).toString() == QStringLiteral("person") && entry.value(QStringLiteral("spoiler")).toInt() == 0) {
                    cast.append({entry.value(QStringLiteral("name")).toString(), entry.value(QStringLiteral("romaji")).toString(),
                                 entry.value(QStringLiteral("role")).toString()});
                }
            }
            std::stable_sort(cast.begin(), cast.end(), [&](const CastMember& a, const CastMember& b) { return rank(a.role) < rank(b.role); });
        }
        casts.insert(key, cast);
    }
    const QList<CastMember>& cast = casts[key];
    *more = std::max<int>(0, cast.size() - most);
    return cast.mid(0, most);
}

/// Maps a game ID to its console as VNDB names it (tools/titles.py's spine_platform), for box art
/// lookups. Box and spine art are matched strictly per console so multi-console titles never
/// display another platform's artwork.
QString ArtPlatform(const QString& game_id) {
    const std::string console = ::Library::ConsoleOfId(game_id.toStdString());
    static const std::pair<const char*, const char*> other[] = {{"psvita", "psv"}, {"3ds", "n3d"}, {"switch", "swi"}, {"dc", "drc"}, {"saturn", "sat"}, {"pc98", "p98"}};
    for (const auto& [key, name] : other) {
        if (console == key) {
            return QString::fromLatin1(name);
        }
    }
    return QString::fromStdString(console);
}

QString EnglishTitle(const QString& id) {
    return RecordOf(id).english;
}

/// Settings › Library › Game titles (`library/titles`: "english", the default, or "japanese").
bool japanese_titles = false;
bool JapaneseTitles() {
    return japanese_titles;
}
void SetJapaneseTitles(bool on) {
    japanese_titles = on;
}

/// A game's names, or what is typed to find one, in the form they are compared in: full-width and
/// half-width alike, capitals and small letters, katakana and hiragana.
QString GameWords(const QString& text) {
    return ReaderApp::JapaneseText::KatakanaToHiragana(text.normalized(QString::NormalizationForm_KC)).toCaseFolded();
}

/// Resolves the display title for a game on the shelf. By default prefers the English title from
/// the title record, falling back to a parenthesized Latin title or the stripped game title. When
/// Settings › Library › Game titles is set to Japanese, prefers the title record's Japanese title
/// or the game's native Japanese title before falling back as above.
QString ShelfTitleOf(const QString& id, const QString& title) {
    if (japanese_titles) {
        if (const QString japanese = RecordOf(id).japanese; !japanese.isEmpty()) {
            return japanese;
        }
        if (HasJapanese(title)) {
            return ShelfName(title);
        }
    }
    const QString english = EnglishTitle(id);
    if (!english.isEmpty()) {
        return english;
    }
    static const QRegularExpression tail(QStringLiteral("[（(]([^（()）]+)[)）]\\s*$"));
    const QRegularExpressionMatch found = tail.match(title);
    if (HasJapanese(title) && found.hasMatch() && !HasJapanese(found.captured(1)) && found.captured(1).size() > 6) {
        return found.captured(1).trimmed();
    }
    return ShelfName(title);
}

/// The game page's summary, as Settings › Library › Game titles has it: the Japanese one where
/// Japanese comes first and there is one, with the credit its licence asks for; else the English.
struct ShownSummary {
    QString text, credit;
};
ShownSummary SummaryOf(const TitleRecord& record) {
    if (japanese_titles && !record.summary_ja.isEmpty()) {
        return {record.summary_ja, QStringLiteral("WIKIPEDIA · CC BY-SA 4.0")};
    }
    return {record.summary, {}};
}

/// Latin letters and figures, which lie on their side as a run in a line set downwards.
bool IsLatin(QChar c) {
    return c.unicode() > 0x20 && c.unicode() < 0x250;
}

/// Marks that lie on their side in a line set downwards.
bool LiesDown(QChar c) {
    static const QString marks = QStringLiteral("ー〜～−-—–…‥()（）「」『』【】〈〉《》[]:：;；=＝~");
    return marks.contains(c);
}

double Advance(const QFont& font, const QString& text) {
    return QFontMetricsF(font).horizontalAdvance(text);
}

/// How strong the glow of what is selected is. It says where the selection is, so it stands still.
constexpr double HaloLevel = 0.82, BeamLevel = 0.78;

/// The selected text, with a glow round its edges.
double PutHalo(QPainter& p, const QFont& font, double x, double baseline, const QString& text, const QColor& ink,
               const QColor& glow, double /*phase*/, bool light_ground, int align = 0) {
    const double width = Advance(font, text);
    const double left = align == 1 ? x - width : align == 2 ? x - width / 2 : x;
    if (!InClip(p, LineArea(font, left, baseline, width))) {
        return width;
    }
    p.setFont(font);
    static constexpr double Ring[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {0.7, 0.7}, {-0.7, 0.7}, {0.7, -0.7}, {-0.7, -0.7}};
    const double outer_a = (light_ground ? 0.08 : 0.14) * HaloLevel;
    const double inner_a = (light_ground ? 0.14 : 0.26) * HaloLevel;
    p.setPen(Faded(glow, outer_a));
    for (const auto& off : Ring) {
        p.drawText(QPointF(left + off[0] * 4.2, baseline + off[1] * 4.2), text);
    }
    p.setPen(Faded(glow, inner_a));
    for (const auto& off : Ring) {
        p.drawText(QPointF(left + off[0] * 1.9, baseline + off[1] * 1.9), text);
    }
    p.setPen(ink);
    p.drawText(QPointF(left, baseline), text);
    return width;
}

/// A dot with PutHalo's two rings of glow round it.
void HaloDot(QPainter& p, const QPointF& at, double radius, const QColor& colour, double /*phase*/, bool light_ground) {
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(Faded(colour, (light_ground ? 0.08 : 0.14) * HaloLevel));
    p.drawEllipse(at, radius + 4.2, radius + 4.2);
    p.setBrush(Faded(colour, (light_ground ? 0.14 : 0.26) * HaloLevel));
    p.drawEllipse(at, radius + 1.9, radius + 1.9);
    p.setBrush(colour);
    p.drawEllipse(at, radius, radius);
    p.restore();
}

/// A level hairline with the same glow.
void HaloRule(QPainter& p, double left, double right, double y, const QColor& colour, double /*phase*/, bool light_ground) {
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(Faded(colour, (light_ground ? 0.08 : 0.14) * HaloLevel));
    p.drawRoundedRect(QRectF(left - 4.2, y - 4.2, right - left + 8.4, 9.4), 4.7, 4.7);
    p.setBrush(Faded(colour, (light_ground ? 0.14 : 0.26) * HaloLevel));
    p.drawRoundedRect(QRectF(left - 1.9, y - 1.9, right - left + 3.8, 4.8), 2.4, 2.4);
    p.restore();
    p.fillRect(QRectF(left, y, right - left, 1), colour);
}

/// Nocturne's level line of light through the selected row. It stands still, as PutHalo does.
void PaintBeam(QPainter& p, double left, double right, double cy, const QColor& ink, const QColor& glow, double /*phase*/) {
    QLinearGradient core(left, cy, right, cy);
    core.setColorAt(0.0, Faded(glow, 0.0));
    core.setColorAt(0.10, Faded(glow, 0.55 * BeamLevel));
    core.setColorAt(0.36, Faded(ink, 0.94 * BeamLevel));
    core.setColorAt(0.72, Faded(glow, 0.80 * BeamLevel));
    core.setColorAt(1.0, Faded(glow, 0.0));
    QLinearGradient halo(left, cy, right, cy);
    halo.setColorAt(0.0, Faded(glow, 0.0));
    halo.setColorAt(0.18, Faded(glow, 0.22 * BeamLevel));
    halo.setColorAt(0.68, Faded(glow, 0.16 * BeamLevel));
    halo.setColorAt(1.0, Faded(glow, 0.0));
    p.fillRect(QRectF(left, cy - 6.0, right - left, 12.0), halo);
    p.fillRect(QRectF(left, cy - 0.85, right - left, 1.7), core);
}

inline double DotHash(int ix, int iy) {
    const double n = std::sin(ix * 127.1 + iy * 311.7) * 43758.5453123;
    return n - std::floor(n);
}

inline double DotNoise(double x, double y) {
    const int ix = static_cast<int>(std::floor(x));
    const int iy = static_cast<int>(std::floor(y));
    const double fx = x - ix, fy = y - iy;
    const double ux = fx * fx * (3.0 - 2.0 * fx);
    const double uy = fy * fy * (3.0 - 2.0 * fy);
    const double a = DotHash(ix, iy), b = DotHash(ix + 1, iy);
    const double c = DotHash(ix, iy + 1), d = DotHash(ix + 1, iy + 1);
    return a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy;
}

inline double DotFbm(double x, double y) {
    return DotNoise(x, y) * 0.58 + DotNoise(x * 2.13 + 7.4, y * 2.13 - 3.1) * 0.30 +
           DotNoise(x * 4.31 - 2.9, y * 4.31 + 11.2) * 0.12;
}

QString ShortCount(qint64 n) {
    if (n >= 1000000) {
        return QStringLiteral("%1M").arg(n / 1000000.0, 0, 'f', n >= 10000000 ? 1 : 2);
    }
    if (n >= 1000) {
        return n % 1000 == 0 ? QStringLiteral("%1K").arg(n / 1000) : QStringLiteral("%1K").arg(n / 1000.0, 0, 'f', 1);
    }
    return QString::number(n);
}

QString ShortHours(qint64 ms) {
    const double h = ms / 3600000.0;
    if (h >= 100.0) {
        return QStringLiteral("%1H").arg(std::lround(h));
    }
    return QStringLiteral("%1H").arg(h, 0, 'f', 1);
}

/// The letters on a key filled with the accent: white, or the page's ground where the accent is
/// nearly white itself (Mono).
QColor KeyInk(const QColor& accent, const QColor& ground) {
    return PopupCustom::Contrast(Qt::white, accent) < 2 ? ground : QColor(Qt::white);
}

/// What the key that plays a game says.
QString PlayWord(qint64 read) {
    return !ReadingMode() ? QStringLiteral("PLAY") : read > 0 ? QStringLiteral("CONTINUE") : QStringLiteral("START");
}

/// What stands before the last day of a game.
QString LastWord() {
    return ReadingMode() ? QStringLiteral("LAST READ  ") : QStringLiteral("LAST PLAYED  ");
}

/// Draws how a game is read (HomeWindow::HowRead): Furoshiki's mark (its icon's ふ) for one of
/// its scripts, a hook for another program's text hook, spectacles for OCR, a struck-through page
/// for neither, in `mark`; then, when `words` is true, what it is in `muted` ("FUROSHIKI SCRIPT",
/// "TEXT HOOK", "OCR", "NO SCRIPT", or `said`). `x` is the
/// left edge, or the horizontal center when `centred` is true (on narrow closed spines). Returns
/// the right edge of what was drawn.
double PutReadBy(QPainter& p, const QFont& font, double x, double baseline, HomeWindow::ReadBy way, const QColor& mark, const QColor& muted,
                 bool words = true, double room = 1e9, bool centred = false, const QString& said = {}) {
    if (!ReadingMode()) {
        return x;
    }
    const double cap = QFontMetricsF(font).capHeight();
    const double tall = cap + 4;
    const double wide = way == HomeWindow::ReadBy::Ocr      ? std::round(tall * 1.55)
                        : way == HomeWindow::ReadBy::Script ? std::round(tall * 1.05)
                        : way == HomeWindow::ReadBy::Hook   ? std::round(tall * 0.8)
                                                            : std::round(tall * 0.78);
    const double left = centred ? x - wide / 2 : x, top = baseline - cap - 2;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QPen pen(mark, 1.25);
    p.setBrush(Qt::NoBrush);
    if (way == HomeWindow::ReadBy::Script) {
        // Furoshiki's ふ, its icon's four shards (icon/furoshiki.svg, a 512 square): one of its
        // own scripts reads the game.
        static const QList<QList<QPointF>> shards{
            {{170, 72}, {316, 96}, {330, 150}, {184, 126}},
            {{204, 174}, {272, 174}, {366, 272}, {366, 322}, {264, 434}, {176, 434}, {292, 314}, {292, 284}},
            {{104, 282}, {168, 282}, {124, 412}, {60, 412}},
            {{378, 252}, {438, 252}, {458, 384}, {398, 384}},
        };
        // The drawing spans 60..458 across and 72..434 down: fitted to the mark's box.
        const double scale = std::min(wide / 398.0, tall / 362.0) * 1.08;
        const double ox = left + (wide - 398.0 * scale) / 2 - 60.0 * scale, oy = top + (tall - 362.0 * scale) / 2 - 72.0 * scale;
        p.setPen(Qt::NoPen);
        p.setBrush(mark);
        for (const QList<QPointF>& shard : shards) {
            QPolygonF polygon;
            for (const QPointF& point : shard) {
                polygon << QPointF(ox + point.x() * scale, oy + point.y() * scale);
            }
            p.drawPolygon(polygon);
        }
        p.setBrush(Qt::NoBrush);
    } else if (way == HomeWindow::ReadBy::Hook) {
        // A fish hook: another program's text hook reads the game.
        pen.setWidthF(1.4);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        p.setPen(pen);
        QPainterPath hook;
        hook.moveTo(left + wide * 0.62, top);
        hook.lineTo(left + wide * 0.62, top + tall * 0.6);
        hook.arcTo(QRectF(left + wide * 0.1, top + tall * 0.34, wide * 0.52, tall * 0.62), 0, -180);
        hook.lineTo(left + wide * 0.1, top + tall * 0.5);
        hook.lineTo(left - wide * 0.05, top + tall * 0.63);
        p.drawPath(hook);
    } else if (way == HomeWindow::ReadBy::Ocr) {
        // Spectacles: the picture is read.
        pen.setWidthF(1.3);
        pen.setCapStyle(Qt::RoundCap);
        p.setPen(pen);
        const double r = wide * 0.16, cy = top + tall * 0.62;
        p.drawEllipse(QPointF(left + wide * 0.27, cy), r, r);
        p.drawEllipse(QPointF(left + wide * 0.73, cy), r, r);
        p.drawLine(QPointF(left + wide * 0.27 + r, cy), QPointF(left + wide * 0.73 - r, cy));
        p.drawLine(QPointF(left + wide * 0.27 - r, cy), QPointF(left + wide * 0.04, top + tall * 0.2));
        p.drawLine(QPointF(left + wide * 0.73 + r, cy), QPointF(left + wide * 0.96, top + tall * 0.2));
    } else {
        // A page struck through: nothing reads it.
        const double fold = tall * 0.34;
        pen.setJoinStyle(Qt::MiterJoin);
        pen.setCapStyle(Qt::FlatCap);
        p.setPen(pen);
        QPainterPath page;
        page.moveTo(left, top);
        page.lineTo(left + wide - fold, top);
        page.lineTo(left + wide, top + fold);
        page.lineTo(left + wide, top + tall);
        page.lineTo(left, top + tall);
        page.closeSubpath();
        page.moveTo(left + wide - fold, top);
        page.lineTo(left + wide - fold, top + fold);
        page.lineTo(left + wide, top + fold);
        p.drawPath(page);
        pen.setWidthF(1.5);
        p.setPen(pen);
        p.drawLine(QPointF(left - 2.5, top + tall + 1.5), QPointF(left + wide + 2.5, top - 1.5));
    }
    p.restore();
    const double ends = left + wide + (way == HomeWindow::ReadBy::None ? 2.5 : 0);
    if (!words || centred) {
        return ends;
    }
    const QString text = !said.isEmpty()                         ? said
                         : way == HomeWindow::ReadBy::Script ? QStringLiteral("FUROSHIKI SCRIPT")
                         : way == HomeWindow::ReadBy::Hook   ? QStringLiteral("TEXT HOOK")
                         : way == HomeWindow::ReadBy::Ocr    ? QStringLiteral("OCR")
                                                             : QStringLiteral("NO SCRIPT");
    const double at = left + wide + 8;
    return at + Put(p, font, at, baseline, Paint::Fit(text, font, room - (at - x)), muted);
}

/// Draws the mark of a game quit with its place kept (HomeWindow::ResumeSaved): a bookmark's
/// ribbon in `mark`, as tall as PutReadBy's marks in the same font. `x` is the left edge, or the
/// horizontal center when `centred` is true. Returns the right edge.
double PutResumeMark(QPainter& p, const QFont& font, double x, double baseline, const QColor& mark, bool centred = false) {
    const double cap = QFontMetricsF(font).capHeight();
    const double tall = cap + 4;
    const double wide = std::round(tall * 0.62);
    const double left = centred ? x - wide / 2 : x, top = baseline - cap - 2;
    QPolygonF ribbon;
    ribbon << QPointF(left, top) << QPointF(left + wide, top) << QPointF(left + wide, top + tall)
           << QPointF(left + wide / 2, top + tall * 0.7) << QPointF(left, top + tall);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(mark);
    p.drawPolygon(ribbon);
    p.restore();
    return left + wide;
}

/// A game page's line for a game quit with its place kept: the ribbon, then when it was quit.
/// Returns the right edge.
double PutResumeLine(QPainter& p, const QFont& font, double x, double baseline, qint64 saved, const QColor& mark, const QColor& muted,
                     double room = 1e9) {
    const double at = PutResumeMark(p, font, x, baseline, mark) + 8;
    const QDateTime when = QDateTime::fromMSecsSinceEpoch(saved);
    const QString text = QStringLiteral("RESUMES WHERE YOU LEFT OFF  ") +
                         (when.date() == QDate::currentDate() ? when.toString(QStringLiteral("'TODAY' HH:mm"))
                                                              : when.toString(QStringLiteral("yyyy/MM/dd HH:mm")));
    return at + Put(p, font, at, baseline, Paint::Fit(text, font, room - (at - x)), muted);
}

/// A title's Jiten badge (docs/titles.md, "jiten"): its difficulty as Jiten's site names it, on its
/// band's colour, then its words in `muted`; "NOT ON JITEN" for a title looked for there by hand and
/// not found; nothing for a title no record names or not yet looked for. Returns where it ends.
double PutJiten(QPainter& p, const QFont& font, double x, double baseline, const Home::Jiten::Figures& figures, const QColor& muted,
                double room = 1e9) {
    if (!figures.Known()) {
        return figures.none ? x + Put(p, font, x, baseline, Paint::Fit(QStringLiteral("NOT ON JITEN"), font, room), muted) : x;
    }
    const QFontMetricsF metrics(font);
    const QString badge = Home::Jiten::BadgeText(figures.difficulty).toUpper();
    const double cap = metrics.capHeight();
    const QRectF pill(x, baseline - cap - 4, Advance(font, badge) + 12, cap + 8);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(Home::Jiten::BandColour(figures.difficulty));
    p.drawRoundedRect(pill, 2.5, 2.5);
    p.restore();
    Put(p, font, x + 6, baseline, badge, QColor(0x002b36));
    const double words_at = pill.right() + 9;
    if (words_at >= x + room) {
        return pill.right();
    }
    return words_at + Put(p, font, words_at, baseline,
                          Paint::Fit(Home::Jiten::WordsText(figures.words).toUpper(), font, x + room - words_at), muted);
}

/// Visual style for generated fallback spines matching each console's Japanese retail spine
/// layout when no real spine image is available. Uses only colors, bands, and plain typography
/// (no console maker logos, wordmarks, or rating board marks).
struct SpineStyle {
    double shape;          ///< Width to height, as the real case's spine
    QColor body, ink;      ///< The spine, and the title on it
    QColor band, band_ink; ///< The band at its head with the console's name in plain type
    double band_share;     ///< How much of the height the band takes (0: none)
    const char* name;      ///< Said in the band, or at the head where there is none
    QColor rule;           ///< Signature accent divider under the head band (alpha 0: none)
    QColor foot;           ///< A band at its foot (alpha 0: none), for the serial
    QColor foot_ink;
    bool serial;           ///< The game's ID at the foot, as the real ones print it
};

const SpineStyle* SpineStyleOf(const QString& platform) {
    static const QHash<QString, SpineStyle> styles = [] {
        QHash<QString, SpineStyle> all;
        for (const ::Library::SpineStyle& one : ::Library::SpineStyles) {
            const auto colour = [](std::uint32_t argb) { return QColor::fromRgba(argb); };
            all.insert(QString::fromUtf8(one.platform.data(), static_cast<qsizetype>(one.platform.size())),
                       {one.shape, colour(one.body), colour(one.ink), colour(one.band), colour(one.band_ink), one.band_share, one.name,
                        colour(one.rule), colour(one.foot), colour(one.foot_ink), one.serial});
        }
        return all;
    }();
    const auto found = styles.constFind(platform);
    return found == styles.constEnd() ? nullptr : &*found;
}

/// Generates a 1000px-tall fallback spine matching the console's retail look (top band, vertical
/// title, and optional serial at the foot), rather than tinting from the cover art.
QImage MadeSpine(const SpineStyle& style, const QString& title, const QString& serial, const QString& core = {}) {
    const int height = 1000;
    const int width = std::max(40, static_cast<int>(std::lround(height * style.shape)));
    QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
    image.fill(style.body);
    QPainter p(&image);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    double top = 0;
    // The console's name, lying down along the band, in Michroma (matching Android Iteration A).
    const double band = height * style.band_share;
    if (band > 0) {
        p.fillRect(QRectF(0, 0, width, band), style.band);
        p.save();
        p.translate(width / 2.0, band / 2.0);
        p.rotate(90);
        double name_size = width * 0.38;
        while (name_size > width * 0.16 && Advance(PlainFont(QStringLiteral("Michroma-Regular.ttf"), name_size), QLatin1String(style.name)) > band - 16) {
            name_size *= 0.93;
        }
        p.setFont(PlainFont(QStringLiteral("Michroma-Regular.ttf"), name_size));
        p.setPen(style.band_ink);
        p.drawText(QRectF(-band / 2 + 6, -width / 2.0, band - 12, width), Qt::AlignCenter, QLatin1String(style.name));
        p.restore();
        top = band;
        if (style.rule.alpha() > 0) {
            const double rule_h = 8.0;
            p.fillRect(QRectF(0, band, width, rule_h), style.rule);
            top += rule_h;
        }
    } else {
        // No band: the console's name small at the head, in the title's colour.
        p.save();
        p.translate(width / 2.0, 22);
        p.rotate(90);
        p.setFont(PlainFont(QStringLiteral("Michroma-Regular.ttf"), width * 0.28));
        p.setPen(style.ink);
        p.drawText(QPointF(0, width * 0.11), QLatin1String(style.name));
        p.restore();
        top = 22 + Advance(PlainFont(QStringLiteral("Michroma-Regular.ttf"), width * 0.28), QLatin1String(style.name));
    }
    // The foot: the serial, as on the real ones; for a PC game what plays it ("XSYSTEM4",
    // "XSYSTEM4 · RANCE X", "STANDALONE"), lying down, one line a part.
    double foot = style.serial ? height * 0.12 : height * 0.05;
    if (!core.isEmpty()) {
        QStringList parts = core.split(QStringLiteral(" · "));
        if (parts.size() == 1 && core.contains(QLatin1Char(' '))) {
            parts = core.split(QLatin1Char(' '));
        }
        QFont face = PlainFont(QStringLiteral("Michroma-Regular.ttf"), width * 0.2);
        double longest = 0;
        for (const QString& part : parts) {
            longest = std::max(longest, Advance(face, part));
        }
        const double most = height * 0.22;
        if (longest > most) {
            face = PlainFont(QStringLiteral("Michroma-Regular.ttf"), width * 0.2 * most / longest);
            longest = most;
        }
        foot = longest + width * 0.5;
        p.save();
        p.translate(width / 2.0, height - foot / 2.0);
        p.rotate(90);
        p.setFont(face);
        p.setPen(style.foot_ink);
        const double line = QFontMetricsF(face).height();
        p.drawText(QRectF(-foot / 2.0, -line * parts.size() / 2.0, foot, line * parts.size()), Qt::AlignCenter, parts.join(QLatin1Char('\n')));
        p.restore();
    }
    if (style.foot.alpha() > 0) {
        p.fillRect(QRectF(0, height - foot, width, foot), style.foot);
    }
    if (style.serial && !serial.isEmpty()) {
        // At its hyphen ("SLPM" over "66302"), else a long one in two (a Vita's "PCSG" over "00488",
        // a 3DS title ID eight figures over eight), as large as the widest line lets it be.
        const QString id = serial.toUpper();
        QStringList lines;
        int letters = 0;
        while (letters < id.size() && id[letters].isLetter()) {
            ++letters;
        }
        if (id.contains(QLatin1Char('-'))) {
            lines = id.split(QLatin1Char('-'));
        } else if (letters >= 2 && letters <= 5 && id.size() > letters) {
            lines = {id.left(letters), id.mid(letters)};
        } else if (id.size() > 8) {
            lines = {id.left(id.size() / 2), id.mid(id.size() / 2)};
        } else {
            lines = {id};
        }
        double size = width * 0.2;
        QFont mono = PlainFont(QStringLiteral("ChakraPetch-Medium.ttf"), size);
        double widest = 0;
        for (const QString& line : lines) {
            widest = std::max(widest, Advance(mono, line));
        }
        if (widest > width * 0.9) {
            mono = PlainFont(QStringLiteral("ChakraPetch-Medium.ttf"), size * width * 0.9 / widest);
        }
        p.setFont(mono);
        p.setPen(style.foot_ink);
        p.drawText(QRectF(0, height - foot, width, foot), Qt::AlignCenter, lines.join(QLatin1Char('\n')));
    }
    // The title, from just under the head to just over the foot, as large as it will fit.
    const double from = top + width * 0.5, until = height - foot - width * 0.4;
    const double room = until - from;
    const bool japanese = HasJapanese(title);
    double size = width * (japanese ? 0.62 : 0.5);
    QFont face = PlainFont(QStringLiteral("ZenKakuGothicNew-Bold.ttf"), size);
    // Each character a cell going down, a run of Latin letters lying on its side.
    const auto measure = [&](const QFont& f) {
        const double cell = QFontMetricsF(f).height() * 0.92;
        double length = 0;
        for (int c = 0; c < title.size(); ++c) {
            if (title[c].isSpace()) {
                length += cell * 0.4;
                continue;
            }
            int run = 0;
            while (c + run < title.size() && IsLatin(title[c + run])) {
                ++run;
            }
            if (run > 2 || (!japanese && run > 0)) {
                length += Advance(f, title.mid(c, run)) + cell * 0.15;
                c += run - 1;
            } else {
                length += cell;
            }
        }
        return length;
    };
    while (size > width * 0.24 && measure(face) > room) {
        size *= 0.94;
        face = PlainFont(QStringLiteral("ZenKakuGothicNew-Bold.ttf"), size);
    }
    p.save();
    p.setClipRect(QRectF(0, from, width, std::max(0.0, room)));
    p.setFont(face);
    p.setPen(style.ink);
    const double cell = QFontMetricsF(face).height() * 0.92;
    double y = from;
    for (int c = 0; c < title.size() && y < until; ++c) {
        const QChar ch = title[c];
        if (ch.isSpace()) {
            y += cell * 0.4;
            continue;
        }
        int run = 0;
        while (c + run < title.size() && IsLatin(title[c + run])) {
            ++run;
        }
        if (run > 2 || (!japanese && run > 0)) {
            const QString word = title.mid(c, run);
            p.save();
            p.translate(width / 2.0, y);
            p.rotate(90);
            p.drawText(QPointF(0, QFontMetricsF(face).ascent() / 2 - QFontMetricsF(face).descent() / 2), word);
            p.restore();
            y += Advance(face, word) + cell * 0.15;
            c += run - 1;
            continue;
        }
        const QRectF at(0, y, width, cell);
        if (LiesDown(ch)) {
            p.save();
            p.translate(at.center());
            p.rotate(90);
            p.drawText(QRectF(-cell / 2, -width / 2.0, cell, width), Qt::AlignCenter, QString(ch));
            p.restore();
        } else {
            p.drawText(at, Qt::AlignCenter, QString(ch));
        }
        y += cell;
    }
    p.restore();
    // Subtle 3D case bevel: light highlight on the left edge, darker shadow on the right.
    p.fillRect(QRectF(0, 0, 2.0, height), QColor(255, 255, 255, 56));
    p.fillRect(QRectF(width - 2.0, 0, 2.0, height), QColor(0, 0, 0, 88));
    return image;
}

/// The art code of a console as the library names it (a title read from lines has no ID that says).
QString PlatformOfSystem(const QString& system) {
    static const QHash<QString, QString> known{{QStringLiteral("PC"), QStringLiteral("pc")},
                                               {QStringLiteral("System 4"), QStringLiteral("pc")},
                                               {QStringLiteral("BGI"), QStringLiteral("pc")},
                                               {QStringLiteral("Nintendo Switch"), QStringLiteral("swi")},
                                               {QStringLiteral("Nintendo 3DS"), QStringLiteral("n3d")},
                                               {QStringLiteral("Nintendo DS"), QStringLiteral("nds")},
                                               {QStringLiteral("PlayStation"), QStringLiteral("ps1")},
                                               {QStringLiteral("PlayStation 2"), QStringLiteral("ps2")},
                                               {QStringLiteral("PlayStation 3"), QStringLiteral("ps3")},
                                               {QStringLiteral("PlayStation Portable"), QStringLiteral("psp")},
                                               {QStringLiteral("PlayStation Vita"), QStringLiteral("psv")},
                                               {QStringLiteral("Dreamcast"), QStringLiteral("drc")},
                                               {QStringLiteral("Sega Saturn"), QStringLiteral("sat")},
                                               {QStringLiteral("NEC PC-98"), QStringLiteral("p98")},
                                               {QStringLiteral("Nintendo Wii"), QStringLiteral("wii")},
                                               {QStringLiteral("Nintendo GameCube"), QStringLiteral("gc")},
                                               {QStringLiteral("Xbox"), QStringLiteral("xbox")},
                                               {QStringLiteral("Game Boy Advance"), QStringLiteral("gba")},
                                               {QStringLiteral("Mega Drive"), QStringLiteral("md")},
                                               {QStringLiteral("Famicom"), QStringLiteral("nes")},
                                               {QStringLiteral("PC Engine"), QStringLiteral("pce")},
                                               {QStringLiteral("Programs"), QStringLiteral("app")}};
    return known.value(system);
}

} // namespace

QString HomeWindow::TitleRecordKey(const QString& id) {
    return RecordOf(id).key;
}

QString HomeWindow::VndbOf(const QString& id) {
    return RecordOf(id).vndb;
}

QColor HomeWindow::ReadColour(ReadBy way) const {
    return way == ReadBy::None ? shelf_look->accent : way == ReadBy::Script ? shelf_look->ink : shelf_look->muted;
}

StripTheme HomeWindow::LookOfStrip() {
    if (!shelf_look) {
        ShelfLoad();
    }
    const ShelfLook& l = *shelf_look;
    return {{l.ground, l.raised, l.ink, l.muted, l.accent, l.rule}, ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 26), ShelfFont(l.mono, 11, 0.14)};
}

PageTheme HomeWindow::LookOfScreen() {
    if (!shelf_look) {
        ShelfLoad();
    }
    const ShelfLook l = *shelf_look;
    return {{l.ground, l.raised.isValid() && l.raised.alpha() > 0 ? l.raised : l.ground, l.ink, l.muted, l.accent,
            l.rule.isValid() && l.rule.alpha() > 0 ? l.rule : l.muted},
            [l](int face, double px, double spacing) { return ShelfFont(face == 0 ? l.display : face == 1 ? l.text : l.mono, px, spacing); }};
}

QString HomeWindow::AddLinesTitle(const QString& by, const QString& title) {
    const QString folder = SharedFolder();
    Lines::Sources sources = Lines::Load(folder);
    const QString id = Lines::Add(sources, title, by, RecordNamed(title.trimmed()));
    if (id.isEmpty() || !Lines::Save(folder, sources)) {
        sounds.Play(Sound::Refuse);
        Say(id.isEmpty() ? QStringLiteral("Enter a name and choose a texthooker or the clipboard first")
                         : QStringLiteral("Couldn't save the game. Check that Furoshiki's data folder can be written"));
        return {};
    }
    if (lines_changed) {
        lines_changed();
    } else {
        Lines::WriteApp(folder, sources, QCoreApplication::applicationFilePath(), nullptr);
    }
    sounds.Play(Sound::Select);
    ReloadKeepingChoice();
    Changed();
    Say(QStringLiteral("Added %1 to the library").arg(title.trimmed()));
    return id;
}

void HomeWindow::SetLinesAddress(const QString& address) {
    const QUrl url(address.trimmed());
    if (!url.isValid() || url.scheme() != QStringLiteral("ws") || url.host().isEmpty()) {
        sounds.Play(Sound::Refuse);
        Say(QStringLiteral("Enter a WebSocket address such as ws://localhost:6677"));
        return;
    }
    Lines::Sources sources = Lines::Load(SharedFolder());
    sources.address = url.toString();
    Lines::Save(SharedFolder(), sources);
    sounds.Play(Sound::Select);
    Changed();
}

QString HomeWindow::TrackerUrl() const {
    const QString said = qEnvironmentVariable("READER_HOME_TRACKER");
    QString url = said.isEmpty() ? QSettings().value(QStringLiteral("tracker/url")).toString() : said;
    if (url.isEmpty()) {
        // None set by hand: the one the paired save sync service names (services.h).
        url = Services::Of(QStringLiteral("tracker"));
    }
    while (url.endsWith(QLatin1Char('/'))) {
        url.chop(1);
    }
    return url;
}

void HomeWindow::SetTrackerUrl(const QString& url) {
    QSettings().setValue(QStringLiteral("tracker/url"), url);
    tracker_by_jiten.clear();
    tracker_by_title.clear();
    tracker_asked = 0;
    shelf_stale = true;
    TrackerAsk();
    update();
}

const HomeWindow::TrackerTitle* HomeWindow::TrackerOf(const QString& game_id) const {
    if (!ReadingMode()) {
        return nullptr;
    }
    const TitleRecord record = RecordOf(game_id);
    if (record.jiten != 0) {
        const auto found = tracker_by_jiten.constFind(record.jiten);
        if (found != tracker_by_jiten.constEnd()) {
            return &*found;
        }
    }
    if (!record.tracker_title.isEmpty()) {
        const auto found = tracker_by_title.constFind(record.tracker_title);
        if (found != tracker_by_title.constEnd()) {
            return &*found;
        }
    }
    return nullptr;
}

void HomeWindow::TrackerAsk() {
#ifdef HOME_TRACKER
    const QString url = TrackerUrl();
    if (url.isEmpty() || tracker_waiting || !ReadingMode()) {
        return;
    }
    if (tracker_net == nullptr) {
        tracker_net = new QNetworkAccessManager(this);
    }
    tracker_asked = clock.elapsed() + 1;
    tracker_waiting = true;
    QNetworkRequest request(QUrl(url + QStringLiteral("/api/media")));
    request.setTransferTimeout(15000);
    QNetworkReply* reply = static_cast<QNetworkAccessManager*>(tracker_net)->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        tracker_waiting = false;
        if (reply->error() != QNetworkReply::NoError) {
            qInfo("the study tracker did not answer: %s", qPrintable(reply->errorString()));
            return; // what it said before stands
        }
        const QJsonArray items = QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("items")).toArray();
        if (items.isEmpty()) {
            return;
        }
        tracker_by_jiten.clear();
        tracker_by_title.clear();
        for (const QJsonValue value : items) {
            const QJsonObject item = value.toObject();
            const QJsonObject jiten = item.value(QStringLiteral("jiten")).toObject();
            TrackerTitle title;
            title.read = item.value(QStringLiteral("characterProgress")).toInteger();
            title.total = item.value(QStringLiteral("characterCount")).toInteger();
            title.words = item.value(QStringLiteral("wordCount")).toInt();
            title.unique = item.value(QStringLiteral("uniqueWordCount")).toInt();
            title.speed = item.value(QStringLiteral("readingSpeed")).toInt();
            title.sessions = item.value(QStringLiteral("sessions")).toInt();
            title.rating = item.value(QStringLiteral("externalRating")).toInt();
            title.difficulty = item.value(QStringLiteral("difficulty")).toDouble();
            title.coverage = jiten.value(QStringLiteral("coverage")).toDouble();
            title.hours = item.value(QStringLiteral("immersionHours")).toDouble();
            title.last = item.value(QStringLiteral("lastLoggedOn")).toString();
            const qint64 deck = item.value(QStringLiteral("jitenDeckId")).toInteger();
            // A title the tracker has twice (an anime and its manga) is told apart by its deck.
            if (deck != 0) {
                tracker_by_jiten.insert(deck, title);
            }
            tracker_by_title.insert(item.value(QStringLiteral("originalTitle")).toString(), title);
        }
        shelf_stale = true; // what was read last may be another title now
        update();
    });
#endif
}

void HomeWindow::ShelfLoad() {
    // The themes there are, in their order; the one chosen last (Mono at first).
    QList<QPair<int, QString>> found;
    const QDir folder(QStringLiteral(":/shelf"));
    for (const QString& file : folder.entryList({QStringLiteral("*.json")}, QDir::Files)) {
        QFile data(folder.filePath(file));
        if (data.open(QIODevice::ReadOnly)) {
            found.append({QJsonDocument::fromJson(data.readAll()).object().value(QStringLiteral("order")).toInt(99),
                          QFileInfo(file).completeBaseName()});
        }
    }
    std::sort(found.begin(), found.end());
    shelf_themes.clear();
    for (const auto& theme : found) {
        shelf_themes.append(theme.second);
    }
    QSettings settings;
    // The setting was once a switch for the dots alone ("shelf/dots"), taken over where it is there.
    // A copy set up before new ones began without a background keeps the dots it has.
    const bool dots = settings.value(QStringLiteral("shelf/dots"), settings.contains(QStringLiteral("welcome/shown"))).toBool();
    SetBackground(settings.value(QStringLiteral("shelf/background"), dots ? QStringLiteral("dots") : QStringLiteral("off")).toString(), false);
    if (!settings.contains(QStringLiteral("shelf/background"))) {
        settings.setValue(QStringLiteral("shelf/background"), background);
    }
    show_stats_tab = settings.value(QStringLiteral("shelf/show_stats"), true).toBool();
    overlay_blur = settings.value(QStringLiteral("shelf/overlay_blur"), true).toBool();
    shelf_layout = std::clamp(settings.value(QStringLiteral("shelf/layout"), 3).toInt(), 0, 5);
    SetJapaneseTitles(settings.value(QStringLiteral("library/titles")).toString() == QStringLiteral("japanese"));
    all_games = settings.value(QStringLiteral("library/all_games"), true).toBool();
    missing_on = settings.value(QStringLiteral("library/missing_games"), false).toBool();
    find_folders = settings.value(QStringLiteral("library/find_folders"), true).toBool();
    dots_mode = static_cast<int>((QDateTime::currentMSecsSinceEpoch() ^ reinterpret_cast<quintptr>(this)) % 3);
    if (dots_mode < 0) {
        dots_mode = -dots_mode;
    }
    SetShelfTheme(settings.value(QStringLiteral("shelf/theme"), QStringLiteral("kon")).toString(), false);
    SortLoad();
    TrackerAsk();
}

QString HomeWindow::BackgroundShown() const {
    const bool plain = background == QStringLiteral("off") || background == QStringLiteral("dots");
    return plain || (shelf_look && shelf_look->key == QStringLiteral("paper")) ? background : QStringLiteral("off");
}

QList<QPair<QString, QString>> HomeWindow::Backgrounds() const {
    QList<QPair<QString, QString>> all{
        {QStringLiteral("off"), QStringLiteral("Off")},
        {QStringLiteral("dots"), QStringLiteral("Animated dots")},
    };
    if (!shelf_look || shelf_look->key != QStringLiteral("paper")) {
        return all;
    }
    all.append({QStringLiteral("tea"), QStringLiteral("Tea check (cycle)")});
    for (const Tea::Flavour& one : Tea::Flavours) {
        all.append({QString::fromLatin1(one.key), QString::fromLatin1(one.name)});
    }
    return all;
}

void HomeWindow::SetBackground(const QString& key, bool keep) {
    const QByteArray bytes = key.toLatin1();
    const bool known = key == QStringLiteral("off") || key == QStringLiteral("dots") ||
                       key == QStringLiteral("tea") || Tea::Find(bytes.constData()) != nullptr;
    background = known ? key : QStringLiteral("dots");
    dots_on = BackgroundShown() != QStringLiteral("off");
    if (keep) {
        QSettings().setValue(QStringLiteral("shelf/background"), background);
    }
    update();
}

/// The face of the consoles at the shelf's right: the menu text size, as far as every name fits.
QFont HomeWindow::FloorFont(const QString& file) const {
    const QFont font = ShelfFont(file, 10.5, 0.11);
    double widest = 0;
    for (const QString& system : ShelfSections()) {
        widest = std::max(widest, Advance(font, SystemLabel(library, system).toUpper()));
    }
    const double room = FloorColumn - 42;
    return widest <= room ? font : PlainFont(file, std::max(10.5, MenuText::Px(10.5) * room / widest * 0.98), 0.11);
}

void HomeWindow::SetMenuText(int size, bool keep) {
    MenuText::chosen = std::clamp(size, 0, static_cast<int>(MenuText::Sizes.size()) - 1);
    if (keep) {
        QSettings().setValue(QStringLiteral("look/menu_text"), MenuText::chosen);
    }
    Changed();
}

void HomeWindow::SetReducedMotion(bool on, bool keep) {
    ReaderUi::SetReducedMotion(on);
    if (keep) {
        QSettings().setValue(QStringLiteral("look/reduced_motion"), on);
    }
    Changed();
}

void HomeWindow::SetShelfTheme(const QString& key, bool keep) {
    const QString chosen = shelf_themes.contains(key) ? key : shelf_themes.value(0);
    auto look = std::make_shared<ShelfLook>();
    look->key = chosen;
    QJsonObject values;
    QFile data(QStringLiteral(":/shelf/%1.json").arg(chosen));
    if (data.open(QIODevice::ReadOnly)) {
        values = QJsonDocument::fromJson(data.readAll()).object();
    }
    const auto colour = [&](const char* name, const char* otherwise) {
        bool ok = false;
        const QColor read = ParseColour(values.value(QLatin1String(name)).toString(), &ok);
        return ok ? read : QColor(QLatin1String(otherwise));
    };
    look->name = values.value(QStringLiteral("name")).toString(chosen);
    look->ground = colour("ground", "#0a0a0a");
    look->raised = colour("raised", "#161616");
    look->ink = colour("ink", "#f2f2f0");
    look->muted = colour("muted", "#8c8c88");
    look->accent = colour("accent", "#f2f2f0");
    look->rule = colour("rule", "#444444");
    look->display = values.value(QStringLiteral("display")).toString(QStringLiteral("Michroma-Regular.ttf"));
    look->text = values.value(QStringLiteral("text")).toString(QStringLiteral("ZenKakuGothicNew-Bold.ttf"));
    look->mono = values.value(QStringLiteral("mono")).toString(QStringLiteral("ChakraPetch-Medium.ttf"));
    look->beam = values.value(QStringLiteral("beam")).toBool(false);
    shelf_look = look;
    dots_on = BackgroundShown() != QStringLiteral("off");
    // The popup takes the shelf's look unless one was chosen (its theme "auto", the default).
    ReaderApp::ReaderSettings::SetPopupThemeDefault(ReaderApp::ReaderSettings::PopupThemeOfShelf(chosen));
    // Upper-right in-game stats badge follows the active shelf theme (rounded, 80% opacity,
    // blurred) and renders numbers in Michroma to match the shelf and Android UI.
    ReaderUi::ReaderOverlay::SetSessionTheme({true, look->raised, look->ink, look->muted, look->accent, look->rule,
                                              ShelfFaceOf(QStringLiteral("Michroma-Regular.ttf")).family});
    if (keep) {
        QSettings().setValue(QStringLiteral("shelf/theme"), chosen);
    }
    update();
}

ChoicePicker::Colours HomeWindow::ShelfThemeColours(int win_w, int win_h) const {
    const ShelfLook& l = *shelf_look;
    ChoicePicker::Colours colours;
    colours.scale = std::clamp(std::min(win_w / 1280.0, win_h / 720.0), 0.75, 1.8);
    colours.card = l.raised;
    colours.card.setAlphaF(overlay_blur ? 0.80 : 1.0);
    colours.txt = l.ink;
    colours.sel = l.ink;
    colours.dim = l.muted;
    colours.accent = l.accent;
    colours.rule = l.rule;
    colours.blur = overlay_blur;
    colours.title = ShelfFont(l.display, 11, 0.14, colours.scale);
    colours.row = ShelfFont(l.text, 15, 0, colours.scale);
    return colours;
}

AskCard::Colours HomeWindow::AskColours(QWidget* over) {
    if (!shelf_look) {
        ShelfLoad();
    }
    const ShelfLook& l = *shelf_look;
    AskCard::Colours colours;
    colours.scale = std::min(over->width() / SheetW, over->height() / SheetH);
    colours.card = l.raised;
    colours.card.setAlphaF(1);
    colours.theme.ground = l.ground;
    colours.theme.raised = l.raised;
    colours.theme.ink = l.ink;
    colours.theme.muted = l.muted;
    colours.theme.accent = l.accent;
    colours.theme.rule = l.rule.isValid() && l.rule.alpha() > 0 ? l.rule : l.muted;
    colours.on_accent = OnAccent(colours.theme);
    colours.title = ShelfFont(l.text, 17, 0, colours.scale);
    colours.body = ShelfFont(l.text, 13.5, 0, colours.scale);
    colours.field_text = ShelfFont(l.text, 15, 0, colours.scale);
    colours.note = ShelfFont(l.text, 13, 0, colours.scale);
    colours.small = ShelfFont(l.mono, 10.5, 0.07, colours.scale);
    colours.button = ShelfFont(l.mono, 12, 0.07, colours.scale);
    if (over == this && shelf_pages) {
        // Over the page's rows, beside the sections.
        const QPointF from((width() - SheetW * colours.scale) / 2, (height() - SheetH * colours.scale) / 2);
        colours.centre = QRectF(from.x() + 440 * colours.scale, from.y(), (ShelfRight - 440) * colours.scale, SheetH * colours.scale);
    }
    return colours;
}

bool HomeWindow::ShelfShows(const Game& game) const {
    // Settings › Library › Show games: all, or only those a game script, a hook or OCR reads.
    return all_games || !ReadingMode() || HowRead(game) != ReadBy::None;
}

bool HomeWindow::IsMissing(const Game& game) {
    return game.path.startsWith(QStringLiteral("missing://"));
}

double HomeWindow::BoxAlpha(const Game& game, double lift) {
    return IsMissing(game) ? 0.34 + 0.18 * std::clamp(lift, 0.0, 1.0) : 1.0;
}

QString HomeWindow::KeyWord(const Game& game, qint64 read) {
    return IsMissing(game) ? QStringLiteral("GAME FOLDERS") : PlayWord(read);
}

const QList<Game>& HomeWindow::MissingGames() const {
    if (missing_games) {
        return *missing_games;
    }
    missing_games.emplace();
    if (!missing_on || !ReadingMode() || scripts == nullptr) {
        return *missing_games;
    }
    // What each console's games are listed under, for those this computer has a core for.
    const QString own = QStringLiteral("reader-home-");
    QHash<QString, QString> systems;
    if (cores != nullptr) {
        for (const CoreRow& row : cores->Cores()) {
            if (row.installed || row.listed) {
                systems.insert(row.console, IsPcEngine(row.console) ? PcEngineSystem(row.console) : row.system);
            }
        }
    }
    for (const PlayConsole& console : consoles) {
        if (!systems.contains(console.key)) {
            systems.insert(console.key, IsPcEngine(console.key) ? PcEngineSystem(console.key) : ConsoleFull(console.key, console.name));
        }
    }
    for (const App& app : library.apps) {
        const QString key = app.app.mid(own.size());
        if (app.app.startsWith(own) && !app.games.isEmpty() && systems.contains(key)) {
            systems.insert(key, app.games.first().system);
        }
    }
    const auto place = [](const QString& key) {
        // A PC game read from its window ("lines") is the game an engine's core would play.
        return IsPcEngine(key) || key == QStringLiteral("lines") ? std::string("pc") : key.toStdString();
    };
    std::vector<::Library::HeldGame> held;
    const auto hold = [&](const QString& id, const QString& key) {
        held.push_back({key.isEmpty() ? ::Library::ConsoleOfId(id.toStdString()) : place(key), id.toStdString(), RecordOf(id).key.toStdString()});
    };
    for (const Game& game : library.games) {
        hold(game.id, game.app.startsWith(own) ? game.app.mid(own.size()) : QString());
    }
    for (const RemovedGame& game : Removed(SharedFolder())) {
        hold(game.id, {});
    }
    QList<ScriptLibraryGame> listed;
    std::vector<::Library::PublishedGame> published;
    for (const ScriptLibraryGame& game : scripts->Published()) {
        if (systems.contains(game.console)) {
            listed.append(game);
            published.push_back({place(game.console), game.id.toStdString(), game.title.toStdString(), RecordOf(game.id).key.toStdString()});
        }
    }
    for (const std::size_t i : ::Library::MissingGames(published, held)) {
        const ScriptLibraryGame& one = listed[static_cast<qsizetype>(i)];
        Game game;
        game.app = own + one.console;
        game.system = systems.value(one.console);
        game.id = one.id;
        game.title = DiscRowTitle(one.title);
        game.path = QStringLiteral("missing://%1/%2").arg(one.console, one.id);
        missing_games->append(game);
    }
    return *missing_games;
}

void HomeWindow::ForgetMissing() {
    missing_games.reset();
    if (missing_on) {
        shelf_stale = true;
    }
}

QList<Game> HomeWindow::ShelfGames(const QString& system) const {
    QList<Game> games;
    for (const Game& game : GamesOf(system)) {
        if (ShelfShows(game)) {
            games.append(game);
        }
    }
    for (const Game& game : MissingGames()) {
        if (game.system == system) {
            games.append(game);
        }
    }
    return games;
}

int HomeWindow::ShelfOwned() {
    const QList<ShelfTitle>& titles = ShelfTitles();
    return static_cast<int>(std::count_if(titles.begin(), titles.end(), [](const ShelfTitle& title) { return !IsMissing(title.game); }));
}

QStringList HomeWindow::ShelfSections() const {
    // The consoles with a game shown: one whose games are all hidden has no section.
    if (frame_lists.on && frame_lists.sections) {
        return *frame_lists.sections;
    }
    QStringList sections;
    for (const QString& system : Systems()) {
        const QList<Game> games = GamesOf(system);
        if (std::any_of(games.begin(), games.end(), [this](const Game& game) { return ShelfShows(game); })) {
            sections.append(system);
        }
    }
    for (const Game& game : MissingGames()) {
        if (!sections.contains(game.system)) {
            sections.append(game.system);
        }
    }
    if (frame_lists.on) {
        frame_lists.sections = sections;
    }
    return sections;
}

const QList<HomeWindow::ShelfTitle>& HomeWindow::ShelfTitles() {
    if (!shelf_stale) {
        return shelf_titles;
    }
    shelf_stale = false;
    ForgetShapes();
    const QStringList systems = ShelfSections();
    shelf_section = std::clamp(shelf_section, 0, static_cast<int>(systems.size()));
    const QString kept = shelf_titles.isEmpty() ? shelf_kept.value(shelf_section) : shelf_titles.value(shelf_choice).game.path;
    shelf_titles.clear();
    for (int i = 0; i < systems.size(); ++i) {
        if (shelf_section != 0 && shelf_section != i + 1) {
            continue;
        }
        for (const Game& game : ShelfGames(systems[i])) {
            shelf_titles.append({game, systems[i]});
            if (!ReadingMode()) {
                // What was played here in place of what was read.
                Game& shown = shelf_titles.last().game;
                const qint64 last = LastPlayed(game.path);
                shown.chars = 0;
                shown.active_ms = PlayTime(game.path);
                shown.last_day = last > 0 ? QDateTime::fromMSecsSinceEpoch(last).date().toString(Qt::ISODate) : QString();
            }
        }
    }
    // In the order chosen (SortLine): each key in turn, the next only where the one before is
    // even; a title that has nothing for a key (never read, not in the study tracker) after those
    // that have, whichever way; and by name at the last.
    struct Facts {
        QString last, name, console;
        qint64 read{}, time{}, length{};
        double progress{-1};
    };
    QHash<QString, Facts> facts;
    for (const ShelfTitle& title : shelf_titles) {
        const Game& game = title.game;
        const TrackerTitle* tracked = TrackerOf(game.id);
        Facts f;
        f.last = tracked != nullptr ? std::max(tracked->last, game.last_day) : game.last_day;
        if (const qint64 last = ReadingMode() ? 0 : LastPlayed(game.path); last > 0) {
            f.last = QDateTime::fromMSecsSinceEpoch(last).toString(Qt::ISODateWithMs); // the order within a day too
        }
        f.name = ShelfTitleOf(game.id, game.title).toCaseFolded();
        f.console = SystemLabel(library, title.system).toCaseFolded();
        f.read = tracked != nullptr ? tracked->read : game.chars;
        f.time = tracked != nullptr && tracked->hours > 0 ? static_cast<qint64>(tracked->hours * 3.6e6) : game.active_ms;
        f.length = tracked != nullptr ? tracked->total : 0;
        f.progress = tracked != nullptr && tracked->total > 0 ? static_cast<double>(tracked->read) / tracked->total : -1;
        facts.insert(game.path + QLatin1Char('\n') + game.id, f);
    }
    const QList<ShelfSortKey> order = shelf_sort;
    const auto compare = [](const auto& a, const auto& b, bool a_has, bool b_has, bool down) {
        if (a_has != b_has) {
            return a_has ? -1 : 1;
        }
        if (!a_has || a == b) {
            return 0;
        }
        return (a < b) != down ? -1 : 1;
    };
    std::stable_sort(shelf_titles.begin(), shelf_titles.end(), [&](const ShelfTitle& x, const ShelfTitle& y) {
        if (IsMissing(x.game) != IsMissing(y.game)) {
            return IsMissing(y.game); // the library's own first, in any order
        }
        const Facts& a = facts[x.game.path + QLatin1Char('\n') + x.game.id];
        const Facts& b = facts[y.game.path + QLatin1Char('\n') + y.game.id];
        for (const ShelfSortKey& by : order) {
            int c = 0;
            switch (by.key) {
            case 0: c = compare(a.last, b.last, !a.last.isEmpty(), !b.last.isEmpty(), by.down); break;
            case 1: c = compare(a.name, b.name, true, true, by.down); break;
            case 2: c = compare(a.console, b.console, true, true, by.down); break;
            case 3: c = compare(a.read, b.read, a.read > 0, b.read > 0, by.down); break;
            case 4: c = compare(a.time, b.time, a.time > 0, b.time > 0, by.down); break;
            case 5: c = compare(a.progress, b.progress, a.progress >= 0, b.progress >= 0, by.down); break;
            case 6: c = compare(a.length, b.length, a.length > 0, b.length > 0, by.down); break;
            default: break;
            }
            if (c != 0) {
                return c < 0;
            }
        }
        return a.name < b.name;
    });
    shelf_choice = kept == QStringLiteral("\n+") ? static_cast<int>(shelf_titles.size()) : 0; // the spine that adds one
    for (int i = 0; i < shelf_titles.size(); ++i) {
        if (!kept.isEmpty() && shelf_titles[i].game.path == kept) {
            shelf_choice = i;
        }
    }
    // A title just added is the one in hand, once its file lists it.
    for (int i = 0; !shelf_want.isEmpty() && i < shelf_titles.size(); ++i) {
        if (shelf_titles[i].game.id.compare(shelf_want, Qt::CaseInsensitive) == 0 && !Lines::WayOf(shelf_titles[i].game.path).isEmpty()) {
            shelf_choice = i;
            shelf_want.clear();
        }
    }
    shelf_at = shelf_choice;
    return shelf_titles;
}

bool HomeWindow::StatsTab() const {
    return show_stats_tab && ReadingMode();
}

void HomeWindow::SearchGames(const QString& typed) {
    // Every name a game goes by: the shelf's, its file's, and its title record's two.
    struct Entry {
        QString path, label, words;
    };
    QList<Entry> all;
    for (const QString& system : ShelfSections()) {
        for (const Game& game : ShelfGames(system)) {
            const TitleRecord record = RecordOf(game.id);
            const QString shown = ShelfTitleOf(game.id, game.title);
            all.append({game.path, shown + QStringLiteral("  ·  ") + SystemLabel(library, system) + (IsMissing(game) ? QStringLiteral("  ·  Not in library") : QString()),
                        GameWords(QStringList{shown, game.title, record.english, record.japanese}.join(QLatin1Char('\n')))});
        }
    }
    const auto found = std::make_shared<QStringList>();
    OpenChoices(QStringLiteral("Search games"), {QString()}, -1, [this, found](int index) { GoToGame(found->value(index)); });
    if (picker == nullptr) {
        return;
    }
    picker->SetSearch(QStringLiteral("Game name"), [all, found](const QString& text) {
        // Each word typed somewhere in its names; a name that begins with what was typed first.
        QStringList labels[2], paths[2];
        const QString wanted = GameWords(text).trimmed();
        const QStringList words = wanted.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        for (const Entry& entry : all) {
            if (!words.isEmpty() && std::all_of(words.begin(), words.end(), [&](const QString& word) { return entry.words.contains(word); })) {
                const int after = entry.words.startsWith(wanted) || entry.words.contains(QLatin1Char('\n') + wanted) ? 0 : 1;
                labels[after].append(entry.label);
                paths[after].append(entry.path);
            }
        }
        *found = paths[0] + paths[1];
        return labels[0] + labels[1];
    });
    picker->Type(typed);
}

void HomeWindow::GoToGame(const QString& path) {
    const QStringList sections = ShelfSections();
    if (shelf_section != 0) {
        // On its console's shelf, unless every game is on the one shown.
        for (int i = 0; i < sections.size(); ++i) {
            const QList<Game> games = ShelfGames(sections[i]);
            if (std::any_of(games.begin(), games.end(), [&](const Game& game) { return game.path == path; })) {
                SetShelfSection(i + 1);
                break;
            }
        }
    }
    const QList<ShelfTitle>& titles = ShelfTitles();
    for (int i = 0; i < titles.size(); ++i) {
        if (titles[i].game.path == path) {
            if (shelf_layout == 3) {
                NeoSelectShelf(i, false);
            } else {
                ShelfMove(i - shelf_choice);
            }
            break;
        }
    }
    update();
}

void HomeWindow::OpenGameFolders() {
    OpenPages();
    for (int i = 0; i < SettingCount; ++i) {
        if (IsSetting(i, "Game folders")) {
            GoToSetting(i);
        }
    }
}

void HomeWindow::RunMusic() {
    const Edition::Command& music = TheEdition().music;
    if (music.command.isEmpty() || !running.isEmpty()) {
        return;
    }
    App app;
    app.program = music.command.first();
    Launch(app, music.command.mid(1), music.label);
}

void HomeWindow::RunEditionTab(int index) {
    const QList<Edition::Command>& tabs = TheEdition().tabs;
    if (index < 0 || index >= tabs.size() || tabs[index].command.isEmpty() || !running.isEmpty()) {
        return;
    }
    App app;
    app.program = tabs[index].command.first();
    Launch(app, tabs[index].command.mid(1), tabs[index].label);
}

void HomeWindow::AskQuit(const char* from) {
    // An edition that runs the machine has its ways out in place of a plain quit.
    const QList<Edition::Command>& power = TheEdition().power;
    QStringList said{QStringLiteral("Cancel")};
    for (const Edition::Command& each : power) {
        said.append(each.label);
    }
    if (power.isEmpty()) {
        said.append(QStringLiteral("Quit Furoshiki"));
    }
    OpenChoices(QStringLiteral("Quit %1?").arg(TheEdition().name), said, 0, [this, from](int idx) {
        if (idx < 1) {
            return;
        }
        if (const Edition::Command chosen = TheEdition().power.value(idx - 1); !chosen.command.isEmpty()) {
            qInfo("quitting: %s from %s", qPrintable(chosen.label), from);
            QProcess::startDetached(chosen.command.first(), chosen.command.mid(1));
        } else {
            qInfo("quitting: Quit Furoshiki from %s", from);
        }
        window()->close();
    });
}

int HomeWindow::AddSpine() const {
    return ReadingMode() || shelf_titles.isEmpty() ? 1 : 0;
}

void HomeWindow::ShelfMove(int by) {
    // After the last title stands the spine that adds one (not on a title's stage).
    const int count = static_cast<int>(ShelfTitles().size()) + (shelf_stage ? 0 : AddSpine());
    if (!shelf_stage && shelf_layout == 3 && count > 0) {
        if (neo_active < 0) {
            NeoSelectShelf(by < 0 ? count - 1 : 0, true);
        } else {
            NeoSelectShelf(std::clamp(neo_active + by, 0, count - 1), true);
        }
        return;
    }
    if (!shelf_stage && shelf_layout == 5 && count > 1) {
        neo_flow_from = neo_flow_pos;
        neo_flow_step += by;
        neo_flow_elapsed = 0.0;
        const int next = ((shelf_choice + by) % count + count) % count;
        shelf_choice = next;
        sounds.Play(Sound::Move);
        update();
        return;
    }
    const int next = std::clamp(shelf_choice + by, 0, std::max(0, count - 1));
    if (next == shelf_choice) {
        return;
    }
    shelf_choice = next;
    sounds.Play(Sound::Move);
    update();
}

void HomeWindow::SetShelfSection(int section) {
    const int count = static_cast<int>(ShelfSections().size()) + 1;
    const int dir = section > shelf_section ? 1 : -1;
    section = ((section % count) + count) % count;
    if (section == shelf_section) {
        return;
    }
    // The title in hand here is kept for coming back; the shelf as it stands goes with the lift.
    const QList<ShelfTitle>& titles = ShelfTitles();
    shelf_kept.insert(shelf_section, shelf_choice < titles.size() ? titles[shelf_choice].game.path : QStringLiteral("\n+"));
    if (!ReaderUi::ReducedMotion() && isVisible()) {
        lift_old = ShelfSnapshot();
        lift_t = 0;
    }
    lift_dir = dir;
    shelf_stage = false;
    shelf_section = section;
    shelf_stale = true;
    shelf_titles.clear();
    spine_lift.clear();
    NeoResetShelf();
    sounds.Play(Sound::Tab);
    update();
}

QList<Game> HomeWindow::SectionGames(int section) const {
    if (const auto kept = frame_lists.games.constFind(section); frame_lists.on && kept != frame_lists.games.constEnd()) {
        return *kept;
    }
    const QStringList systems = ShelfSections();
    QList<Game> games;
    for (int i = 0; i < systems.size(); ++i) {
        if (section == 0 || section == i + 1) {
            for (const Game& game : GamesOf(systems[i])) {
                if (ShelfShows(game)) {
                    games.append(game);
                }
            }
        }
    }
    if (frame_lists.on) {
        frame_lists.games.insert(section, games);
    }
    return games;
}

QImage HomeWindow::ShelfSnapshot() {
    const double fit = std::min(width() / SheetW, height() / SheetH);
    const qreal dpr = devicePixelRatioF();
    QImage image(QSize(static_cast<int>(std::ceil(SheetW * fit * dpr)), static_cast<int>(std::ceil(SheetH * fit * dpr))), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.scale(fit * dpr, fit * dpr);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    const QList<Hit> hits = shelf_hits;
    const double shift = shelf_shift, fade = shelf_fade;
    shelf_shift = 0;
    shelf_fade = 1;
    PaintShelfBody(p);
    shelf_shift = shift;
    shelf_fade = fade;
    shelf_hits = hits;
    return image;
}

namespace {

/// Available shelf sort keys; multiple keys can be combined in priority order.
struct SortKeyInfo {
    const char* name;
    bool down;           ///< Its way when it is added
    const char* up_word; ///< What each way is called
    const char* down_word;
};
constexpr SortKeyInfo SortKeys[] = {
    {"LAST READ", true, "OLDEST FIRST", "NEWEST FIRST"},
    {"TITLE", false, "A TO Z", "Z TO A"},
    {"CONSOLE", false, "A TO Z", "Z TO A"},
    {"CHARACTERS READ", true, "FEWEST", "MOST"},
    {"READING TIME", true, "LEAST", "MOST"},
    {"PROGRESS", true, "LEAST", "FURTHEST"},
    {"LENGTH", false, "SHORTEST", "LONGEST"},
};
constexpr int SortKeyCount = static_cast<int>(std::size(SortKeys));

/// Whether a key is offered: what is read counts for nothing with Reading mode off.
bool SortKeyUsed(int key) {
    return ReadingMode() || (key != 3 && key != 5 && key != 6);
}

QString SortKeyName(int key) {
    if (!ReadingMode() && key == 0) {
        return QStringLiteral("LAST PLAYED");
    }
    if (!ReadingMode() && key == 4) {
        return QStringLiteral("PLAY TIME");
    }
    return QString::fromLatin1(SortKeys[key].name);
}

} // namespace

void HomeWindow::SortLoad() {
    shelf_sort.clear();
    // "0-,1+": each key and its way, the first the strongest.
    for (const QString& part : QSettings().value(QStringLiteral("shelf/sort"), QStringLiteral("0-")).toString().split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        bool ok = false;
        const int key = part.left(part.size() - 1).toInt(&ok);
        if (ok && key >= 0 && key < SortKeyCount && std::none_of(shelf_sort.begin(), shelf_sort.end(), [&](const ShelfSortKey& k) { return k.key == key; })) {
            shelf_sort.append({key, part.endsWith(QLatin1Char('-'))});
        }
    }
}

void HomeWindow::SortSave() const {
    QStringList parts;
    for (const ShelfSortKey& k : shelf_sort) {
        parts.append(QString::number(k.key) + (k.down ? QLatin1Char('-') : QLatin1Char('+')));
    }
    QSettings().setValue(QStringLiteral("shelf/sort"), parts.join(QLatin1Char(',')));
}

/// The keys as the sort line shows them: those in use in their order, then the rest.
template <typename Key>
QList<int> SortShown(const QList<Key>& sort) {
    QList<int> shown;
    for (const auto& k : sort) {
        if (SortKeyUsed(k.key)) {
            shown.append(k.key);
        }
    }
    for (int key = 0; key < SortKeyCount; ++key) {
        if (!shown.contains(key) && SortKeyUsed(key)) {
            shown.append(key);
        }
    }
    return shown;
}

void HomeWindow::SortPress(int key, bool remove) {
    const auto at = std::find_if(shelf_sort.begin(), shelf_sort.end(), [&](const ShelfSortKey& k) { return k.key == key; });
    if (remove) {
        if (at == shelf_sort.end()) {
            return;
        }
        shelf_sort.erase(at);
        sounds.Play(Sound::Back);
    } else if (at != shelf_sort.end()) {
        at->down = !at->down;
        sounds.Play(Sound::Move);
    } else {
        shelf_sort.append({key, SortKeys[key].down});
        sounds.Play(Sound::Select);
    }
    sort_choice = std::clamp(static_cast<int>(SortShown(shelf_sort).indexOf(key)), 0, SortKeyCount - 1);
    SortSave();
    shelf_stale = true; // the title in hand stays in hand (ShelfTitles keeps it by its file)
    update();
}

QStringList HomeWindow::SortNames() const {
    QStringList names;
    for (int key = 0; key < SortKeyCount; ++key) {
        names.append(SortKeyName(key));
    }
    return names;
}

int HomeWindow::SortFirst() const {
    return shelf_sort.isEmpty() ? 0 : shelf_sort.first().key;
}

void HomeWindow::SortFirstStep(int steps) {
    if (steps == 0) {
        return;
    }
    int next = SortFirst();
    do {
        next = ((next + (steps > 0 ? 1 : -1)) % SortKeyCount + SortKeyCount) % SortKeyCount;
        steps += SortKeyUsed(next) ? (steps > 0 ? -1 : 1) : 0;
    } while (steps != 0);
    // The key chosen goes first, its way as it was if it was in use; the others stay after it.
    bool down = SortKeys[next].down;
    for (int i = 0; i < shelf_sort.size(); ++i) {
        if (shelf_sort[i].key == next) {
            down = shelf_sort[i].down;
            shelf_sort.removeAt(i);
            break;
        }
    }
    shelf_sort.prepend({next, down});
    SortSave();
    shelf_stale = true;
    update();
}

void HomeWindow::PaintSortLine(QPainter& p, double baseline) {
    const ShelfLook& l = *shelf_look;
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont word = ShelfFont(l.mono, 10.5, 0.1);
    double x = ShelfLeft;
    x += Put(p, word, x, baseline, QStringLiteral("SORT"), SmallAccent(ColoursOf(l))) + 18;
    const QList<int> shown = SortShown(shelf_sort);
    sort_choice = std::clamp(sort_choice, 0, static_cast<int>(shown.size()) - 1);
    for (int i = 0; i < shown.size(); ++i) {
        const int key = shown[i];
        const auto in = std::find_if(shelf_sort.begin(), shelf_sort.end(), [&](const ShelfSortKey& k) { return k.key == key; });
        const bool used = in != shelf_sort.end();
        const bool lit = ShelfHovered(12, key);
        const double from = x;
        if (used) {
            x += Put(p, tiny, x, baseline, QStringLiteral("%1 ").arg(in - shelf_sort.begin() + 1), SmallAccent(ColoursOf(l)));
            x += Put(p, word, x, baseline, SortKeyName(key), l.ink);
            x += Put(p, tiny, x, baseline, QStringLiteral("  ") + QLatin1String(in->down ? SortKeys[key].down_word : SortKeys[key].up_word),
                     lit ? l.ink : l.muted);
        } else {
            x += Put(p, word, x, baseline, QStringLiteral("+ ") + SortKeyName(key), lit ? l.ink : Faded(l.muted, 0.8));
        }
        shelf_hits.append({QRectF(from - 4, baseline - 18, x - from + 8, 28), 12, key});
        if (i == sort_choice) {
            p.fillRect(QRectF(from, baseline + 7, x - from, 2), l.accent);
        }
        if (used) {
            // Taken off by its cross.
            const double cross = x + 8;
            x = cross + Put(p, word, cross, baseline, QStringLiteral("×"), ShelfHovered(14, key) ? l.ink : Faded(l.muted, 0.7));
            shelf_hits.append({QRectF(cross - 5, baseline - 18, x - cross + 10, 28), 14, key});
        }
        x += 22;
    }
    // Show only the Done control without extra explanatory text; kept visible with a keyboard so
    // mouse users can also close the sort bar.
    PutKeys(p, tiny, ShelfRight, baseline, {{QStringLiteral("ESC DONE"), Qt::Key_Escape}}, true);
}

namespace {

/// What a key of a foot is on a controller: its letter ("A", "×", "L1"), the arrow itself for
/// the d-pad, or nothing where the controller has no button for it.
QString PadGlyph(const QString& key, int style) {
    static const QString arrows = QStringLiteral("←↑↓→");
    if (key.size() == 1 && arrows.contains(key)) {
        return key;
    }
    // The letters by the controller's family, as everywhere else (pad_names.h).
    // The controller in use's own (its layout as set up), else a family's for a script's "pad".
    const Home::PadNames::Names current = Home::PadNames::Current();
    const Home::PadNames::Names names = current.family == style ? current : Home::PadNames::OfFamily(style);
    if (key == QStringLiteral("ENTER")) {
        return names.south;
    }
    if (key == QStringLiteral("ESC")) {
        return names.east;
    }
    if (key == QStringLiteral("F5")) {
        return names.north;
    }
    // The places no key of the keyboard stands for (the OCR text area's step).
    if (key == QStringLiteral("PAD-WEST")) {
        return names.west;
    }
    if (key == QStringLiteral("PAD-NORTH")) {
        return names.north;
    }
    if (key == QStringLiteral("PAD-SELECT")) {
        return names.select;
    }
    if (key == QStringLiteral("PAD-LEFT")) {
        return QStringLiteral("LS");
    }
    if (key == QStringLiteral("PAD-RIGHT")) {
        return QStringLiteral("RS");
    }
    if (key == QStringLiteral("M") && !TheEdition().music.command.isEmpty()) {
        return names.west;
    }
    if (key == QStringLiteral("Q")) {
        return names.l1;
    }
    if (key == QStringLiteral("E")) {
        return names.r1;
    }
    return {};
}

/// One hint of a foot for a controller: its buttons, then what they do. Empty where none of
/// its keys is a button ("F2 SETTINGS", "TYPE A NAME").
struct PadHint {
    QStringList caps;
    QString action;
    int key{-1};
};

PadHint PadHintOf(const QString& text, int key, int style) {
    PadHint hint;
    hint.key = key;
    QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    // The keys come first; the first word that is no key begins what they do. A hint that
    // begins with words ("DRAG OR ← ↑ ↓ →") has its keys after them.
    while (!words.isEmpty() && (words.first() == QStringLiteral("DRAG") || words.first() == QStringLiteral("OR"))) {
        words.removeFirst();
    }
    while (!words.isEmpty()) {
        const QString glyph = PadGlyph(words.first(), style);
        if (glyph.isEmpty()) {
            break;
        }
        hint.caps.append(glyph);
        words.removeFirst();
    }
    hint.action = words.join(QLatin1Char(' '));
    return hint;
}

/// A foot's hints for a controller, set from `right` leftwards: each button a small filled cap
/// with its letter cut out in the ground's colour (the popup's key marks), the arrows as they
/// are, then the action. Returns where the line begins, and where each hint stands.
double PutPadHints(QPainter& p, const QFont& font, double right, double baseline, const QList<PadHint>& hints, const QColor& ink,
                   const QColor& muted, const QColor& ground, QList<QPair<QRectF, int>>* places) {
    static const QString arrows = QStringLiteral("←↑↓→");
    QFont legend = font;
    legend.setLetterSpacing(QFont::AbsoluteSpacing, 0);
    legend.setBold(true);
    const double tall = QFontMetricsF(font).capHeight() + 7;
    const auto cap_wide = [&](const QString& cap) {
        return arrows.contains(cap) ? Advance(font, cap) : std::max(tall, Advance(legend, cap) + 8);
    };
    for (int i = static_cast<int>(hints.size()) - 1; i >= 0; --i) {
        const PadHint& hint = hints[i];
        if (hint.caps.isEmpty()) {
            continue;
        }
        double wide = hint.action.isEmpty() ? 0 : Advance(font, hint.action) + 6;
        for (const QString& cap : hint.caps) {
            wide += cap_wide(cap) + 4;
        }
        wide -= 4;
        double x = right - wide;
        const double left = x;
        for (const QString& cap : hint.caps) {
            const double w = cap_wide(cap);
            if (arrows.contains(cap)) {
                Put(p, font, x, baseline, cap, muted);
            } else {
                const QRectF box(x, baseline - QFontMetricsF(font).capHeight() - 3.5, w, tall);
                p.setPen(Qt::NoPen);
                p.setBrush(muted);
                p.setRenderHint(QPainter::Antialiasing, true);
                p.drawRoundedRect(box, tall / 2, tall / 2);
                p.setFont(legend);
                p.setPen(ground);
                p.drawText(box, Qt::AlignCenter, cap);
            }
            x += w + 4;
        }
        if (!hint.action.isEmpty()) {
            Put(p, font, x + 2, baseline, hint.action, ink);
        }
        if (places != nullptr) {
            places->append({QRectF(left - 6, baseline - 18, wide + 12, 28), hint.key});
        }
        right = left - 22;
    }
    return right + 22;
}

} // namespace

void HomeWindow::PutFoot(QPainter& p, const QFont& font, const QString& keys) {
    const ShelfLook& l = *shelf_look;
    const int style = PadStyle();
    if (style < 0) {
        // Omit bottom-right shortcut hints when using a keyboard; show them for controllers only.
        return;
    }
    QList<PadHint> hints;
    static const QRegularExpression between(QStringLiteral(" {3,}"));
    for (const QString& group : keys.split(between, Qt::SkipEmptyParts)) {
        hints.append(PadHintOf(group, -1, style));
    }
    PutPadHints(p, font, ShelfRight, 674, hints, l.muted, l.muted, l.ground, nullptr);
}

void HomeWindow::PaintReadingHud(QPainter& p, const QRectF& picture, const QString& mark, const QList<QPair<QStringList, QString>>& hints,
                                 const std::optional<PadInput>& input) {
    if (shelf_look == nullptr || !picture.isValid()) {
        return;
    }
    // Over a game's picture, whatever the theme: light on a dark glass, as the popup's marks.
    const QColor ground(0x0B, 0x0E, 0x14, 0xD2);
    const QColor ink(0xF4, 0xF4, 0xF2);
    const QColor muted(0xC4, 0xC9, 0xD1);
    const double scale = std::clamp(picture.height() / 720.0, 0.8, 3.0);
    const double wide = picture.width() / scale;
    const double high = picture.height() / scale;
    const QFont tiny = ShelfFont(shelf_look->mono, 9.5, 0.14);
    p.translate(picture.topLeft());
    p.scale(scale, scale);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    if (!mark.isEmpty()) {
        const QRectF box(14, 12, Advance(tiny, mark) + 24, 24);
        p.setPen(Qt::NoPen);
        p.setBrush(ground);
        p.drawRoundedRect(box, 12, 12);
        Put(p, tiny, box.left() + 12, box.bottom() - 8, mark, ink);
    }
    if (input) {
        // A small controller under the mark, each button filled while it is held: the shoulders
        // and triggers along its top, the d-pad and the face buttons at its sides, Select, the
        // guide button and Start between them, the sticks below with their dots where they lean.
        const QRectF box(14, mark.isEmpty() ? 12 : 44, 132, 74);
        p.setPen(Qt::NoPen);
        p.setBrush(ground);
        p.drawRoundedRect(box, 12, 12);
        const auto held = [&](int sdl) { return (input->buttons & (1U << sdl)) != 0; };
        const QColor line(muted.red(), muted.green(), muted.blue(), 150);
        const auto part = [&](const QRectF& rect, bool on, double radius) {
            p.setPen(on ? Qt::NoPen : QPen(line, 1.0));
            p.setBrush(on ? QBrush(ink) : Qt::NoBrush);
            p.drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
        };
        const auto trigger = [&](const QRectF& rect, float amount) {
            part(rect, false, 2);
            if (amount > 0.02F) {
                const double high = rect.height() * std::clamp(amount, 0.0F, 1.0F);
                p.setPen(Qt::NoPen);
                p.setBrush(ink);
                p.drawRoundedRect(QRectF(rect.left(), rect.bottom() - high, rect.width(), high), 2, 2);
            }
        };
        const double x = box.left();
        const double y = box.top();
        // SDL's numbers: A 0, B 1, X 2, Y 3, Back 4, Guide 5, Start 6, L3 7, R3 8, LB 9, RB 10,
        // up 11, down 12, left 13, right 14.
        trigger(QRectF(x + 10, y + 7, 9, 9), input->left_trigger);
        part(QRectF(x + 22, y + 9, 24, 7), held(9), 3);
        part(QRectF(x + 86, y + 9, 24, 7), held(10), 3);
        trigger(QRectF(x + 113, y + 7, 9, 9), input->right_trigger);
        const QPointF pad(x + 28, y + 36);
        const double arm = 7;
        part(QRectF(pad.x() - 3.5, pad.y() - arm - 4, 7, 8), held(11), 1.5);
        part(QRectF(pad.x() - 3.5, pad.y() + arm - 4, 7, 8), held(12), 1.5);
        part(QRectF(pad.x() - arm - 4, pad.y() - 3.5, 8, 7), held(13), 1.5);
        part(QRectF(pad.x() + arm - 4, pad.y() - 3.5, 8, 7), held(14), 1.5);
        const QPointF face(x + 104, y + 36);
        const auto button = [&](QPointF at, int sdl) { part(QRectF(at.x() - 4.5, at.y() - 4.5, 9, 9), held(sdl), 4.5); };
        button(face + QPointF(0, 8), 0);
        button(face + QPointF(8, 0), 1);
        button(face + QPointF(-8, 0), 2);
        button(face + QPointF(0, -8), 3);
        part(QRectF(x + 51, y + 31, 9, 5), held(4), 2.5);
        part(QRectF(x + 62, y + 29, 8, 8), held(5), 4);
        part(QRectF(x + 72, y + 31, 9, 5), held(6), 2.5);
        const auto stick = [&](QPointF at, float lean_x, float lean_y, int sdl) {
            part(QRectF(at.x() - 9, at.y() - 9, 18, 18), held(sdl), 9);
            const QPointF dot = at + QPointF(std::clamp(lean_x, -1.0F, 1.0F) * 5.5, std::clamp(lean_y, -1.0F, 1.0F) * 5.5);
            p.setPen(Qt::NoPen);
            p.setBrush(held(sdl) ? ground : ink);
            p.drawEllipse(dot, 3, 3);
        };
        stick(QPointF(x + 48, y + 57), input->left_x, input->left_y, 7);
        stick(QPointF(x + 84, y + 57), input->right_x, input->right_y, 8);
    }
    QList<PadHint> list;
    for (const auto& [caps, action] : hints) {
        list.append({caps, action, -1});
    }
    if (!list.isEmpty()) {
        // Measured on nothing first, then set in the middle of the foot on a glass of its own.
        QImage nothing(1, 1, QImage::Format_ARGB32_Premultiplied);
        QPainter measure(&nothing);
        const double line = wide - PutPadHints(measure, tiny, wide, 0, list, ink, muted, ground, nullptr);
        measure.end();
        const double right = std::min(wide - 14, (wide + line) / 2);
        const QRectF box(right - line - 14, high - 12 - 26, line + 28, 26);
        p.setPen(Qt::NoPen);
        p.setBrush(ground);
        p.drawRoundedRect(box, 13, 13);
        PutPadHints(p, tiny, right, box.bottom() - 9, list, ink, muted, ground, nullptr);
    }
}

/// A foot of the library with the music program's key before the way out, where the edition has one.
QList<QPair<QString, int>> WithMusic(QList<QPair<QString, int>> keys) {
    if (!TheEdition().music.command.isEmpty()) {
        keys.insert(keys.size() - 1, {QStringLiteral("M ") + TheEdition().music.label, Qt::Key_M});
    }
    return keys;
}

double HomeWindow::PutKeys(QPainter& p, const QFont& font, double right, double baseline, const QList<QPair<QString, int>>& keys, bool button) {
    const ShelfLook& l = *shelf_look;
    if (const int style = PadStyle(); style >= 0) {
        // A controller is the input: its buttons, by the letters on them. A hint of one key
        // ("↑", "Q") belongs with the next one's action, as the keys' line has it.
        QList<PadHint> hints;
        QStringList before;
        for (const auto& [text, key] : keys) {
            PadHint hint = PadHintOf(text, key, style);
            if (!hint.caps.isEmpty() && hint.action.isEmpty() && !text.contains(QLatin1Char(' '))) {
                before += hint.caps;
                continue;
            }
            if (!hint.caps.isEmpty()) {
                hint.caps = before + hint.caps;
                hints.append(hint);
            }
            before.clear();
        }
        QList<QPair<QRectF, int>> places;
        const double begins = PutPadHints(p, font, right, baseline, hints, l.muted, l.muted, l.ground, &places);
        for (const auto& [area, key] : places) {
            if (key >= 0) {
                shelf_hits.append({area, 11, key});
            }
        }
        return begins;
    }
    if (!button) {
        // With a keyboard the foot has no line of keys (PutFoot): nothing is drawn or clicked.
        return right;
    }
    for (int i = static_cast<int>(keys.size()) - 1; i >= 0; --i) {
        // A button for the mouse says what it does, not its key ("DONE" for "ESC DONE").
        const QString said = keys[i].first.section(QLatin1Char(' '), 1).isEmpty() ? keys[i].first : keys[i].first.section(QLatin1Char(' '), 1);
        const double width = Advance(font, said);
        const double left = right - width;
        const double lit = keys[i].second >= 0 ? Ease(11, keys[i].second & 0xffff, ShelfHovered(11, keys[i].second)) : 0;
        Put(p, font, left, baseline, said, Mix(l.muted, l.ink, lit));
        if (keys[i].second >= 0) {
            shelf_hits.append({QRectF(left - 6, baseline - 18, width + 12, 28), 11, keys[i].second});
        }
        right = left - 20;
    }
    return right + 20;
}

/// A console's name as short as the shelf says it ("PS2", "PSP").
QString ConsoleShortName(const QString& system) {
    static const QHash<QString, QString> names{{QStringLiteral("PlayStation"), QStringLiteral("PS1")},
                                               {QStringLiteral("PlayStation 2"), QStringLiteral("PS2")},
                                               {QStringLiteral("PlayStation Portable"), QStringLiteral("PSP")},
                                               {QStringLiteral("PlayStation Vita"), QStringLiteral("Vita")},
                                               {QStringLiteral("Nintendo DS"), QStringLiteral("DS")},
                                               {QStringLiteral("Nintendo 3DS"), QStringLiteral("3DS")},
                                               {QStringLiteral("Nintendo Switch"), QStringLiteral("Switch")},
                                               {QStringLiteral("Nintendo Wii"), QStringLiteral("Wii")},
                                               {QStringLiteral("Nintendo GameCube"), QStringLiteral("GameCube")},
                                               {QStringLiteral("PlayStation 3"), QStringLiteral("PS3")},
                                               {QStringLiteral("Game Boy Advance"), QStringLiteral("GBA")}};
    return names.value(system, system);
}

QPixmap HomeWindow::TitleCover(const Game& game) {
    // The front of its box, fetched by tools/titles.py covers and built in (as the spines are),
    // else one found here (Find box art), before what its app gives: an app's picture is often
    // its icon or a screen, not the box.
    // A picture of the user's own, beside the game's file or in its console's covers folder
    // (MainWindow's cover_of), comes before all of them: the program's own lists carry no other.
    // Before even that, one chosen in the box art window (box_art_box.h).
    if (const QPixmap chosen = Cover(Art::ChosenFile(SharedFolder(), game.id)); !chosen.isNull()) {
        return chosen;
    }
    if (game.app.startsWith(QStringLiteral("reader-home-")) && !game.cover.isEmpty()) {
        if (const QPixmap own = Cover(game.cover); !own.isNull()) {
            return own;
        }
    }
    const QString key = RecordOf(game.id).key, platform = ArtPlatform(game.id);
    QPixmap box = key.isEmpty() || platform.isEmpty() ? QPixmap() : Cover(QStringLiteral(":/covers/%1.%2.jpg").arg(key, platform));
    if (box.isNull()) {
        box = Cover(Art::CoverFile(SharedFolder(), game.id));
    }
    return box.isNull() ? Cover(game.cover) : box;
}

QString HomeWindow::ShelfNameOf(const QString& id, const QString& title) const {
    return ShelfTitleOf(id, title);
}

QPixmap HomeWindow::TitleCoverOf(const QString& id, const QString& cover) {
    Game game;
    game.id = id;
    game.cover = cover;
    return TitleCover(game);
}

QString HomeWindow::ConsoleOfGame(const Game& game) const {
    return game.system;
}

QPixmap HomeWindow::SpineOf(const QString& key, const QString& game_id) {
    const QString platform = ArtPlatform(game_id);
    const QString name = key + QLatin1Char('.') + platform;
    auto found = spine_cache.find(name);
    if (found == spine_cache.end()) {
        found = spine_cache.insert(name, key.isEmpty() || platform.isEmpty() ? QPixmap() : QPixmap(QStringLiteral(":/spines/%1.jpg").arg(name)));
    }
    return *found;
}

QSize HomeWindow::PictureSize(const QString& path) const {
    if (path.isEmpty()) {
        return {};
    }
    if (const auto loaded = covers.constFind(path); loaded != covers.constEnd()) {
        return loaded->picture.size();
    }
    // Most of the names asked for are of no file, and Qt tries each of its picture formats on one
    // that is not there: the folder is asked first.
    const QFileInfo file(QDir::fromNativeSeparators(path));
    if (PictureFolders::Lists(file.suffix()) && !picture_folders.Has(file.path(), file.fileName())) {
        return {};
    }
    return QImageReader(path).size();
}

const HomeWindow::CaseShape& HomeWindow::CaseShapeOf(const Game& game) {
    const QString key = game.id + QLatin1Char('\n') + game.path;
    const auto known = case_shapes.constFind(key);
    if (known != case_shapes.constEnd()) {
        return *known;
    }
    const auto shape = [](const QSize& size) { return size.isEmpty() ? 0.0 : static_cast<double>(size.width()) / size.height(); };
    CaseShape out;
    // The same pictures in the same order as ShelfSpine and TitleCover take them.
    out.spine = shape(PictureSize(Art::ChosenSpineFile(SharedFolder(), game.id)));
    if (out.spine <= 0) {
        out.spine = shape(SpineOf(RecordOf(game.id).key, game.id).size());
    }
    if (out.spine <= 0) {
        out.spine = shape(PictureSize(Art::SpineFile(SharedFolder(), game.id)));
    }
    if (out.spine <= 0) {
        const QString platform = PlatformOfSystem(game.system);
        if (const SpineStyle* style = SpineStyleOf(platform.isEmpty() ? ArtPlatform(game.id) : platform); style != nullptr) {
            out.spine = style->shape;
        }
    }
    out.cover = shape(PictureSize(Art::ChosenFile(SharedFolder(), game.id)));
    if (out.cover <= 0 && game.app.startsWith(QStringLiteral("reader-home-"))) {
        out.cover = shape(PictureSize(game.cover));
    }
    if (out.cover <= 0) {
        const QString record = RecordOf(game.id).key, platform = ArtPlatform(game.id);
        if (!record.isEmpty() && !platform.isEmpty()) {
            out.cover = shape(PictureSize(QStringLiteral(":/covers/%1.%2.jpg").arg(record, platform)));
        }
    }
    if (out.cover <= 0) {
        out.cover = shape(PictureSize(Art::CoverFile(SharedFolder(), game.id)));
    }
    if (out.cover <= 0) {
        out.cover = shape(PictureSize(game.cover));
    }
    return *case_shapes.insert(key, out);
}

QPixmap HomeWindow::ShelfSpine(const Game& game) {
    // One chosen in the box art window comes first.
    if (const QPixmap chosen = Cover(Art::ChosenSpineFile(SharedFolder(), game.id)); !chosen.isNull()) {
        return chosen;
    }
    const QPixmap real = SpineOf(RecordOf(game.id).key, game.id);
    if (!real.isNull()) {
        return real;
    }
    const QPixmap found = Cover(Art::SpineFile(SharedFolder(), game.id));
    if (!found.isNull()) {
        return found;
    }
    // The console the game is filed under, before a guess from its ID.
    QString platform = PlatformOfSystem(game.system);
    if (platform.isEmpty()) {
        platform = ArtPlatform(game.id);
    }
    const SpineStyle* style = SpineStyleOf(platform);
    if (style == nullptr) {
        return {};
    }
    // The name as the shelf shows it (Settings › Library › Game titles), so a change of that
    // setting makes the spine again.
    const QString name = ShelfTitleOf(game.id, game.title);
    const QString core = CoreShown(game);
    const QString key = platform + QLatin1Char('\n') + game.id + QLatin1Char('\n') + name + QLatin1Char('\n') + core;
    auto at = made_spines.find(key);
    if (at == made_spines.end()) {
        at = made_spines.insert(key, QPixmap::fromImage(MadeSpine(*style, name, platform == QStringLiteral("swi") || game.id.startsWith(QStringLiteral("LINES-")) ? QString() : game.id, core)));
    }
    return *at;
}

bool HomeWindow::Spring::Step(double dt, const double (&spring)[2]) {
    if (std::fabs(at - to) < 0.0004 && std::fabs(speed) < 0.004) {
        at = to;
        speed = 0;
        return false;
    }
    // Semi-implicit Euler on a mass of 1, in steps of at most 1/240 s so that the stiff ones
    // stay steady on a slow frame.
    const int steps = std::clamp(static_cast<int>(std::ceil(dt * 240)), 1, 16);
    const double h = dt / steps, k = spring[1], z = spring[0];
    for (int i = 0; i < steps; ++i) {
        speed += (-k * (at - to) - 2 * z * std::sqrt(k) * speed) * h;
        at += speed * h;
    }
    return true;
}

bool HomeWindow::FlowMoving() const {
    return (shelf_layout == 1 || shelf_layout == 2) &&
           (flow_pos.Moving() || flow_list.Moving() || flow_open.Moving() || flow_enter.Moving() || flow_floor.Moving());
}

bool HomeWindow::StepFlow(double dt) {
    if (shelf_layout != 1 && shelf_layout != 2) {
        flow_layout = -1;
        return false;
    }
    const int total = static_cast<int>(ShelfTitles().size()) + AddSpine();
    const double first = std::clamp(shelf_choice - 3, 0, std::max(0, total - 7));
    if (flow_layout != shelf_layout) {
        // A layout chosen, or the shelf shown again: everything where it belongs at once.
        flow_layout = shelf_layout;
        flow_section = shelf_section;
        flow_pos.Snap(shelf_choice);
        flow_list.Snap(first);
        flow_open.Snap(shelf_stage ? 1 : 0);
        flow_enter.Snap(1);
        flow_floor.Snap(shelf_section);
    }
    if (flow_section != shelf_section) {
        // Another console's games: they come in from the side the console lies on, the title in
        // hand already in its place.
        flow_section = shelf_section;
        flow_dir = lift_dir;
        flow_pos.Snap(shelf_choice);
        flow_list.Snap(first);
        flow_enter.at = 0;
        flow_enter.speed = 0;
    }
    flow_pos.to = shelf_choice;
    flow_list.to = first;
    flow_open.to = shelf_stage ? 1 : 0;
    flow_enter.to = 1;
    flow_floor.to = shelf_section;
    if (ReaderUi::ReducedMotion()) {
        flow_pos.Snap(flow_pos.to);
        flow_list.Snap(flow_list.to);
        flow_open.Snap(flow_open.to);
        flow_enter.Snap(1);
        flow_floor.Snap(flow_floor.to);
        return false;
    }
    bool moving = flow_pos.Step(dt, SpringQuick);
    moving = flow_list.Step(dt, SpringSmooth) || moving;
    moving = flow_open.Step(dt, SpringSmooth) || moving;
    moving = flow_enter.Step(dt, SpringSlow) || moving;
    moving = flow_floor.Step(dt, SpringQuick) || moving;
    return moving;
}

QPixmap HomeWindow::CaseSpine(const Game& game, double device_height, QColor* tint) {
    // The spine laid on its side, its head at the left, as a case lying in a stack shows it;
    // made once at the screen's pixels, so a frame only copies it.
    const int high = std::max(8, static_cast<int>(std::lround(device_height)));
    const QPixmap spine = ShelfSpine(game);
    const QString key = game.id + QLatin1Char('\n') + QString::number(spine.cacheKey()) + QLatin1Char('\n') + QString::number(high);
    auto at = case_spines.find(key);
    if (at == case_spines.end()) {
        QPixmap laid;
        QColor colour;
        if (!spine.isNull()) {
            const QImage turned = spine.toImage().transformed(QTransform().rotate(-90), Qt::SmoothTransformation);
            laid = QPixmap::fromImage(turned.scaledToHeight(high, Qt::SmoothTransformation));
            colour = turned.scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).pixelColor(0, 0);
        }
        if (case_spines.size() > 400) {
            case_spines.clear();
        }
        at = case_spines.insert(key, {laid, colour});
    }
    if (tint != nullptr) {
        *tint = at->second;
    }
    return at->first;
}

QPair<QPixmap, QPixmap> HomeWindow::FlowCover(const Game& game, QSizeF device_size) {
    // The cover at the size the flow shows it on the screen, and its reflection on the floor
    // faded as it goes down: made once, so a frame only copies them.
    const QPixmap cover = TitleCover(game);
    const QSize size(std::max(8, static_cast<int>(std::lround(device_size.width()))), std::max(8, static_cast<int>(std::lround(device_size.height()))));
    const QString key = game.id + QLatin1Char('\n') + QString::number(cover.cacheKey()) + QLatin1Char('\n') +
                        QString::number(size.width()) + QLatin1Char('x') + QString::number(size.height());
    auto at = flow_covers.find(key);
    if (at == flow_covers.end()) {
        QPixmap shown, below;
        if (!cover.isNull()) {
            const QImage scaled = cover.toImage().scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);
            shown = QPixmap::fromImage(scaled);
            const int deep = std::max(4, size.height() * 30 / 100);
            QImage mirror = scaled.mirrored(false, true).copy(0, 0, size.width(), deep);
            QPainter fade(&mirror);
            fade.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            QLinearGradient ramp(0, 0, 0, deep);
            ramp.setColorAt(0, QColor(0, 0, 0, 120));
            ramp.setColorAt(1, QColor(0, 0, 0, 0));
            fade.fillRect(mirror.rect(), ramp);
            fade.end();
            below = QPixmap::fromImage(mirror);
        }
        if (flow_covers.size() > 120) {
            flow_covers.clear();
        }
        at = flow_covers.insert(key, {shown, below});
    }
    return *at;
}

QPixmap HomeWindow::FlowSpine(const Game& game, QSizeF device_size) {
    // The spine standing, at the size the flow shows a case's side on the screen: made once.
    const QPixmap spine = ShelfSpine(game);
    if (spine.isNull()) {
        return {};
    }
    const QSize size(std::max(4, static_cast<int>(std::lround(device_size.width()))), std::max(8, static_cast<int>(std::lround(device_size.height()))));
    const QString key = QStringLiteral("spine\n") + game.id + QLatin1Char('\n') + QString::number(spine.cacheKey()) + QLatin1Char('\n') +
                        QString::number(size.width()) + QLatin1Char('x') + QString::number(size.height());
    auto at = flow_covers.find(key);
    if (at == flow_covers.end()) {
        if (flow_covers.size() > 120) {
            flow_covers.clear();
        }
        at = flow_covers.insert(key, {QPixmap::fromImage(spine.toImage().scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)), QPixmap()});
    }
    return at->first;
}

bool HomeWindow::ArtMissing(const Game& game) {
    // Box art is considered missing only when cover art is absent. Games without a real spine
    // render a generated console spine (MadeSpine), so missing spines alone do not flag box art
    // as missing (the Game scripts page tracks spine status separately). Cached per game ID
    // because the case stage queries this every frame.
    const auto known = art_missing.constFind(game.id);
    if (known != art_missing.constEnd()) {
        return *known;
    }
    const bool missing = TitleCover(game).isNull();
    art_missing.insert(game.id, missing);
    return missing;
}

void HomeWindow::RemoveMissing(const QString& id, const QString& path) {
    if (!Home::Remove(SharedFolder(), id, path)) {
        sounds.Play(Sound::Refuse);
        Say(QStringLiteral("Couldn't remove the game. Check that Furoshiki's data folder can be written"));
        return;
    }
    qInfo("library: %s removed (%s)", qUtf8Printable(id), qUtf8Printable(path));
    SetStage(false);
    ReloadKeepingChoice();
    Changed();
}

qint64 HomeWindow::JitenDeckOf(const QString& game) {
    const TitleRecord record = RecordOf(game);
    return record.jiten_shared ? 0 : record.jiten;
}

void HomeWindow::AskRemoveTitle() {
    const QList<ShelfTitle>& titles = ShelfTitles();
    if (shelf_choice >= titles.size()) {
        sounds.Play(Sound::Refuse);
        return;
    }
    const Game game = titles[shelf_choice].game;
    if (IsMissing(game)) {
        sounds.Play(Sound::Refuse); // nothing of it is in the library
        return;
    }
    const QString name = ShelfTitleOf(game.id, game.title);
    if (game.app != Lines::AppKey) {
        // A game found in a game folder: left off the shelf, its files where they are. Adding the
        // game or its folder again brings it back.
        OpenChoices(
            QStringLiteral("Remove %1 from library?").arg(name), {QStringLiteral("Cancel"), QStringLiteral("Remove")}, -1,
            [this, game, name](int index) {
                if (index != 1) {
                    return;
                }
                if (!Home::Remove(SharedFolder(), game.id, game.path)) {
                    sounds.Play(Sound::Refuse);
                    Say(QStringLiteral("Couldn't remove %1. Check that Furoshiki's data folder can be written").arg(name));
                    return;
                }
                qInfo("library: %s removed (%s)", qUtf8Printable(game.id), qUtf8Printable(game.path));
                SetStage(false);
                ReloadKeepingChoice();
                Changed();
                Say(QStringLiteral("Removed %1 from the library").arg(name));
            },
            {}, {}, QStringLiteral("Game files won't be deleted."));
        return;
    }
    OpenChoices(QStringLiteral("Remove %1 from library?").arg(name), {QStringLiteral("Cancel"), QStringLiteral("Remove")}, -1,
                [this, game, name](int index) {
                    if (index != 1) {
                        return;
                    }
                    const QString folder = SharedFolder();
                    Lines::Sources sources = Lines::Load(folder);
                    if (!Lines::Remove(sources, game.id) || !Lines::Save(folder, sources)) {
                        sounds.Play(Sound::Refuse);
                        Say(QStringLiteral("Couldn't remove %1. Check that Furoshiki's data folder can be written").arg(name));
                        return;
                    }
                    qInfo("library: %s removed", qUtf8Printable(game.id));
                    if (title_removed) {
                        title_removed(game.id);
                    }
                    if (lines_changed) {
                        lines_changed();
                    } else {
                        Lines::WriteApp(folder, sources, QCoreApplication::applicationFilePath(), nullptr);
                    }
                    SetStage(false);
                    ReloadKeepingChoice();
                    Changed();
                    // Its lines and reading time stay in the statistics; adding it again brings them back.
                    Say(QStringLiteral("Removed %1 from the library").arg(name));
                });
}

QList<HomeWindow::GameKey> HomeWindow::GameKeys(double width, const Game& game, bool opened) {
    // Under a game page's play key, as Furoshiki for Android's game card has them: the backlog
    // (when lines were read here), the game's own settings on its core's options (a core's game)
    // and the way off the shelf (Delete does the same).
    if (IsMissing(game)) {
        return {}; // no save, settings or place in the library to act on
    }
    const QFont face = ShelfFont(shelf_look->display, 11, 0.16);
    constexpr double tall = 36;
    QList<GameKey> keys;
    if (!ReadingOf(game.id).lines.isEmpty()) {
        keys.append({QStringLiteral("BACKLOG"), 36});
    }
    if (!ConsoleKeyOfGame(game.id).isEmpty()) {
        keys.append({QStringLiteral("GAME SETTINGS"), 34});
    }
    if (ReadingMode() && jiten_status && JitenList::HasKey() && JitenDeckOf(game.id) > 0) {
        keys.append({QStringLiteral("JITEN"), 43});
    }
    if (opened && hooks_to_try.contains(game.id)) {
        keys.append({QStringLiteral("TRY TEXT HOOKS"), 46});
    }
    if (const SessionSave audio = ReadingMode() && session_audio ? session_audio(game.id) : SessionSave::None; audio != SessionSave::None) {
        keys.append({audio == SessionSave::Saved ? QStringLiteral("OPEN AUDIO FOLDER") : QStringLiteral("SAVE AUDIO"), 47});
    }
    if (const SessionSave log = ReadingMode() && session_log ? session_log(game.id) : SessionSave::None; log != SessionSave::None) {
        keys.append({log == SessionSave::Saved ? QStringLiteral("OPEN READING LOGS") : QStringLiteral("SAVE READING LOG"), 48});
    }
    // A resume state the play key does not offer (the game was quit without saving since, or
    // its saves changed): the way to it all the same.
    if (opened && ResumeSaved(game) == 0 && ResumeStateKept(game)) {
        keys.append({QStringLiteral("RESUME FROM LAST STATE"), 38});
    }
    keys.append({QStringLiteral("REMOVE FROM LIBRARY"), 37});
    double x = 0, y = 0;
    for (GameKey& key : keys) {
        const double wide = QFontMetricsF(face).horizontalAdvance(key.said) + 40;
        if (x > 0 && x + wide > width) {
            // No room left on this line: the next key under the first.
            x = 0;
            y += tall + 10;
        }
        key.box = QRectF(x, y, wide, tall);
        x = key.box.right() + 10;
    }
    return keys;
}

double HomeWindow::PaintGameKeys(QPainter& p, double x, double y, double right, int index, const Game& game, bool live, bool opened) {
    // Returns the bottom of the last row.
    const ShelfLook& l = *shelf_look;
    const QFont face = ShelfFont(l.display, 11, 0.16);
    const QList<GameKey> keys = GameKeys(right - x, game, opened);
    for (const GameKey& key : keys) {
        const QRectF box = key.box.translated(x, y);
        const bool over = ShelfHovered(key.kind, index);
        p.setPen(QPen(over ? l.ink : l.rule, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        Put(p, face, box.center().x(), box.center().y() + 4, key.said, over || key.kind != 37 ? l.ink : l.muted, 2);
        if (live) {
            shelf_hits.append({box, key.kind, index});
        }
    }
    return keys.isEmpty() ? y - 12 : y + keys.last().box.bottom();
}

void HomeWindow::PaintBoxArtKey(QPainter& p, const QRectF& box, const Game& game) {
    // The game page's box is the way to its box art: a button on it where it has no cover, and
    // where it has one, the same button while the pointer is over it.
    const ShelfLook& l = *shelf_look;
    shelf_hits.append({box, 30, 0});
    const bool over = ShelfHovered(30, 0);
    const bool missing = ArtMissing(game);
    if (!missing && !over) {
        return;
    }
    const QFont face = ShelfFont(l.mono, 11, 0.14);
    const QString said = missing ? QStringLiteral("FIND BOX ART") : QStringLiteral("CHANGE BOX ART");
    const double w = std::min(box.width() - 24, QFontMetricsF(face).horizontalAdvance(said) + 56);
    const QRectF key(box.center().x() - w / 2, box.center().y() - 22, w, 44);
    p.fillRect(key, over ? l.ink : Faded(l.ground, 0.82));
    if (!over) {
        p.setPen(QPen(l.ink, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(key.adjusted(0.5, 0.5, -0.5, -0.5));
    }
    Put(p, face, key.center().x(), key.center().y() + 4, said, over ? l.ground : l.ink, 2);
}

void HomeWindow::FindArt() {
    const QList<ShelfTitle>& titles = ShelfTitles();
    if (shelf_choice >= titles.size()) {
        return;
    }
    const Game& game = titles[shelf_choice].game;
    OpenBoxArt(game.id, ShelfName(game.title), game.system, IsMissing(game) ? QString() : game.path, game);
}

BoxArtBox::Game HomeWindow::BoxArtGameOf(const QString& id, const QString& title, const QString& system, const QString& path, const Game& shelved) {
    BoxArtBox::Game game;
    game.id = id;
    game.title = title;
    game.system = system;
    game.path = path;
    game.console = ConsoleShortName(system);
    game.want = WantOf(id, title, system, path);
    game.current = [this, shelved] { return TitleCover(shelved); };
    game.shared = SharedFolder();
    return game;
}

void HomeWindow::OpenBoxArt(const QString& id, const QString& title, const QString& system, const QString& path, const Game& shelved) {
    art_run.clear();
    ShowBoxArt(BoxArtGameOf(id, title, system, path, shelved));
}

BoxArtBox::Game HomeWindow::BoxArtGameOf(const ShelfTitle& title) {
    const Game& game = title.game;
    return BoxArtGameOf(game.id, ShelfName(game.title), title.system, IsMissing(game) ? QString() : game.path, game);
}

QList<HomeWindow::ShelfTitle> HomeWindow::GamesForArt(ArtGames which) const {
    QList<ShelfTitle> games;
    if (which == ArtGames::NotInLibrary) {
        for (const Game& game : MissingGames()) {
            games.append({game, game.system});
        }
        return games;
    }
    for (const QString& system : Systems()) {
        for (const Game& game : GamesOf(system)) {
            games.append({game, system});
        }
    }
    return games;
}

QList<HomeWindow::ShelfTitle> HomeWindow::GamesWithoutArt(ArtGames which) {
    QList<ShelfTitle> games = GamesForArt(which);
    games.removeIf([this](const ShelfTitle& title) { return !ArtMissing(title.game); });
    return games;
}

void HomeWindow::BoxArtRun(ArtGames which, bool every) {
    // Those without a cover; with `every`, every game after them, to put a cover of one's own.
    art_run = GamesWithoutArt(which);
    if (every) {
        QList<ShelfTitle> others = GamesForArt(which);
        others.removeIf([this](const ShelfTitle& title) { return ArtMissing(title.game); });
        art_run.append(others);
    }
    art_run_at = 0;
    if (art_run.isEmpty()) {
        sounds.Play(Sound::Refuse);
        Say(!every                         ? QStringLiteral("Every game has box art")
            : which == ArtGames::Library ? QStringLiteral("The library has no games")
                                         : QStringLiteral("No supported games outside the library"));
        return;
    }
    BoxArtBox::Game game = BoxArtGameOf(art_run.first());
    game.step = QStringLiteral("1 OF %1").arg(art_run.size());
    qInfo("box art: choosing for %lld games %s", static_cast<long long>(art_run.size()), which == ArtGames::Library ? "of the library" : "not in the library");
    ShowBoxArt(game);
}

void HomeWindow::SetBoxArt(ArtGames which) {
    const QString outside = QStringLiteral("Set box art for supported games not in library");
    if (which == ArtGames::NotInLibrary && FindingArt() && !script_art_quiet) {
        OpenChoices(outside, {QStringLiteral("Stop finding box art")}, 0, [this](int) { StopFindingArt(); });
        return;
    }
    const QList<ShelfTitle> without = GamesWithoutArt(which);
    const qsizetype missing = without.size();
    if (missing == 0) {
        BoxArtRun(which, true);
        return;
    }
    if (which == ArtGames::NotInLibrary) {
        OpenChoices(outside,
                    {QStringLiteral("Find automatically (%1)").arg(missing), QStringLiteral("Choose for games without box art"),
                     QStringLiteral("Choose for all games")},
                    0, [this, without](int idx) {
                        if (idx != 0) {
                            BoxArtRun(ArtGames::NotInLibrary, idx == 2);
                            return;
                        }
                        const Art::Sources sources = Art::LoadSources();
                        if (!sources.vndb && !sources.collections && !sources.ScreenScraperReady()) {
                            sounds.Play(Sound::Refuse);
                            Say(QStringLiteral("Turn on a box art source first"));
                            return;
                        }
                        QList<ScriptGame> games;
                        for (const ShelfTitle& title : without) {
                            games.append({title.game.id, title.game.title, title.game.app.mid(QStringLiteral("reader-home-").size())});
                        }
                        qInfo("box art: finding for %lld games not in the library", static_cast<long long>(games.size()));
                        FindArtOfAll(games);
                    });
        return;
    }
    OpenChoices(QStringLiteral("Set box art"),
                {missing == 1 ? QStringLiteral("The game without box art") : QStringLiteral("The %1 games without box art").arg(missing),
                 QStringLiteral("Every game")},
                0, [this, which](int idx) { BoxArtRun(which, idx == 1); });
}

void HomeWindow::ShowBoxArt(const BoxArtBox::Game& game) {
    if (!box_art) {
        box_art = new BoxArtBox(this);
        box_art->sound = [this](int which) { PlayPageSound(which); };
        box_art->kept = [this](const QString& game_id) {
            // What was drawn of it before goes; the shelf draws it again with the chosen one.
            covers.remove(Art::ChosenFile(SharedFolder(), game_id));
            covers.remove(Art::ChosenSpineFile(SharedFolder(), game_id));
            art_missing.remove(game_id);
            ForgetShapes();
            shelf_tints.clear();
            if (scripts_panel) {
                scripts_panel->RefreshArt();
            }
            art_run_kept++;
            update();
        };
        box_art->next = [this](BoxArtBox::Game& following) {
            if (++art_run_at >= art_run.size()) {
                return false;
            }
            const ShelfTitle& title = art_run[art_run_at];
            following = BoxArtGameOf(title);
            following.step = QStringLiteral("%1 OF %2").arg(art_run_at + 1).arg(art_run.size());
            return true;
        };
        box_art->closed = [this](const QString&, bool) {
            setFocus();
            const bool run = art_run.size() > 1;
            art_run.clear();
            if (art_run_kept == 0) {
                return;
            }
            Say(run && art_run_kept > 1 ? QStringLiteral("Box art saved for %1 games").arg(art_run_kept) : QStringLiteral("Box art saved"));
            art_run_kept = 0;
        };
    }
    art_run_kept = 0;
    box_art->SetStyle(PageStyle());
    if (!box_art->Open(game, overlay_blur)) {
        art_run.clear();
        sounds.Play(Sound::Refuse);
        return;
    }
    sounds.Play(Sound::Select);
}

QList<Art::PreviewGame> HomeWindow::PreviewGames() const {
    QList<Art::PreviewGame> out;
    for (const Game& game : library.games) { // the last read first
        const TitleRecord record = RecordOf(game.id);
        out.append({game.title, record.english, record.vndb,
                    IsPcSystem(game.system) ? QStringLiteral("win") : Art::VndbPlatform(game.system)});
    }
    return out;
}

Art::Want HomeWindow::WantOf(const QString& id, const QString& title, const QString& system, const QString& path) const {
    Art::Want want;
    want.game_id = id;
    want.title = title;
    want.english = RecordOf(id).english;
    want.system = IsPcSystem(system) ? QStringLiteral("PC") : system; // an engine's games are looked for as PC games
    want.vndb = RecordOf(id).vndb;
    want.gametdb = RecordOf(id).gametdb.value(ArtPlatform(id));
    want.path = path;
    // A title hooked in a program: that program's file, and its whole path where it was kept.
    const Lines::Sources sources = Lines::Load(SharedFolder());
    for (const Lines::Title& known : sources.titles) {
        if (known.id == id) {
            want.exe_name = known.process;
            want.exe_path = known.path;
        }
    }
    if (want.exe_path.isEmpty() && !want.exe_name.isEmpty()) {
        if (const auto running = Hooks::ProgramNamed(want.exe_name)) {
            want.exe_path = running->path;
        }
    }
    return want;
}

void HomeWindow::FindArtOf(const QString& id, const QString& title, const QString& system, const QString& path) {
    if (!art_finder) {
        art_finder = new Art::Finder(this);
        connect(art_finder, &Art::Finder::Done, this, [this](const QString& id, bool found, const QString& said) {
            art_said = said.toUpper();
            art_said_of = id;
            // What was drawn of it before goes; the shelf draws it again with what was found.
            covers.remove(Art::CoverFile(SharedFolder(), id));
            covers.remove(Art::SpineFile(SharedFolder(), id));
            art_missing.remove(id);
            ForgetShapes();
            shelf_tints.clear();
            sounds.Play(found ? Sound::Select : Sound::Refuse);
            Say(said);
            update();
        });
    }
    if (art_finder->Busy()) {
        return;
    }
    const Art::Want want = WantOf(id, title, system, path);
    art_said = QStringLiteral("SEARCHING…");
    art_said_of = id;
    art_finder->Start(want, SharedFolder());
    sounds.Play(Sound::Select);
    update();
}

void HomeWindow::GlideTo(double& at, double to, double time) {
    at = shelf_still || std::fabs(to - at) < 0.002 ? to : at + (to - at) * (1 - std::exp(-shelf_dt / time));
    shelf_busy = shelf_busy || at != to;
}

double HomeWindow::Ease(int kind, int index, bool on) {
    Eased& one = eased[(static_cast<quint32>(kind) << 20) | (static_cast<quint32>(index + 1) & 0xfffff)];
    one.to = on;
    one.seen = ease_frame;
    return one.at * one.at * (3 - 2 * one.at); // in and out softly
}

void HomeWindow::PagesDrag(const QPointF& at) {
    if (pages_drag == 2 && pages_drag_area.height() > 0) {
        // The list's bar: where the pointer is along it is where the list stands.
        const QList<Item> items = Items();
        const int count = static_cast<int>(Rows(items[std::clamp(axis_choice, 0, static_cast<int>(items.size()) - 1)]).size());
        const double share = std::clamp((at.y() - pages_drag_area.top()) / pages_drag_area.height(), 0.0, 1.0);
        pages_first = static_cast<int>(std::lround(share * count - pages_room / 2.0));
        update();
    }
}

void HomeWindow::ShelfHover(const QPointF& at, bool lights) {
    int kind = -1, index = -1;
    const bool idle = running.isEmpty() && !playing_game;
    neo_mouse_sheet = lights ? at : QPointF(-1000.0, -1000.0);
    // What is drawn last lies on top, and its hit comes last.
    for (const Hit& hit : shelf_hits) {
        if (hit.area.contains(at)) {
            kind = hit.kind;
            index = hit.index;
        }
    }
    const Qt::CursorShape shape = kind < 0 || !idle ? Qt::ArrowCursor : Qt::PointingHandCursor;
    if (cursor().shape() != shape) {
        setCursor(shape);
    }
    if (!idle || !lights) {
        kind = index = -1;
    }
    if (kind != shelf_hover_kind || index != shelf_hover_index) {
        shelf_hover_kind = kind;
        shelf_hover_index = index;
        HistoryHover(kind, index);
        WallHover(kind, index);
        if (shelf_layout == 3 && !shelf_stage && !shelf_pages && !shelf_stats && shelf_ext_tab < 0 && !wizard_on && kind == 1 && index >= 0) {
            NeoSelectShelf(index, false);
        }
        update();
    }
}

void HomeWindow::ShelfPlay() {
    const QList<ShelfTitle>& titles = ShelfTitles();
    if (shelf_choice >= titles.size()) {
        if (ReadingMode()) {
            OpenWizard(); // the last spine: a title is added
        } else {
            OpenGameFolders();
        }
        return;
    }
    // Started through its console's item and its row there, which Accept takes.
    const ShelfTitle title = titles[shelf_choice];
    if (IsMissing(title.game)) {
        OpenGameFolders();
        return;
    }
    const QList<Item> items = Items();
    for (int i = 0; i < items.size(); ++i) {
        if (items[i].kind != Item::System || items[i].system != title.system) {
            continue;
        }
        const QList<Game> games = GamesOf(title.system);
        for (int row = 0; row < games.size(); ++row) {
            if (games[row].id == title.game.id && games[row].path == title.game.path) {
                axis_choice = i;
                RowChoice(items[i]) = row;
                Accept();
                return;
            }
        }
    }
    sounds.Play(Sound::Refuse);
}

const HomeWindow::TitleReading& HomeWindow::ReadingOf(const QString& game) {
    auto found = title_readings.find(game);
    if (found == title_readings.end()) {
        found = title_readings.insert(game, title_reading && !game.isEmpty() ? title_reading(game) : TitleReading());
    }
    return *found;
}

void HomeWindow::OpenBacklog() {
    const QList<ShelfTitle>& titles = ShelfTitles();
    if (shelf_choice >= titles.size() || ReadingOf(titles[shelf_choice].game.id).lines.isEmpty()) {
        sounds.Play(Sound::Refuse);
        Say(QStringLiteral("No lines read yet"));
        return;
    }
    sounds.Play(Sound::Select);
    if (open_backlog) {
        open_backlog(titles[shelf_choice].game.id, {});
    }
}

int HomeWindow::ActiveTopTab() const {
    return shelf_ext_tab >= 0 ? 3 + shelf_ext_tab : shelf_pages ? 2 : shelf_stats ? 1 : 0;
}

QList<int> HomeWindow::TopTabOrder() const {
    QList<int> order{0};
    if (StatsTab()) {
        order.append(1);
    }
    order.append(2);
    const int extra = static_cast<int>(TheEdition().tabs.size());
    for (int i = 0; i < extra; ++i) {
        order.append(3 + i);
    }
    return order;
}

void HomeWindow::SetTopTab(int id) {
    if (id == 0) {
        if (shelf_ext_tab >= 0) {
            SetExtTab(-1);
        }
        if (shelf_stats) {
            SetStats(false);
        }
        if (shelf_pages) {
            SetPages(false);
        }
    } else if (id == 1) {
        SetStats(true);
    } else if (id == 2) {
        SetPages(true);
    } else if (id >= 3) {
        SetExtTab(id - 3);
    }
}

void HomeWindow::StepTopTab(int by) {
    const QList<int> order = TopTabOrder();
    if (order.isEmpty()) {
        return;
    }
    const int cur = static_cast<int>(order.indexOf(ActiveTopTab()));
    const int n = static_cast<int>(order.size());
    const int next = ((cur < 0 ? 0 : cur) + by % n + n) % n;
    SetTopTab(order[next]);
}

void HomeWindow::SetExtTab(int index) {
    const QList<Edition::Command>& tabs = TheEdition().tabs;
    if (index >= tabs.size()) {
        return;
    }
    if (index < 0) {
        if (shelf_ext_tab < 0) {
            return;
        }
        tab_dir = -1;
        shelf_ext_tab = -1;
        sounds.Play(Sound::Tab);
        update();
        return;
    }
    if (shelf_ext_tab == index) {
        return;
    }
    const int from = ActiveTopTab();
    const int to = 3 + index;
    tab_dir = to >= from ? 1 : -1;
    shelf_stage = false;
    shelf_sorting = false;
    if (shelf_pages) {
        shelf_pages = false;
        pages_rows = false;
        find_text = QString();
    }
    if (shelf_stats) {
        shelf_stats = false;
    }
    shelf_ext_tab = index;
    shelf_ext_shown = index;
    history = History{};
    sounds.Play(Sound::Tab);
    update();
}

void HomeWindow::SetPages(bool on) {
    if (shelf_pages == on) {
        return;
    }
    const int from = ActiveTopTab();
    const int to = on ? 2 : 0;
    tab_dir = to >= from ? 1 : -1;
    if (on && shelf_stats) {
        shelf_stats = false;
    }
    if (on && shelf_ext_tab >= 0) {
        shelf_ext_tab = -1;
    }
    history = History{};
    if (on) {
        CountDeletedReading(); // the row that puts it back shows only while there is any
    }
    shelf_pages = on;
    pages_rows = false; // the sections at the left have the keys first
    find_text = QString();
    const bool back_to_game = !on && static_cast<bool>(pages_back);
    if (back_to_game) {
        // They stood over a game: back to it.
        const std::function<void()> back = std::move(pages_back);
        pages_back = nullptr;
        back();
    }
    if (!on && !back_to_game && cores_from_welcome) {
        cores_from_welcome = false;
        OpenWelcomeAt(1, cores_from_welcome_add); // the step it was opened from, which says what is installed now
    }
    if (on) {
        // On the page it was on, if that is a settings section; else the first of the settings.
        const QList<Item> items = Items();
        const int cur = std::clamp(axis_choice, 0, static_cast<int>(items.size()) - 1);
        if (!pages_visited || items[cur].kind == Item::System) {
            pages_visited = true;
            axis_choice = static_cast<int>(items.size()) - 1;
            for (int i = 0; i < items.size(); ++i) {
                if (items[i].kind == Item::Settings) {
                    axis_choice = i;
                    break;
                }
            }
        }
    }
    sounds.Play(back_to_game ? Sound::Back : Sound::Tab);
    update();
}

void HomeWindow::SetStats(bool on) {
    if (on && !StatsTab()) {
        return;
    }
    if (shelf_stats == on) {
        return;
    }
    const int from = ActiveTopTab();
    const int to = on ? 1 : 0;
    tab_dir = to >= from ? 1 : -1;
    if (on) {
        shelf_stage = false;
        shelf_sorting = false;
        if (shelf_pages) {
            shelf_pages = false;
            pages_rows = false;
            find_text = QString();
        }
        if (shelf_ext_tab >= 0) {
            shelf_ext_tab = -1;
        }
    }
    shelf_stats = on;
    history = History{};
    sounds.Play(Sound::Tab);
    update();
}

void HomeWindow::OpenPages(std::function<void()> back) {
    // Out of whatever else the shelf showed (a title's stage, its Log, the wizard).
    wizard_on = false;
    pages_back = std::move(back);
    if (shelf_pages) {
        update();
    } else {
        SetPages(true);
    }
}

QList<QPair<QString, QString>> HomeWindow::SaveFolderConsoles() const {
    QList<QPair<QString, QString>> out;
    if (saves_panel && saves_panel->consoles && saves_panel->choose_folder) {
        for (const SavesPanel::Console& console : saves_panel->consoles()) {
            if (console.key != QStringLiteral("psvita")) { // its saves are in the emulator's own storage
                out.append({console.key, QStringLiteral("%1 · %2").arg(console.name, QDir::toNativeSeparators(console.saves))});
            }
        }
    }
    return out;
}

void HomeWindow::ChooseSaveFolders() {
    ShowSaves(SavesPanel::GameSaves);
    const QList<QPair<QString, QString>> consoles_here = SaveFolderConsoles();
    QStringList said;
    for (const auto& [key, text] : consoles_here) {
        said.append(text);
    }
    OpenChoices(QStringLiteral("SAVE FOLDERS"), said, -1, [this, consoles_here](int index) {
        if (index >= 0 && index < consoles_here.size()) {
            QTimer::singleShot(0, this, [this, key = consoles_here[index].first] {
                if (saves_panel) {
                    saves_panel->choose_folder(key); // it refuses while a game of that console runs
                }
            });
        }
    });
}

void HomeWindow::GoToSetting(int index) {
    if (RowIdle()) {
        // A row left off its page for now: the one that decides it.
        const QString by = RowIdle()(QString::fromLatin1(SettingRows[index].name));
        for (int i = 0; i < SettingCount && !by.isEmpty(); ++i) {
            if (by == QLatin1String(SettingRows[i].name) && !Idle(i) && !RowUnused(SettingRows[i])) {
                index = i;
                break;
            }
        }
    }
    pages_rows = true; // a setting found is a row to work
    const QString section = QString::fromLatin1(SettingRows[index].section);
    if (section == QStringLiteral("Saves")) {
        find_text = QString();
        if (qstrcmp(SettingRows[index].name, "Save folders") == 0) {
            ChooseSaveFolders();
        } else {
            ShowSaves(SavesPanel::States); // the switch is over the list of states
        }
        return;
    }
    if (section == QStringLiteral("Dictionaries")) {
        // Found by the search only: the switch is on the Dictionaries page's toolbar.
        find_text = QString();
        ShowDictionaries();
        return;
    }
    if (section == QStringLiteral("OCR")) {
        // Rows found by the search only: the OCR page, at the tab that has them.
        find_text = QString();
        const QString name = QString::fromLatin1(SettingRows[index].name);
        ShowOcr(name.startsWith(QStringLiteral("OCR ")) ? OcrPanel::Engines : OcrPanel::Games);
        return;
    }
    if (SettingRows[index].more) {
        more_open.insert(section);
    }
    if (const int group = GroupOfSetting(index); group >= 0) {
        OpenGroups().insert(QString::fromLatin1(SettingRows[group].name));
    }
    const QList<Item> items = Items();
    for (int i = 0; i < items.size(); ++i) {
        if (items[i].kind == Item::Settings && items[i].system == section) {
            axis_choice = i;
            const QList<Row> rows = Rows(items[i]);
            for (int row = 0; row < rows.size(); ++row) {
                if (rows[row].setting == index) {
                    RowChoice(items[i]) = row;
                }
            }
        }
    }
    find_text = QString();
    update();
}

/// The day of the year chart that is in hand, listed; a day without reading only stays in hand.
void HomeWindow::OpenHistoryDot() {
    const QDate today = QDate::currentDate();
    const QString day = today.addDays(-(today.dayOfWeek() - 1) - 7 * 51 + stats_dot_week * 7 + stats_dot_day).toString(Qt::ISODate);
    if (CharsOn(library.days, day) > 0) {
        OpenHistory(History::Day, day);
        return;
    }
    sounds.Play(Sound::Move);
    update();
}

bool HomeWindow::ShelfKey(int key) {
    if (history.open) {
        return HistoryKey(key);
    }
    if (wizard_on && WizardKey(key)) {
        return true;
    }
    if (shelf_sorting && !shelf_pages && !shelf_stage) {
        // The sort line at the foot: along it the keys, Enter adds one or turns its way, Backspace
        // takes it off, up and down move it earlier or later among those in use.
        const QList<int> shown = SortShown(shelf_sort);
        sort_choice = std::clamp(sort_choice, 0, static_cast<int>(shown.size()) - 1);
        const int key_at = shown[sort_choice];
        const int used = static_cast<int>(std::find_if(shelf_sort.begin(), shelf_sort.end(), [&](const ShelfSortKey& k) { return k.key == key_at; }) - shelf_sort.begin());
        switch (key) {
        case Qt::Key_Left:
        case Qt::Key_Right:
            sort_choice = std::clamp(sort_choice + (key == Qt::Key_Left ? -1 : 1), 0, static_cast<int>(shown.size()) - 1);
            sounds.Play(Sound::Move);
            update();
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            SortPress(key_at, false);
            return true;
        case Qt::Key_Backspace:
        case Qt::Key_Delete:
            SortPress(key_at, true);
            return true;
        case Qt::Key_Up:
        case Qt::Key_Down: {
            const int to = used + (key == Qt::Key_Up ? -1 : 1);
            if (used < shelf_sort.size() && to >= 0 && to < shelf_sort.size()) {
                shelf_sort.swapItemsAt(used, to);
                sort_choice = to;
                SortSave();
                shelf_stale = true;
                sounds.Play(Sound::Move);
                update();
            }
            return true;
        }
        case Qt::Key_Escape:
        case Qt::Key_S:
            shelf_sorting = false;
            sounds.Play(Sound::Back);
            update();
            return true;
        default:
            break; // the rest are the shelf's as ever
        }
    }
    if (key == Qt::Key_F2 && !wizard_on) {
        // The settings are these pages, from anywhere on the shelf.
        if (shelf_pages) {
            SetPages(false);
        } else {
            OpenPages();
        }
        return true;
    }
    if (shelf_pages && !find_text.isNull()) {
        // A setting looked for: what is typed comes by SearchText, the arrows choose among the found.
        const QList<FoundSetting> found = FoundSettings(find_text);
        if (key == Qt::Key_Escape) {
            CloseSearch();
            sounds.Play(Sound::Back);
        } else if (key == Qt::Key_Backspace) {
            find_text.chop(1);
            find_choice = 0;
            find_first = 0;
        } else if (key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_PageUp || key == Qt::Key_PageDown) {
            const int by = key == Qt::Key_Up ? -1 : key == Qt::Key_Down ? 1 : key == Qt::Key_PageUp ? -10 : 10;
            find_choice = std::clamp(find_choice + by, 0, std::max(0, static_cast<int>(found.size()) - 1));
            sounds.Play(Sound::Move);
        } else if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            if (find_choice < found.size()) {
                sounds.Play(Sound::Select);
                GoToFound(found[find_choice]);
            }
        }
        update();
        return true;
    }
    if (shelf_pages && pages_rows &&
        ((DictionariesShown() && dictionary_panel) || (ScriptsShown() && scripts_panel) || (CoresShown() && cores_panel) ||
         (SavesShown() && saves_panel) || (OcrShown() && ocr_panel))) {
        // The dictionaries', game scripts' or cores' list has the keys: what it does not take is
        // the page's (along the sections, F2, F5); back with nothing marked goes out to the sections.
        if (DictionariesShown() ? dictionary_panel->Key(key)
            : ScriptsShown()    ? scripts_panel->Key(key)
            : SavesShown()      ? saves_panel->Key(key)
            : OcrShown()        ? ocr_panel->Key(key)
                                : cores_panel->Key(key)) {
            update();
            return true;
        }
        if (key == Qt::Key_Escape) {
            if (CoresShown() && cores_from_welcome) {
                SetPages(false);
                sounds.Play(Sound::Back);
                update();
                return true;
            }
            pages_rows = false;
            sounds.Play(Sound::Back);
            update();
            return true;
        }
        if (key != Qt::Key_Q && key != Qt::Key_E && key != Qt::Key_PageUp && key != Qt::Key_PageDown && key != Qt::Key_Tab &&
            key != Qt::Key_F2 && key != Qt::Key_F5 && key != Qt::Key_F11) {
            return true;
        }
    }
    // The music program's button works on the settings, statistics and launcher pages as in the library.
    if (key == Qt::Key_M && (shelf_pages || shelf_stats || shelf_ext_tab >= 0) && !shelf_stage && !wizard_on && !TheEdition().music.command.isEmpty()) {
        RunMusic();
        return true;
    }
    if (shelf_ext_tab >= 0) {
        switch (key) {
        case Qt::Key_Escape:
        case Qt::Key_Backspace:
            SetTopTab(0);
            return true;
        case Qt::Key_Q:
        case Qt::Key_PageUp:
            StepTopTab(-1);
            return true;
        case Qt::Key_E:
        case Qt::Key_PageDown:
        case Qt::Key_Tab:
            StepTopTab(1);
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            RunEditionTab(shelf_ext_tab);
            return true;
        default:
            return key < Qt::Key_F1 || key > Qt::Key_F35;
        }
    }
    if (shelf_stats) {
        // Statistics dashboard: Q/E (L1/R1) switch top tabs, Up/Down move focus between
        // Arc Range (0), Daily Goal (1), and Yearly Goal (2). Left/Right or Enter change the range;
        // on a goal Left/Right go to the other goal and Enter opens its soroban, which then has
        // the keys until it is closed (GoalKey).
        if (GoalKey(key)) {
            return true;
        }
        if (stats_period_open) {
            switch (key) {
            case Qt::Key_Up:
            case Qt::Key_Left:
                stats_range = (stats_range + 3) % 4;
                sounds.Play(Sound::Move);
                update();
                return true;
            case Qt::Key_Down:
            case Qt::Key_Right:
                stats_range = (stats_range + 1) % 4;
                sounds.Play(Sound::Move);
                update();
                return true;
            case Qt::Key_Return:
            case Qt::Key_Enter:
            case Qt::Key_Space:
            case Qt::Key_Escape:
            case Qt::Key_Backspace:
                stats_period_open = false;
                sounds.Play(key == Qt::Key_Escape || key == Qt::Key_Backspace ? Sound::Back : Sound::Select);
                update();
                return true;
            default:
                return true;
            }
        }
        if (stats_focus == 4) {
            const QDate today = QDate::currentDate();
            const QDate first_day = today.addDays(-(today.dayOfWeek() - 1) - 7 * 51);
            switch (key) {
            case Qt::Key_Escape:
            case Qt::Key_Backspace:
                stats_focus = 1;
                sounds.Play(Sound::Back);
                update();
                return true;
            case Qt::Key_Q:
            case Qt::Key_PageUp:
                StepTopTab(-1);
                return true;
            case Qt::Key_E:
            case Qt::Key_PageDown:
            case Qt::Key_Tab:
                StepTopTab(1);
                return true;
            case Qt::Key_Return:
            case Qt::Key_Enter:
            case Qt::Key_Space:
                OpenHistoryDot();
                return true;
            case Qt::Key_Left:
                stats_dot_week = std::max(0, stats_dot_week - 1);
                sounds.Play(Sound::Move);
                update();
                return true;
            case Qt::Key_Right: {
                const int nw = std::min(51, stats_dot_week + 1);
                int nd = stats_dot_day;
                if (first_day.addDays(nw * 7 + nd) > today) {
                    nd = today.dayOfWeek() - 1;
                }
                stats_dot_week = nw;
                stats_dot_day = nd;
                sounds.Play(Sound::Move);
                update();
                return true;
            }
            case Qt::Key_Up:
                if (stats_dot_day <= 0) {
                    stats_focus = 1;
                } else {
                    --stats_dot_day;
                }
                sounds.Play(Sound::Move);
                update();
                return true;
            case Qt::Key_Down: {
                const int nd = std::min(6, stats_dot_day + 1);
                if (first_day.addDays(stats_dot_week * 7 + nd) <= today) {
                    stats_dot_day = nd;
                    sounds.Play(Sound::Move);
                    update();
                }
                return true;
            }
            default:
                return true;
            }
        }
        switch (key) {
        case Qt::Key_Escape:
        case Qt::Key_Backspace:
            SetStats(false);
            return true;
        case Qt::Key_Q:
        case Qt::Key_PageUp:
            StepTopTab(-1);
            return true;
        case Qt::Key_E:
        case Qt::Key_PageDown:
        case Qt::Key_Tab:
            StepTopTab(1);
            return true;
        case Qt::Key_Up:
            if (stats_focus == 1) {
                stats_focus = 0;
            } else if (stats_focus == 2) {
                stats_focus = 1;
            } else if (stats_focus == 3) {
                stats_focus = 0;
            }
            sounds.Play(Sound::Move);
            update();
            return true;
        case Qt::Key_Down:
            if (stats_focus == 0) {
                stats_focus = 1;
            } else if (stats_focus == 1) {
                stats_focus = stats_range != 3 ? 2 : 4;
                if (stats_focus == 4) {
                    stats_dot_week = 51;
                    stats_dot_day = QDate::currentDate().dayOfWeek() - 1;
                }
            } else {
                stats_focus = 4;
                stats_dot_week = 51;
                stats_dot_day = QDate::currentDate().dayOfWeek() - 1;
            }
            sounds.Play(Sound::Move);
            update();
            return true;
        case Qt::Key_Left:
            if (stats_focus == 3) {
                stats_focus = stats_range != 3 ? 2 : 1;
            }
            sounds.Play(Sound::Move);
            update();
            return true;
        case Qt::Key_Right:
            if (stats_focus == 0 || stats_focus == 1 || stats_focus == 2) {
                stats_focus = 3;
            }
            sounds.Play(Sound::Move);
            update();
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            if (stats_focus == 0) {
                stats_period_open = true;
                sounds.Play(Sound::Select);
                update();
            } else if (stats_focus == 1) {
                OpenHistory(History::Games);
            } else if (stats_focus == 2) {
                const int which = stats_range == 0 ? 3 : stats_range == 1 ? 4 : 2;
                OpenGoal(which);
            } else if (stats_focus == 3) {
                OpenGoal(1);
            }
            return true;
        case Qt::Key_F4: {
            const int at = static_cast<int>(shelf_themes.indexOf(shelf_look->key));
            SetShelfTheme(shelf_themes.value((at + 1) % std::max<int>(1, shelf_themes.size())), true);
            sounds.Play(Sound::Tab);
            return true;
        }
        default:
            return true;
        }
    }
    if (shelf_pages) {
        // Two-level navigation matching Android: left rail sections are focused first (Up/Down
        // switches sections); Enter/Right/confirm enters the section's rows, Esc/back returns to
        // the section rail, and back from the rail exits Settings.
        if (!pages_rows && !renaming) {
            switch (key) {
            case Qt::Key_Up:
            case Qt::Key_Down: {
                // Move along the Settings left rail (skipping System).
                const QList<Item> all = Items();
                QList<int> secs;
                for (int i = 0; i < all.size(); ++i) {
                    if (all[i].kind != Item::System && !HiddenItem(all[i])) {
                        secs.append(i);
                    }
                }
                if (!secs.isEmpty()) {
                    // The search field is the first stop, above the sections; round from the last to it.
                    const int count = static_cast<int>(secs.size()) + 1;
                    const int found = find_in_hand ? 0 : static_cast<int>(secs.indexOf(axis_choice)) + 1;
                    const int next = found == 0 && !find_in_hand ? (key == Qt::Key_Up ? count - 1 : 1) : (found + (key == Qt::Key_Up ? count - 1 : 1)) % count;
                    find_in_hand = next == 0;
                    axis_choice = next == 0 ? axis_choice : secs[next - 1];
                    sounds.Play(Sound::Move);
                    Changed();
                    update();
                }
                return true;
            }
            case Qt::Key_Q:
            case Qt::Key_PageUp:
                if (!pages_back) {
                    StepTopTab(-1);
                    return true;
                }
                break;
            case Qt::Key_E:
            case Qt::Key_PageDown:
            case Qt::Key_Tab:
                if (!pages_back) {
                    StepTopTab(1);
                    return true;
                }
                break;
            case Qt::Key_Return:
            case Qt::Key_Enter:
            case Qt::Key_Right:
            case Qt::Key_Space:
                if (find_in_hand) {
                    OpenSearch();
                    return true;
                }
                pages_rows = true;
                sounds.Play(Sound::Select);
                update();
                return true;
            case Qt::Key_Escape:
                SetPages(false);
                return true;
            case Qt::Key_Left:
            case Qt::Key_Backspace:
                return true; // nothing at the left of the sections, and nothing to reset there
            default:
                break;
            }
        } else if (key == Qt::Key_Escape) {
            const QList<Item> all = Items();
            if (!pages_back && HiddenItem(all[std::clamp(axis_choice, 0, static_cast<int>(all.size()) - 1)])) {
                BackToCores(); // a core's options: back to the Cores list they were opened from
                return true;
            }
            pages_rows = false;
            sounds.Play(Sound::Back);
            update();
            return true;
        }
        if (key == Qt::Key_Slash || key == Qt::Key_F) {
            OpenSearch();
            return true;
        }
        const QList<Item> now = Items();
        const Item& page = now[std::clamp(axis_choice, 0, static_cast<int>(now.size()) - 1)];
        if ((key == Qt::Key_F5 || key == Qt::Key_I) && !renaming && page.kind == Item::Consoles && CoreOptionsMode() &&
            cores_panel != nullptr && core_page > 0 && core_page <= consoles.size()) {
            if (const CoreRow* one = cores_panel->RowForConsole(consoles[core_page - 1].key)) {
                sounds.Play(Sound::Select);
                BackToCores();
                cores_panel->OpenDetails(one->id);
                return true;
            }
        }
        const QList<Row> page_rows = Rows(page);
        const int page_row = RowChoice(page);
        const bool look_row = page.kind == Item::Settings && page_row < page_rows.size() && page_rows[page_row].setting >= 0 &&
                              IsSetting(page_rows[page_row].setting, "Look");
        if (look_row && !renaming && (key == Qt::Key_Return || key == Qt::Key_Enter) && OpenPick(page_row)) {
            return true; // every theme at once (choice_picker.h)
        }
        if (look_row && !(renaming && key != Qt::Key_Left && key != Qt::Key_Right) && (key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Return || key == Qt::Key_Enter)) {
            // Look: the next theme, or the one before.
            const int count = std::max<int>(1, shelf_themes.size());
            const int at = static_cast<int>(shelf_themes.indexOf(shelf_look->key));
            SetShelfTheme(shelf_themes.value((at + (key == Qt::Key_Left ? count - 1 : 1)) % count), true);
            sounds.Play(Sound::Move);
            return true;
        }
        if (renaming && (key == Qt::Key_Return || key == Qt::Key_Enter) && page_row < page_rows.size() &&
            !(page.kind == Item::Settings && page.system == QStringLiteral("Developer"))) {
            Rename(page.kind == Item::Settings || page.kind == Item::Dictionaries || page.kind == Item::Scripts || page.kind == Item::Cores || page.kind == Item::Saves || page.kind == Item::Ocr ? page.system : QStringLiteral("Consoles"),
                   page_rows[page_row].title);
            return true;
        }
        if (key == Qt::Key_Q || key == Qt::Key_E || key == Qt::Key_PageUp || key == Qt::Key_PageDown || key == Qt::Key_Tab) {
            // Along the visible Settings pages, round from the last to the first and back.
            QList<int> pages;
            for (int i = 0; i < now.size(); ++i) {
                if (now[i].kind != Item::System && !HiddenItem(now[i])) {
                    pages.append(i);
                }
            }
            if (!pages.isEmpty()) {
                const int count = static_cast<int>(pages.size());
                const int found = static_cast<int>(pages.indexOf(axis_choice));
                const bool back = key == Qt::Key_Q || key == Qt::Key_PageUp;
                if (found < 0) {
                    axis_choice = back ? pages.last() : pages.first();
                } else {
                    axis_choice = pages[(found + (back ? count - 1 : 1)) % count];
                }
                sounds.Play(Sound::Tab);
                Changed();
                update();
            }
            return true;
        }
        if (key != Qt::Key_F4) {
            // What a key does to a row is the window's own (Key); only where
            // it would go along to a console's games it comes round to the pages again.
            shelf_passing = true;
            Key(key);
            shelf_passing = false;
            const QList<Item> items = Items();
            if (items[std::clamp(axis_choice, 0, static_cast<int>(items.size()) - 1)].kind == Item::System) {
                const bool back = key == Qt::Key_Left || key == Qt::Key_Q || key == Qt::Key_PageUp;
                axis_choice = static_cast<int>(items.size()) - 1;
                for (int i = 0; !back && i < items.size(); ++i) {
                    if (items[i].kind != Item::System) {
                        axis_choice = i;
                        break;
                    }
                }
            }
            update();
            return true;
        }
    }
    // The Neo game page's summary: M shows it whole or as it fits; while whole, up and down
    // scroll it and back puts it as it fits.
    if (shelf_stage && IsNeoLayout()) {
        if (key == Qt::Key_M && (neo_about_more || neo_about_full)) {
            ToggleNeoAbout();
            return true;
        }
        if (neo_about_full) {
            switch (key) {
            case Qt::Key_Up:
            case Qt::Key_Down:
                neo_about_first = std::clamp(neo_about_first + (key == Qt::Key_Down ? 1 : -1), 0, neo_about_most);
                update();
                return true;
            case Qt::Key_Escape:
            case Qt::Key_Backspace:
                ToggleNeoAbout();
                return true;
            default:
                break;
            }
        }
    }
    switch (key) {
    case Qt::Key_Left:
        if (!shelf_stage && (shelf_layout == 1 || shelf_layout == 4)) {
            SetShelfSection(shelf_section - 1);
        } else {
            ShelfMove(-1);
        }
        return true;
    case Qt::Key_Right:
        if (!shelf_stage && (shelf_layout == 1 || shelf_layout == 4)) {
            SetShelfSection(shelf_section + 1);
        } else {
            ShelfMove(1);
        }
        return true;
    case Qt::Key_Home:
        ShelfMove(-100000);
        return true;
    case Qt::Key_End:
        ShelfMove(100000);
        return true;
    case Qt::Key_Down:
        if (shelf_stage) {
            OpenBacklog(); // further in: what was read of it
        } else if (shelf_layout == 1 || shelf_layout == 4) {
            ShelfMove(1);
        } else if (shelf_section < ShelfSections().size()) {
            SetShelfSection(shelf_section + 1); // the shelf below
        } else {
            sounds.Play(Sound::Refuse);
        }
        return true;
    case Qt::Key_Up:
        if (shelf_stage) {
            SetStage(false);
        } else if (shelf_layout == 1 || shelf_layout == 4) {
            ShelfMove(-1);
        } else if (shelf_section > 0) {
            SetShelfSection(shelf_section - 1); // the shelf above
        } else {
            SetPages(true); // above every shelf: the settings
        }
        return true;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        if (shelf_stage) {
            SetStage(false);
            return true;
        }
        if (key == Qt::Key_Escape && !pages_back) {
            AskQuit("Library");
            return true;
        }
        return false;
    case Qt::Key_Q:
    case Qt::Key_PageUp:
        if (!shelf_stage) {
            StepTopTab(-1);
        } else {
            SetShelfSection(shelf_section - 1);
        }
        return true;
    case Qt::Key_E:
    case Qt::Key_PageDown:
    case Qt::Key_Tab:
        if (!shelf_stage) {
            StepTopTab(1);
        } else {
            SetShelfSection(shelf_section + 1);
        }
        return true;
    case Qt::Key_M:
        if (!shelf_stage && !TheEdition().music.command.isEmpty()) {
            RunMusic();
            return true;
        }
        return false;
    case Qt::Key_F:
        if (shelf_stage) {
            FindArt(); // the title in hand's box art, where it lacks some
        } else {
            SearchGames();
        }
        return true;
    case Qt::Key_Slash:
        if (!shelf_stage) {
            SearchGames();
        }
        return true;
    case Qt::Key_Delete:
        // The game in hand, on its page or on the shelf.
        if (shelf_stage || shelf_choice < ShelfTitles().size()) {
            AskRemoveTitle();
            return true;
        }
        return false;
    case Qt::Key_S:
        if (!shelf_stage) {
            shelf_sorting = !shelf_sorting;
            sounds.Play(shelf_sorting ? Sound::Select : Sound::Back);
            update();
        }
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        // On the shelf it opens the title (or adds one, on the last spine); on its stage it plays.
        if (!shelf_stage && shelf_layout == 3 && neo_active < 0) {
            if (!ShelfTitles().isEmpty()) {
                NeoSelectShelf(0, true);
            } else {
                ShelfPlay();
            }
            return true;
        }
        if (shelf_stage || shelf_choice >= ShelfTitles().size()) {
            ShelfPlay();
        } else {
            SetStage(true);
        }
        return true;
    case Qt::Key_F4: {
        const int at = static_cast<int>(shelf_themes.indexOf(shelf_look->key));
        SetShelfTheme(shelf_themes.value((at + 1) % std::max<int>(1, shelf_themes.size())), true);
        sounds.Play(Sound::Tab);
        return true;
    }
    default:
        return false; // F2, F5, F11, Escape: the window's own (Key)
    }
}

bool HomeWindow::ShelfClick(const QPointF& at, bool held) {
    if (history.open) {
        return HistoryClick(at);
    }
    if (wizard_on) {
        return WizardPress(at);
    }
    // What is drawn last lies on top: its hit is asked first.
    const QList<Hit> hits(shelf_hits.crbegin(), shelf_hits.crend());
    if (shelf_stats && goal_open != 0) {
        // The open soroban: a bead pushes itself and those before it to the bar, a rod is taken
        // in hand, and a click anywhere else keeps what the beads say.
        const GoalAbacus::Kind& kind = goal_open == 1 ? GoalAbacus::Daily
                                     : goal_open == 3 ? GoalAbacus::Weekly
                                     : goal_open == 4 ? GoalAbacus::Monthly
                                                      : GoalAbacus::Yearly;
        for (const Hit& hit : hits) {
            if (!hit.area.contains(at) || (hit.kind != 24 && hit.kind != 25)) {
                continue;
            }
            if (hit.kind == 25) {
                goal_rod = std::clamp(hit.index, 0, 2);
            } else {
                const int rod = std::clamp(hit.index / 8, 0, 2), slot = hit.index % 8;
                const int digit = GoalAbacus::Digits(kind, goal_draft)[static_cast<std::size_t>(rod)];
                const bool five = kind.rods[static_cast<std::size_t>(rod)].heaven && digit >= 5;
                const int ones = kind.rods[static_cast<std::size_t>(rod)].heaven ? digit % 5 : digit;
                goal_rod = rod;
                if (slot == 0) {
                    goal_draft = GoalAbacus::WithDigit(kind, goal_draft, rod, five ? digit - 5 : digit + 5);
                } else {
                    goal_draft = GoalAbacus::WithDigit(kind, goal_draft, rod, (five ? 5 : 0) + (slot - 1 < ones ? slot - 1 : slot));
                }
            }
            sounds.Play(Sound::Move);
            update();
            return true;
        }
        CloseGoal(true);
        return true;
    }
    for (const Hit& hit : hits) {
        if (hit.area.contains(at)) {
            if (hit.kind == 10 && hit.index < 0) {
                SetPages(true);
            } else if (hit.kind == 10) {
                if (hit.index != shelf_section) {
                    SetShelfSection(hit.index);
                }
            } else if (hit.kind == 11) {
                Key(hit.index); // a key along the foot, as if pressed
            } else if (hit.kind == 12 || hit.kind == 14) {
                SortPress(hit.index, hit.kind == 14);
            } else if (hit.kind == 13) {
                ShelfKey(Qt::Key_S);
            } else if (hit.kind == 5 && renaming && hit.index == axis_choice) {
                Rename(QStringLiteral("Page"), Items()[hit.index].label);
            } else if (hit.kind == 5) {
                CloseSearch();
                axis_choice = hit.index;
                pages_rows = false; // the section shown, its rows not yet entered
                sounds.Play(Sound::Tab);
                update();
            } else if (hit.kind == 6 || hit.kind == 15 || hit.kind == 16 || hit.kind == ResetHit) {
                // A click takes a row at once, as Enter does on the row in hand; on the arrows
                // beside a number, as left and right do; on RESET, as Backspace does.
                const QList<Item> items = Items();
                RowChoice(items[axis_choice]) = hit.index;
                pages_seen_row = hit.index; // chosen where it stands: the list does not jump to it
                pages_rows = true;          // a click on a row goes into the rows
                const int arrow = hit.kind == 15 ? Qt::Key_Left : Qt::Key_Right;
                ShelfKey(hit.kind == 6 ? Qt::Key_Return : hit.kind == ResetHit ? Qt::Key_Backspace : arrow);
                if (held && (hit.kind == 15 || hit.kind == 16)) {
                    HoldArrow(arrow);
                }
                update();
            } else if (hit.kind == SearchHit) {
                if (find_text.isNull()) {
                    OpenSearch();
                }
            } else if (hit.kind == 18) {
                pages_drag = 2;
                pages_drag_area = hit.area;
                PagesDrag(at);
            } else if (hit.kind == 20) {
                SetTopTab(hit.index);
            } else if (hit.kind == 28) {
                RunEditionTab(hit.index);
            } else if (hit.kind == 21) {
                stats_focus = 0;
                stats_range = (stats_range + 1) % 4;
                sounds.Play(Sound::Move);
                update();
            } else if (hit.kind == 27) {
                stats_focus = 1;
                OpenHistory(History::Games);
            } else if (hit.kind == 26) {
                stats_focus = 4;
                stats_dot_week = hit.index / 7;
                stats_dot_day = hit.index % 7;
                OpenHistoryDot();
            } else if (hit.kind == -1) {
                return true;
            } else if (hit.kind == 22) {
                OpenGoal(hit.index);
            } else if (hit.kind == 23) {
                AskQuit("top bar");
            } else if (hit.kind == 24) {
                OpenBacklog();
            } else if (hit.kind == 19) {
                const QList<FoundSetting> found = FoundSettings(find_text);
                if (hit.index < found.size()) {
                    GoToFound(found[hit.index]);
                    sounds.Play(Sound::Select);
                }
            } else if (hit.kind == 7) {
                SetPages(false);
            } else if (hit.kind == 4) {
                SetStage(false);
            } else if (hit.kind == 3) {
                ShelfPlay();
            } else if (hit.kind == 47) {
                sounds.Play(Sound::Select);
                save_session_audio();
            } else if (hit.kind == 48) {
                sounds.Play(Sound::Select);
                save_session_log();
            } else if (hit.kind == 46) {
                TryHooksOf(ShelfTitles().value(hit.index).game.id);
            } else if (hit.kind == 30) {
                FindArt();
            } else if (hit.kind == 31) {
                ToggleNeoAbout();
            } else if (hit.kind == 32) {
                BackToCores();
            } else if (hit.kind == 33) {
                // The core's own page: install, update, roll back, licences, games.
                if (cores_panel && core_page > 0 && core_page <= consoles.size()) {
                    if (const CoreRow* one = cores_panel->RowForConsole(consoles[core_page - 1].key)) {
                        sounds.Play(Sound::Select);
                        BackToCores();
                        cores_panel->OpenDetails(one->id);
                    }
                }
            } else if (hit.kind == 29) {
                shelf_choice = hit.index;
                SetStage(true);
            } else if (hit.kind == 36 || hit.kind == 37) {
                // The keys under a game page's play key (PaintGameKeys): its backlog, or off the shelf.
                if (hit.index >= 0 && hit.index < ShelfTitles().size()) {
                    shelf_choice = hit.index;
                }
                if (hit.kind == 36) {
                    OpenBacklog();
                } else {
                    AskRemoveTitle();
                }
            } else if (hit.kind == 38) {
                // The game page's RESUME FROM LAST STATE: the game started from its resume state.
                const QList<ShelfTitle>& titles = ShelfTitles();
                if (hit.index >= 0 && hit.index < titles.size() && saves_panel != nullptr) {
                    shelf_choice = hit.index;
                    sounds.Play(Sound::Select);
                    if (!saves_panel->PlayResume(titles[hit.index].game.path)) {
                        Say(QStringLiteral("Couldn't find the resume state"));
                    }
                }
            } else if (hit.kind == 43) {
                const QList<ShelfTitle>& titles = ShelfTitles();
                if (hit.index >= 0 && hit.index < titles.size() && jiten_status) {
                    shelf_choice = hit.index;
                    sounds.Play(Sound::Select);
                    const Game& game = titles[hit.index].game;
                    jiten_status(JitenDeckOf(game.id), ShelfTitleOf(game.id, game.title));
                }
            } else if (hit.kind == 35) {
                // The game page's REMOVE: the same question as Delete.
                AskRemoveTitle();
            } else if (hit.kind == 34) {
                // Shelf Neo's panel: the game's own settings, on its core's options page.
                const QList<ShelfTitle>& titles = ShelfTitles();
                if (hit.index >= 0 && hit.index < titles.size()) {
                    const QString id = titles[hit.index].game.id;
                    const QString key = ConsoleKeyOfGame(id);
                    if (!key.isEmpty()) {
                        sounds.Play(Sound::Select);
                        SetPages(true);
                        ShowGameSettings(key, id);
                    }
                }
            } else if (shelf_layout == 3 && hit.kind == 1) {
                if (neo_active == hit.index && neo_spines.value(hit.index).pull > 0.25) {
                    ShelfKey(Qt::Key_Return);
                } else {
                    NeoSelectShelf(hit.index, true);
                }
            } else if (shelf_layout == 5 && hit.kind == 1) {
                if (hit.index == shelf_choice) {
                    ShelfKey(Qt::Key_Return);
                } else {
                    const int total = static_cast<int>(ShelfTitles().size()) + AddSpine();
                    int d = (hit.index - shelf_choice) % std::max(1, total);
                    if (d > total / 2) {
                        d -= total;
                    }
                    if (d < -total / 2) {
                        d += total;
                    }
                    ShelfMove(d);
                }
            } else if (hit.index == shelf_choice) {
                ShelfKey(Qt::Key_Return);
            } else {
                ShelfMove(hit.index - shelf_choice);
            }
            return true;
        }
    }
    return false;
}

void HomeWindow::ShelfStep() {
    const QString minute = QTime::currentTime().toString(QStringLiteral("HH:mm"));
    if ((tracker_asked == 0 || clock.elapsed() - tracker_asked > 5 * 60 * 1000) && clock.elapsed() - tracker_looked >= 1000) {
        tracker_looked = clock.elapsed(); // it reads the settings, also when no tracker is set
        TrackerAsk();
    }
    WizardStep();
    if (StepRail()) {
        update();
    }
    if (std::fabs(pages_at - (shelf_pages ? 1 : 0)) > 0.001 || std::fabs(stats_at - (shelf_stats ? 1 : 0)) > 0.001 ||
        std::fabs(ext_at - (shelf_ext_tab >= 0 ? 1 : 0)) > 0.001 ||
        std::fabs(wizard_at - (wizard_on ? 1 : 0)) > 0.001 ||
        std::fabs(stats_range_at - stats_range) > 0.001) {
        update();
    }
    if (shelf_busy || goal_open != 0 || clock.elapsed() - goal_kept_ms < 700) {
        update();
    }
    // The background moves only in the window in use: behind another program (a game read by OCR,
    // a browser) it would redraw the whole page for nothing.
    const bool in_use = !playing_game && running.isEmpty() && isVisible() && !isMinimized() && isActiveWindow();
    // A part of the page, given on the sheet, drawn again.
    const auto update_part = [this](const QRectF& part) {
        const double fit = std::min(width() / SheetW, height() / SheetH);
        update(QRectF((width() - SheetW * fit) / 2 + part.x() * fit, (height() - SheetH * fit) / 2 + part.y() * fit, part.width() * fit, part.height() * fit).toAlignedRect());
    };
    // The case in front sways slowly, by less than a pixel in a twentieth of a second at 1080p:
    // that is how often it is drawn again, and only it.
    if (in_use && NeoSwaying() && clock.elapsed() - neo_sway_last_ms >= 46) {
        neo_sway_last_ms = clock.elapsed();
        update_part(neo_sway_area);
    }
    if (dots_on && !ReaderUi::ReducedMotion() && in_use) {
        const qint64 now_ms = clock.elapsed();
        if (now_ms - dots_last_ms >= 32) { // ~30 fps cap to keep PC CPU usage negligible
            dots_last_ms = now_ms;
            update();
        }
    }
    bool lifting = false;
    for (auto lift = spine_lift.cbegin(); lift != spine_lift.cend(); ++lift) {
        const double to = ShelfHovered(1, lift.key()) && lift.key() != shelf_choice && !shelf_stage ? 1 : 0;
        lifting = lifting || std::fabs(lift.value() - to) > 0.002;
    }
    const bool moving = !playing_game && running.isEmpty() &&
                        (std::fabs(shelf_at - shelf_choice) > 0.001 || std::fabs(stage_at - (shelf_stage ? 1 : 0)) > 0.001 || lifting ||
                         lift_t < 0.999 || std::fabs(floor_at - shelf_section) > 0.001 || FlowMoving()
                         || NeoMoving()
                        );
    if ((minute != shelf_minute || moving) && isVisible() && !isMinimized()) {
        update();
    }
}

void HomeWindow::ToggleNeoAbout() {
    neo_about_full = !neo_about_full;
    neo_about_first = 0;
    sounds.Play(neo_about_full ? Sound::Select : Sound::Back);
    update();
}

void HomeWindow::SetStage(bool on) {
    if (on && shelf_choice >= ShelfTitles().size()) {
        return; // the spine that adds a title has no stage
    }
    neo_about_full = false;
    if (shelf_stage != on) {
        if (on && IsNeoLayout()) {
            neo_fly_center = neo_origin_center;
            neo_fly_scale = std::clamp(neo_origin_h / 420.0, 0.35, 1.05);
            neo_fly_yaw = neo_origin_yaw;
            NeoPrepareStageBlur();
        }
        shelf_stage = on;
        sounds.Play(on ? Sound::Select : Sound::Back);
        update();
    }
}

void HomeWindow::PaintShelf(const QRect& part) {
    const ShelfLook& l = *shelf_look;
    ShelfTitles();
    frame_lists.on = true;
    const auto lists_end = qScopeGuard([this] { frame_lists = {}; });
    // Advance shelf animations using real elapsed wall-clock time so slow hardware drops frames
    // rather than stretching animation duration. The previous 50 ms cap fell back to 1/60 s,
    // causing slow frames (e.g., 100 ms) to stretch 330 ms tab transitions to 2 seconds.
    // On the first frame after being idle, step by the smoothed frame cost (frame_cost) instead
    // of total idle time so the start of a glide is not skipped.
    const double since = shelf_clock.isValid() ? shelf_clock.nsecsElapsed() / 1e9 : 0;
    const bool moved = shelf_gliding || shelf_busy || FlowMoving()
                       || NeoMoving()
        ; // as the last frame left it
    const double dt = ShelfTimeStep(since, moved, frame_cost);
    shelf_clock.restart();
    shelf_gliding = false;
    const bool still = ReaderUi::ReducedMotion();
    // `snap`: how near its end a glide is put there. A whole page that comes or goes is there
    // at a fiftieth: the rest of its way cannot be seen, and both pages were drawn for it.
    const auto glide = [&](double& at, double to, double time, double snap = 0.002) {
        at = still || std::fabs(to - at) < snap ? to : at + (to - at) * (1 - std::exp(-dt / time));
        shelf_gliding = shelf_gliding || at != to;
    };
    glide(shelf_at, shelf_choice, ShelfGlide);
    glide(stage_at, shelf_stage ? 1 : 0, 0.085, 0.02);
    glide(pages_at, shelf_pages ? 1 : 0, 0.085, 0.02);
    glide(stats_at, shelf_stats ? 1 : 0, 0.085, 0.02);
    glide(ext_at, shelf_ext_tab >= 0 ? 1 : 0, 0.085, 0.02);
    glide(stats_range_at, static_cast<double>(stats_range), 0.075);
    if (dots_on && !still) {
        dots_time += std::min(since, 0.1) * 0.8; // the dots drift by the clock too
        tea_time += std::min(since, 0.1);
    }
    glide(wizard_at, wizard_on ? 1 : 0, 0.085, 0.02);
    glide(lift_t, 1, 0.075);
    glide(floor_at, shelf_section, 0.06);
    StepFlow(dt);
    if (!still) {
        neo_breathe += std::min(since, 0.1) * 1.85; // by the clock, however seldom the case is drawn
    }
    NeoStep(dt);
    // What comes and goes softly under the pointer; what was not drawn last time goes.
    shelf_busy = false;
    for (auto one = eased.begin(); one != eased.end();) {
        const double to = one->to && one->seen == ease_frame ? 1 : 0;
        glide(one->at, to, 0.045);
        shelf_busy = shelf_busy || one->at != to;
        one = one->at == 0 && to == 0 ? eased.erase(one) : std::next(one);
    }
    ++ease_frame;
    glide(pages_first_at, pages_first, 0.05);
    glide(page_t, 1, 0.07);
    glide(wizard_t, 1, 0.07);
    shelf_busy = shelf_busy || pages_first_at != pages_first || page_t != 1 || wizard_t != 1;
    shelf_dt = dt;
    shelf_still = still;
    if (lift_t >= 1) {
        lift_old = QImage();
    }
    // The lift: what leaves goes most of its way in the first part, what comes eases in after it.
    const double leave = std::clamp(lift_t / 0.45, 0.0, 1.0);
    const double come = std::clamp((lift_t - 0.2) / 0.8, 0.0, 1.0);
    shelf_shift = lift_old.isNull() ? 0 : 64 * lift_dir * (1 - come) * (1 - come);
    shelf_fade = lift_old.isNull() ? 1 : come;
    // A closed spine under the pointer is drawn a little out of the shelf, as a finger would.
    if (shelf_hover_kind == 1 && !spine_lift.contains(shelf_hover_index)) {
        spine_lift.insert(shelf_hover_index, 0);
    }
    for (auto lift = spine_lift.begin(); lift != spine_lift.end();) {
        glide(lift.value(), ShelfHovered(1, lift.key()) && lift.key() != shelf_choice && !shelf_stage ? 1 : 0, 0.07);
        lift = lift.value() == 0 && !ShelfHovered(1, lift.key()) ? spine_lift.erase(lift) : std::next(lift);
    }

    QPainter p(this);
    if (part != rect()) {
        p.setClipRect(part); // told to the painter too, so that what is outside is not prepared
    }
    const double fit = std::min(width() / SheetW, height() / SheetH);
    // An open game page's own backdrop covers the whole window: nothing is drawn under it.
    const bool covered = IsNeoLayout() && shelf_stage && neo_stage_p >= 1.0 && !neo_stage_bg.isNull() && pages_at <= 0 && stats_at <= 0 &&
                         ext_at <= 0 && wizard_at <= 0 && SheetW * fit >= width() - 0.01 && SheetH * fit >= height() - 0.01;
    if (!covered) {
        p.fillRect(rect(), l.ground);
        PaintTeaCheck(p);
    }
    p.translate((width() - SheetW * fit) / 2, (height() - SheetH * fit) / 2);
    p.scale(fit, fit);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    if (!covered && background == QStringLiteral("dots")) {
        PaintDotMatrix(p, stats_at > 0.35);
    }
    shelf_minute = QTime::currentTime().toString(QStringLiteral("HH:mm"));
    shelf_hits.clear();
    neo_sway_area = QRectF();
    // The shelf goes up and out as the stage comes up into its place; top-level tabs
    // (Library, Statistics, Settings) slide horizontally left and right.
    // The wizard that adds a title comes over whichever of them it was opened from.
    const double behind = 1 - wizard_at;
    const double over = std::min(1.0, pages_at + stats_at + ext_at);
    const double under = (1 - over) * behind;
    const double tab_slide = 56.0;
    const bool lib_target = !shelf_pages && !shelf_stats && shelf_ext_tab < 0;
    const double lib_dx = (lib_target ? 1.0 : -1.0) * tab_dir * tab_slide * over;
    const bool neo_stage_active = IsNeoLayout() && (shelf_stage || neo_stage_p > 0.002);
    const double neo_bg_hide = neo_stage_active ? std::clamp(neo_stage_p, 0.0, 1.0) : stage_at;
    // The library with the game page over it, at `alpha`, slid by `dx`.
    const auto paint_library = [&](QPainter& p, double alpha, double dx) {
        if (neo_bg_hide < 0.999 && alpha > 0.001) {
            p.save();
            if (neo_stage_active) {
                p.setOpacity((1.0 - neo_bg_hide * 0.65) * alpha);
            } else {
                p.setOpacity((1 - stage_at) * alpha);
                p.translate(0, -14 * stage_at);
            }
            tab_body_dx = dx;
            if (!lift_old.isNull() && leave < 1) {
                p.save();
                // The case stage changes console with left and right: what was there goes sideways.
                const bool sideways = shelf_layout == 1 || shelf_layout == 4;
                p.setClipRect(sideways ? QRectF(0, 66, SheetW, 578) : QRectF(0, 66, ShelfRight - FloorColumn + 1, 578));
                p.setOpacity(p.opacity() * (1 - leave));
                if (sideways) {
                    p.translate(tab_body_dx - 120 * lift_dir * leave * (2 - leave), 0);
                } else {
                    p.translate(tab_body_dx, -64 * lift_dir * leave * (2 - leave));
                }
                p.drawImage(QRectF(0, 0, SheetW, SheetH), lift_old, QRectF(0, 0, lift_old.width(), lift_old.height()));
                p.restore();
            }
            PaintShelfBody(p);
            tab_body_dx = 0;
            p.restore();
        }
        if (neo_stage_active && alpha > 0.001) {
            if (neo_stage_p > 0.5) {
                shelf_hits.clear();
            }
            p.save();
            p.setOpacity(alpha);
            p.translate(dx, 0);
            PaintNeoStage(p);
            p.restore();
        } else if (stage_at > 0.001 && alpha > 0.001) {
            if (stage_at > 0.5) {
                shelf_hits.clear(); // the stage's own
            }
            p.save();
            p.setOpacity(stage_at * alpha);
            p.translate(dx, 18 * (1 - stage_at));
            PaintStage(p);
            p.restore();
        }
    };
    // The settings pages, Statistics, or an edition launcher tab, at `alpha`, slid by `dx`.
    const auto paint_tab = [&](QPainter& p, int which, double alpha, double dx) {
        p.save();
        p.setOpacity(alpha);
        tab_body_dx = dx;
        if (which == 1) {
            PaintPages(p);
        } else if (which == 2) {
            PaintStats(p);
        } else {
            PaintExtTab(p);
        }
        tab_body_dx = 0;
        p.restore();
    };
    // A change of tab: each page that comes or goes is drawn once, as it stands, into a picture
    // at the screen's pixels, and only the pictures are faded and slid until the change ends.
    // Drawn again every frame, two whole pages (and in Flow Neo every case of the ring, whose
    // picture at rest cannot slide) made each frame of the change cost two to five frames at
    // rest, so a slower machine showed it in a few steps. What moves inside a page stands still
    // for that third of a second. The foot (from FootTop down) stays where it is, as when drawn.
    const bool tab_change = pages_at != (shelf_pages ? 1 : 0) || stats_at != (shelf_stats ? 1 : 0) || ext_at != (shelf_ext_tab >= 0 ? 1 : 0);
    constexpr double FootTop = 640;
    const double dpr = devicePixelRatioF();
    const QSize sheet_pixels(static_cast<int>(std::ceil(SheetW * fit * dpr)), static_cast<int>(std::ceil(SheetH * fit * dpr)));
    const auto make_picture = [&](int which, const auto& paint) {
        TabPicture& one = tab_pictures[which];
        one.image = QImage(sheet_pixels, QImage::Format_ARGB32_Premultiplied);
        one.image.setDevicePixelRatio(dpr);
        one.image.fill(Qt::transparent);
        QPainter q(&one.image);
        q.scale(fit, fit);
        q.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
        const QList<Hit> kept = shelf_hits;
        shelf_hits.clear();
        paint(q);
        one.hits = shelf_hits;
        shelf_hits = kept;
    };
    const auto put_picture = [&](const TabPicture& one, double alpha, double dx) {
        // Copied whole device pixels to whole device pixels: the quick way, with no resampling.
        const QPointF origin = p.worldTransform().map(QPointF(0, 0));
        const double step = 1.0 / dpr;
        const auto snap = [&](double x) { return std::round(x * dpr) / dpr; };
        const double foot = std::round(FootTop * fit * dpr);
        const double shift = snap(dx * fit);
        p.save();
        p.resetTransform();
        p.setOpacity(alpha);
        p.drawImage(QPointF(snap(origin.x()) + shift, snap(origin.y())), one.image, QRectF(0, 0, one.image.width(), foot));
        p.drawImage(QPointF(snap(origin.x()), snap(origin.y()) + foot * step), one.image,
                    QRectF(0, foot, one.image.width(), one.image.height() - foot));
        p.restore();
        for (Hit hit : one.hits) {
            if (hit.area.top() < FootTop) {
                hit.area.translate(dx, 0);
            }
            shelf_hits.append(hit);
        }
    };
    const double alphas[4] = {under, pages_at * behind, stats_at * behind, ext_at * behind};
    if (!tab_change) {
        for (TabPicture& one : tab_pictures) {
            one = TabPicture();
        }
    } else {
        // The pictures still missing, the pages that leave first: a page that comes waits for the
        // next frame when another was drawn in this one, so that no frame draws two pages (on a
        // slow machine the first frame of a change took both, and the rest of it a few steps).
        const bool leaving[4] = {shelf_pages || shelf_stats || shelf_ext_tab >= 0, !shelf_pages, !shelf_stats, shelf_ext_tab < 0};
        int order[4] = {0, 1, 2, 3};
        std::stable_sort(std::begin(order), std::end(order), [&](int a, int b) { return leaving[a] > leaving[b]; });
        bool made = false;
        for (const int which : order) {
            const TabPicture& one = tab_pictures[which];
            if (alphas[which] <= 0.001 || one.image.size() == sheet_pixels || (made && !leaving[which])) {
                continue;
            }
            if (which == 0) {
                make_picture(0, [&](QPainter& q) { paint_library(q, 1, 0); });
            } else {
                make_picture(which, [&](QPainter& q) { paint_tab(q, which, 1, 0); });
            }
            made = true;
        }
    }
    const auto ready = [&](int which) { return tab_pictures[which].image.size() == sheet_pixels; };
    if (!tab_change) {
        paint_library(p, under, lib_dx);
    } else if (under > 0.001 && ready(0)) {
        put_picture(tab_pictures[0], under, lib_dx);
    }
    for (const int which : {1, 2, 3}) {
        const double at = which == 1 ? pages_at : which == 2 ? stats_at : ext_at;
        const bool shown = which == 1 ? shelf_pages : which == 2 ? shelf_stats : shelf_ext_tab >= 0;
        if (at <= 0.001 || behind <= 0.001) {
            continue;
        }
        if (at > 0.5) {
            shelf_hits.clear();
        }
        const double dx = (shown ? 1.0 : -1.0) * tab_dir * tab_slide * (1 - at);
        if (!tab_change) {
            paint_tab(p, which, alphas[which], dx);
        } else if (ready(which)) {
            put_picture(tab_pictures[which], alphas[which], dx);
        }
    }
    // Pinned top header across Library / Statistics / Settings / edition tabs (never slides horizontally).
    const double header_sub = neo_stage_active ? neo_stage_p : stage_at;
    const double header_alpha = behind * (1.0 - header_sub * (1.0 - over));
    if (header_alpha > 0.001) {
        const int active_tab = ActiveTopTab();
        QString right_note;
        if (active_tab == 0) {
            const int count = ShelfOwned();
            right_note = QStringLiteral("%1 %2 · ").arg(count).arg(count == 1 ? QStringLiteral("GAME") : QStringLiteral("GAMES"));
        } else if (active_tab == 2 && renaming) {
            right_note = QStringLiteral("RENAMING · CLICK A ROW OR PRESS ENTER · ");
        }
        p.save();
        p.setOpacity(header_alpha);
        PaintTopTabs(p, active_tab, right_note);
        p.restore();
    }
    if (wizard_at > 0.001 && wizard) {
        if (wizard_at > 0.5) {
            shelf_hits.clear();
        }
        p.save();
        p.setOpacity(wizard_at);
        p.translate(0, 18 * (1 - wizard_at));
        PaintWizard(p);
        p.restore();
    } else if (!shelf_pages && !shelf_stats && shelf_ext_tab < 0 && notice.isEmpty()) {
        // Show ongoing background downloads (cores or dictionaries started in Setup, the scripts of
        // the games found) or missing essentials on an empty library without cluttering the shelf.
        const CoreWork cw = cores != nullptr ? cores->Work() : CoreWork{};
        const DictionaryWork dw = dictionaries != nullptr ? dictionaries->Work() : DictionaryWork{};
        const ScriptWork sw = FoundScriptWork();
        const bool busy_work = cw.busy || dw.busy || sw.busy;
        const QFont foot_font = ShelfFont(l.mono, 9.5, 0.14);
        if (busy_work) {
            const QString doing = cw.busy ? (cw.doing.isEmpty() ? QStringLiteral("INSTALLING CORES") : cw.doing.toUpper())
                                  : dw.busy ? (dw.doing.isEmpty() ? QStringLiteral("DOWNLOADING DICTIONARIES") : dw.doing.toUpper())
                                            : sw.doing.toUpper();
            const qint64 done = cw.busy ? cw.done : dw.busy ? dw.done : sw.done;
            const qint64 total = cw.busy ? cw.total : dw.busy ? dw.total : sw.total;
            const double text_w = Put(p, foot_font, ShelfLeft, 676, doing, l.ink);
            const QRectF track(ShelfLeft + text_w + 14, 670, 140, 3);
            p.fillRect(track, Faded(l.muted, 0.35));
            if (total > 0) {
                const double share = std::clamp(static_cast<double>(done) / static_cast<double>(total), 0.0, 1.0);
                p.fillRect(QRectF(track.left(), track.top(), track.width() * share, track.height()), l.accent);
            } else {
                const double along = shelf_still ? 0.35 : std::fmod(static_cast<double>(QDateTime::currentMSecsSinceEpoch() % 1400) / 1400.0, 1.0);
                const double piece = track.width() * 0.3;
                const double left = track.left() - piece + (track.width() + piece) * along;
                p.fillRect(QRectF(left, track.top(), piece, track.height()).intersected(track), l.accent);
                shelf_busy = shelf_busy || !shelf_still;
            }
        } else if (library.games.isEmpty() && ReadingMode()) {
            QStringList missing;
            if (cores != nullptr) {
                int installed_cores = 0;
                for (const CoreRow& row : cores->Cores()) {
                    installed_cores += row.installed ? 1 : 0;
                }
                if (installed_cores == 0) {
                    missing.append(QStringLiteral("NO CORES INSTALLED"));
                }
            }
            if (setting_value && setting_value(QStringLiteral("Dictionaries")).startsWith(QStringLiteral("NONE"))) {
                missing.append(QStringLiteral("NO DICTIONARIES"));
            }
            if (!missing.isEmpty()) {
                Put(p, foot_font, ShelfLeft, 676, missing.join(QStringLiteral(" · ")) + QStringLiteral("  ·  SETTINGS › ABOUT › RUN SETUP AGAIN"), l.muted);
            }
        }
    }
    if (history.open) {
        PaintHistory(p);
    }
    // The program's version, small in the corner under everything's foot: never a hit.
    {
        const QFont face = ShelfFont(shelf_look->mono, 8.5, 0.14);
        p.save();
        p.setOpacity(p.opacity() * 0.7);
        Put(p, face, SheetW - 14, SheetH - 10, QStringLiteral(FUROSHIKI_VERSION).toUpper(), shelf_look->muted, 1);
        p.restore();
    }
}

void HomeWindow::PaintTeaCheck(QPainter& p) {
    const QByteArray key = BackgroundShown().toLatin1();
    const double seconds = shelf_still ? -1 : tea_time;
    Tea::Flavour tea{};
    if (!Tea::Resolve(key.constData(), seconds, &tea)) {
        return;
    }
    // Over the whole window, from its own corner: the sheet may be letterboxed in it.
    const bool light = shelf_look->ground.lightness() > 140;
    const double ratio = devicePixelRatioF();
    const double fit = std::min(width() / SheetW, height() / SheetH);
    const double top = (height() - SheetH * fit) / 2;
    const double page = std::max({pages_at, stats_at, wizard_at, stage_at});
    const double side = Tea::Side * fit;
    const auto colour = [light](const Tea::Colour& of, bool is_back) {
        const Tea::Colour shown = Tea::Shown(of, light, is_back);
        return QColor(shown.red, shown.green, shown.blue);
    };
    QColor front = colour(tea.front, false), back = colour(tea.back, true);
    const double strength = light ? Tea::LightStrength : Tea::DarkStrength;
    // The edges on the screen's own pixels, so that tiles meet without a seam and without smoothing.
    const auto snap = [ratio](double at) { return std::round(at * ratio) / ratio; };
    for (int row = 0; row * side < height(); ++row) {
        const double cy = (row + 0.5) * side;
        for (int column = row % 2; column * side < width(); column += 2) {
            const double cx = (column + 0.5) * side;
            const double fade = Tea::Fade(cx / width(), cy / height());
            if (fade <= 0) {
                break; // it only gets fainter to the right
            }
            const Tea::Face face = Tea::At(column, row, seconds);
            const double alpha = fade * strength * Tea::Behind((cy - top) / fit, page);
            if (alpha < 0.012) {
                continue;
            }
            QColor& ink = face.back ? back : front;
            ink.setAlphaF(static_cast<float>(alpha));
            const double half = side * face.width / 2;
            const double x1 = snap(cx - half), x2 = std::max(snap(cx + half), x1 + 1 / ratio);
            const double y1 = snap(row * side), y2 = snap((row + 1) * side);
            p.fillRect(QRectF(x1, y1, x2 - x1, y2 - y1), ink);
        }
    }
}

void HomeWindow::PaintDotMatrix(QPainter& p, bool clear_stats_band) {
    // Where the dots are and how bright is worked out at up to 30 FPS; each is drawn from a sprite of
    // its size, where ~1,900 vector circles every frame cost ~16 ms at 2560x1440.
    const ShelfLook& l = *shelf_look;
    const bool white_dots = l.key == QStringLiteral("mono") || l.key == QStringLiteral("nocturne");
    const QColor dot_rgb = white_dots ? l.ink : l.accent;
    const double base_bright = l.key == QStringLiteral("nocturne") ? 0.84 : (l.ground.lightness() > 140 ? 0.36 : 0.48);
    const QTransform& world = p.worldTransform();
    const double scale = world.m11() * devicePixelRatioF();
    const QSize pixels(static_cast<int>(std::ceil(SheetW * scale)), static_cast<int>(std::ceil(SheetH * scale)));
    const QString key = QStringLiteral("%1 %2 %3 %4x%5 %6").arg(l.key).arg(dots_mode).arg(clear_stats_band).arg(pixels.width()).arg(pixels.height()).arg(dot_rgb.rgba());
    // dots_time goes on at 0.8 of the clock: a thirtieth of a second is 0.8 / 30 of it.
    const bool stale = key != dots_layer_key || std::fabs(dots_time - dots_layer_time) >= 0.8 / 30 - 1e-6;
    if (stale && pixels.width() > 0 && pixels.height() > 0) {
        dots_layer_key = key;
        dots_layer_time = dots_time;
        // A dot of each size, in the dots' colour, drawn once for this scale.
        constexpr int Sizes = 32;
        constexpr double Smallest = 0.8, Largest = 3.1;
        const QString sprites_key = QStringLiteral("%1 %2").arg(scale).arg(dot_rgb.rgba());
        if (sprites_key != dot_sprites_key) {
            dot_sprites_key = sprites_key;
            dot_sprites.clear();
            for (int i = 0; i < Sizes; ++i) {
                const double radius = (Smallest + (Largest - Smallest) * i / (Sizes - 1)) * scale;
                const int side = static_cast<int>(std::ceil(radius * 2 + 2));
                QImage sprite(side, side, QImage::Format_ARGB32_Premultiplied);
                sprite.fill(Qt::transparent);
                QPainter s(&sprite);
                s.setRenderHint(QPainter::Antialiasing);
                s.setPen(Qt::NoPen);
                s.setBrush(QColor(dot_rgb.red(), dot_rgb.green(), dot_rgb.blue()));
                s.drawEllipse(QPointF(side / 2.0, side / 2.0), radius, radius);
                dot_sprites.append(sprite);
            }
        }
        dots.clear();
        const double t = dots_time;
        const double step = 22.0;
        const double v1x = SheetW * (0.30 + 0.18 * std::sin(t * 0.36));
        const double v1y = SheetH * (0.48 + 0.18 * std::cos(t * 0.29));
        const double v2x = SheetW * (0.72 + 0.15 * std::cos(t * 0.41));
        const double v2y = SheetH * (0.52 + 0.20 * std::sin(t * 0.33));
        const double clear_top = 274.0, clear_bot = 496.0, feather = 36.0;
        for (double y = step * 0.5; y < SheetH; y += step) {
            double mask = 1.0;
            if (clear_stats_band) {
                if (y >= clear_top && y <= clear_bot) {
                    continue;
                }
                if (y > clear_top - feather && y < clear_top) {
                    mask = (clear_top - y) / feather;
                } else if (y > clear_bot && y < clear_bot + feather) {
                    mask = (y - clear_bot) / feather;
                }
            }
            for (double x = step * 0.5; x < SheetW; x += step) {
                double val = 0.0;
                if (dots_mode == 1) { // Vortex Currents
                    const double a1 = std::atan2(y - v1y, x - v1x), r1 = std::hypot(x - v1x, y - v1y);
                    const double a2 = std::atan2(y - v2y, x - v2x), r2 = std::hypot(x - v2x, y - v2y);
                    const double swirl = std::sin(a1 * 3.0 + r1 * 0.022 - t * 1.7) * 0.5 +
                                         std::cos(a2 * 2.0 - r2 * 0.018 - t * 1.3) * 0.5;
                    const double turb = DotFbm(x / (SheetW * 0.24) + t * 0.25, y / (SheetH * 0.24) - t * 0.20);
                    val = std::clamp(((swirl + 1.0) * 0.5) * 0.62 + turb * 0.52 - 0.18, 0.0, 1.0);
                } else if (dots_mode == 2) { // Horizon Pulse
                    const double d = std::hypot(x - SheetW * 0.5, (y - SheetH * 0.5) * 1.35);
                    const double ring = std::sin(d * 0.022 - t * 1.1) * 0.5 + 0.5;
                    const double n = DotNoise(x / (SheetW * 0.28) + t * 0.08, y / (SheetH * 0.28));
                    val = std::clamp(ring * 0.55 + n * 0.55 - 0.16, 0.0, 1.0);
                } else { // Gentle Drift
                    const double w1 = std::sin(x * 0.0085 + y * 0.0055 - t * 0.85) * 0.5 + 0.5;
                    const double n = DotFbm(x / (SheetW * 0.30) + t * 0.12, y / (SheetH * 0.30) - t * 0.09);
                    val = std::clamp(w1 * 0.42 + n * 0.68 - 0.15, 0.0, 1.0);
                }
                const double alpha = std::min(0.90, (0.04 + std::pow(val, 1.9) * 0.85) * base_bright) * mask;
                if (alpha < 0.012) {
                    continue;
                }
                const double rad = 0.8 + std::pow(val, 1.7) * 2.3;
                const int size = std::clamp(static_cast<int>(std::lround((rad - Smallest) / (Largest - Smallest) * (Sizes - 1))), 0, Sizes - 1);
                dots.append({static_cast<float>(x), static_cast<float>(y), static_cast<float>(alpha), size});
            }
        }
    }
    // Onto the screen's own pixels, each dot by itself: a picture of them all is the whole screen to
    // fill and to blend for a few thousand small dots (half a frame's time at 3840x2160).
    const double ratio = p.device()->devicePixelRatioF();
    const QTransform device = p.worldTransform() * QTransform::fromScale(ratio, ratio);
    p.save();
    p.setWorldTransform(QTransform::fromScale(1 / ratio, 1 / ratio));
    const double opacity = p.opacity();
    for (const Dot& dot : std::as_const(dots)) {
        const QImage& sprite = dot_sprites[dot.size];
        const QPointF at = device.map(QPointF(dot.x, dot.y));
        p.setOpacity(opacity * dot.alpha);
        p.drawImage(QPointF(std::round(at.x() - sprite.width() / 2.0), std::round(at.y() - sprite.height() / 2.0)), sprite);
    }
    p.restore();
}

void HomeWindow::PaintTopTabs(QPainter& p, int active_tab, const QString& right_note) {
    const ShelfLook& l = *shelf_look;
    const QFont tab_face = ShelfFont(l.display, 11, 0.15);
    const QFont small = ShelfFont(l.mono, 11, 0.14);
    const bool light_ground = l.ground.lightness() > 140;

    double x = ShelfLeft;
    if (active_tab == 2 && cores_from_welcome) {
        // In place of the tabs: the way back to the first steps, as a button.
        const QString label = QStringLiteral("‹  BACK TO SETUP");
        const double lit = Ease(7, 0, ShelfHovered(7, 0));
        const QRectF button(x, 26, Advance(tab_face, label) + 32, 32);
        p.fillRect(button, l.ink);
        p.fillRect(QRectF(button.left(), button.bottom() - 3 * lit, button.width(), 3 * lit), l.accent);
        Put(p, tab_face, button.left() + 16, 47, label, l.ground);
        shelf_hits.append({button, 7, 0});
    } else if (active_tab == 2 && pages_back) {
        const double w = Put(p, small, x, 49, QStringLiteral("‹  BACK TO GAME"), Mix(l.muted, l.ink, Ease(7, 0, ShelfHovered(7, 0))));
        shelf_hits.append({QRectF(x - 4, 28, w + 12, 34), 7, 0});
    } else {
        // Top navigation rail (kept at the top on desktop): a solid ink indicator slides and
        // stretches between active tabs (StepRail), inverting text inside the covered region to
        // the ground color to match Furochibi and Android.
        struct TabDef {
            int id;
            QString label;
            double left{}, right{};
        };
        QList<TabDef> tabs{{0, QStringLiteral("LIBRARY")}};
        if (StatsTab()) {
            tabs.append({1, QStringLiteral("STATISTICS")});
        }
        tabs.append({2, QStringLiteral("SETTINGS")});
        const QList<Edition::Command>& extra_tabs = TheEdition().tabs;
        for (int i = 0; i < extra_tabs.size(); ++i) {
            tabs.append({3 + i, extra_tabs[i].label});
        }
        constexpr double Pad = 10;
        for (TabDef& tab : tabs) {
            tab.left = x - Pad;
            tab.right = x + Advance(tab_face, tab.label) + Pad;
            x = tab.right + 18;
        }
        for (const TabDef& tab : tabs) {
            if (tab.id == active_tab) {
                AimRail(tab.left, tab.right);
            }
        }
        p.fillRect(QRectF(rail.lead, 33, std::max(0.0, rail.tail - rail.lead), 24), l.ink);
        for (const TabDef& tab : tabs) {
            const double covered = std::clamp((std::min(rail.tail, tab.right) - std::max(rail.lead, tab.left)) / (tab.right - tab.left), 0.0, 1.0);
            const double lit = Ease(20, tab.id, ShelfHovered(20, tab.id));
            Put(p, tab_face, tab.left + Pad, 49, tab.label, Mix(Mix(l.muted, l.ink, lit), l.ground, covered));
            shelf_hits.append({QRectF(tab.left, 26, tab.right - tab.left, 38), 20, tab.id});
        }
        (void)light_ground;
    }

    double right = ShelfRight;
    if (!pages_back) {
        const double qlit = Ease(23, 0, ShelfHovered(23, 0));
        const double qw = Put(p, small, right, 49, QStringLiteral("QUIT"), Mix(l.muted, SmallAccent(ColoursOf(l)), qlit), 1);
        shelf_hits.append({QRectF(right - qw - 8, 28, qw + 14, 34), 23, 0});
        right -= qw + 18;
        right -= Put(p, small, right, 49, QStringLiteral("· "), Faded(l.muted, 0.55), 1);
    }
    right -= Put(p, small, right, 49, shelf_minute, l.ink, 1);
    if (!right_note.isEmpty()) {
        right -= Put(p, small, right, 49, right_note, l.muted, 1);
    }
    if (active_tab == 0 && !library.games.isEmpty()) {
        const double w = Put(p, small, right - 24, 49, QStringLiteral("SEARCH"), Mix(l.muted, l.ink, Ease(11, Qt::Key_F, ShelfHovered(11, Qt::Key_F))), 1);
        shelf_hits.append({QRectF(right - 24 - w - 7, 28, w + 14, 34), 11, Qt::Key_F});
    }
    p.fillRect(QRectF(ShelfLeft, 64, ShelfRight - ShelfLeft, 1), l.rule);
}

namespace {
/// Compose's springs as Furochibi's rail has them (Shell.kt, stretchTo): damping ratio, stiffness.
constexpr double RailQuick[2] = {0.78, 620}, RailSlow[2] = {0.86, 260};
} // namespace

void HomeWindow::AimRail(double left, double right) {
    // At once the first time (or where motion is unwanted), else on springs: the edge in front
    // goes quickly and the other follows, so the ink stretches and then gathers.
    if (rail.lead < 0 || ReaderUi::ReducedMotion()) {
        rail = RailMark{left, right, 0, 0, left, right};
        return;
    }
    if (left == rail.to_lead && right == rail.to_tail) {
        return;
    }
    const bool forward = left > rail.to_lead;
    rail.lead_z = forward ? RailSlow[0] : RailQuick[0];
    rail.lead_k = forward ? RailSlow[1] : RailQuick[1];
    rail.tail_z = forward ? RailQuick[0] : RailSlow[0];
    rail.tail_k = forward ? RailQuick[1] : RailSlow[1];
    rail.to_lead = left;
    rail.to_tail = right;
    rail.last_ms = clock.elapsed();
}

bool HomeWindow::StepRail() {
    if (rail.lead < 0) {
        return false;
    }
    const qint64 now = clock.elapsed();
    const double dt = std::clamp((now - rail.last_ms) / 1000.0, 0.001, 0.034);
    rail.last_ms = now;
    const auto step = [dt](double& x, double& v, double to, double k, double z) {
        // Semi-implicit Euler on a mass of 1: the spring's pull and its damping.
        v += (-k * (x - to) - 2 * z * std::sqrt(k) * v) * dt;
        x += v * dt;
    };
    const bool moving = std::fabs(rail.lead - rail.to_lead) > 0.2 || std::fabs(rail.tail - rail.to_tail) > 0.2 ||
                        std::fabs(rail.lead_speed) > 1 || std::fabs(rail.tail_speed) > 1;
    if (!moving) {
        rail.lead = rail.to_lead;
        rail.tail = rail.to_tail;
        rail.lead_speed = rail.tail_speed = 0;
        return false;
    }
    step(rail.lead, rail.lead_speed, rail.to_lead, rail.lead_k, rail.lead_z);
    step(rail.tail, rail.tail_speed, rail.to_tail, rail.tail_k, rail.tail_z);
    return true;
}

void HomeWindow::OpenGoal(int which) {
    const GoalAbacus::Kind& kind = which == 1 ? GoalAbacus::Daily
                                 : which == 3 ? GoalAbacus::Weekly
                                 : which == 4 ? GoalAbacus::Monthly
                                              : GoalAbacus::Yearly;
    const int cur = which == 1 ? DailyGoal()
                  : which == 3 ? WeeklyGoal()
                  : which == 4 ? MonthlyGoal()
                               : YearlyGoal();
    stats_period_open = false;
    stats_focus = which == 1 ? 3 : 2;
    goal_open = which;
    goal_draft = GoalAbacus::Snap(kind, cur);
    goal_rod = 1;
    goal_beads.clear();
    goal_opened_ms = goal_painted_ms = clock.elapsed();
    sounds.Play(Sound::Select);
    update();
}

void HomeWindow::CloseGoal(bool keep) {
    if (goal_open == 0) {
        return;
    }
    if (keep) {
        if (goal_open == 1) {
            SetDailyGoal(goal_draft);
        } else if (goal_open == 3) {
            SetWeeklyGoal(goal_draft);
        } else if (goal_open == 4) {
            SetMonthlyGoal(goal_draft);
        } else {
            SetYearlyGoal(goal_draft);
        }
        goal_kept = goal_open;
        goal_kept_ms = clock.elapsed();
    }
    sounds.Play(keep ? Sound::Select : Sound::Back);
    goal_open = 0;
    update();
}

bool HomeWindow::GoalKey(int key) {
    if (goal_open == 0) {
        return false;
    }
    const GoalAbacus::Kind& kind = goal_open == 1 ? GoalAbacus::Daily
                                 : goal_open == 3 ? GoalAbacus::Weekly
                                 : goal_open == 4 ? GoalAbacus::Monthly
                                                  : GoalAbacus::Yearly;
    const auto set = [this](int to) {
        if (to != goal_draft) {
            goal_draft = to;
            sounds.Play(Sound::Move);
        }
    };
    switch (key) {
    case Qt::Key_Up:
    case Qt::Key_Down:
        goal_rod = std::clamp(goal_rod + (key == Qt::Key_Up ? -1 : 1), 0, 2);
        sounds.Play(Sound::Move);
        break;
    case Qt::Key_Left:
        set(GoalAbacus::Stepped(kind, goal_draft, goal_rod, -1));
        break;
    case Qt::Key_Right:
        set(GoalAbacus::Stepped(kind, goal_draft, goal_rod, 1));
        break;
    case Qt::Key_Q:
    case Qt::Key_PageUp:
        set(GoalAbacus::Round(kind, goal_draft, -1)); // the shoulders: the next round figure
        break;
    case Qt::Key_E:
    case Qt::Key_PageDown:
        set(GoalAbacus::Round(kind, goal_draft, 1));
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        CloseGoal(true);
        break;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        CloseGoal(false);
        break;
    default:
        return key < Qt::Key_F1 || key > Qt::Key_F35; // the function keys stay the page's
    }
    update();
    return true;
}

void HomeWindow::PaintGoal(QPainter& p, int which, double x, double baseline) {
    const ShelfLook& l = *shelf_look;
    const bool light_ground = l.ground.lightness() > 140;
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont mono = ShelfFont(l.mono, 11.5, 0.08);
    const bool daily = which == 1;
    const GoalAbacus::Kind& kind = which == 1 ? GoalAbacus::Daily
                                 : which == 3 ? GoalAbacus::Weekly
                                 : which == 4 ? GoalAbacus::Monthly
                                              : GoalAbacus::Yearly;
    const qint64 now = clock.elapsed();
    if (goal_open != which) {
        // Closed: the goal in words. Confirm on it, or a click, opens the soroban in its place.
        const int goal = which == 1 ? DailyGoal()
                       : which == 3 ? WeeklyGoal()
                       : which == 4 ? MonthlyGoal()
                                    : YearlyGoal();
        const QString text = (daily ? QStringLiteral("DAILY GOAL %1") : QStringLiteral("GOAL %1"))
                                 .arg(goal > 0 ? ShortCount(goal) : QStringLiteral("OFF"));
        const bool focused = (stats_focus == (daily ? 3 : 2) && goal_open == 0 && !stats_period_open && !history.open) ||
                             ShelfHovered(22, which);
        const double width = focused ? PutHalo(p, tiny, x, baseline, text, l.ink, l.accent, dots_time, light_ground)
                                     : Put(p, tiny, x, baseline, text, l.muted);
        const double since = (now - goal_kept_ms) / 600.0;
        if (goal_kept == which && since < 1.0) {
            p.fillRect(QRectF(x, baseline + 4.5, width * (1.0 - since), 1.2), Faded(l.accent, 1.0 - since)); // just kept
        }
        shelf_hits.append({QRectF(x - 8, baseline - 16, std::max(width + 16.0, 80.0), 24), 22, which});
        return;
    }
    // Open: three rods lying on their sides, tens above ones above tenths. A bead counts when it
    // is against the bar; the one left of the bar is worth five. The rod in hand glows.
    const double dt = std::clamp((now - goal_painted_ms) / 1000.0, 0.0, 0.05);
    goal_painted_ms = now;
    const double ease = 1.0 - std::exp(-dt * 26.0);
    const double shown = std::clamp((now - goal_opened_ms) / 140.0, 0.0, 1.0);
    const std::array<int, 3> digits = GoalAbacus::Digits(kind, goal_draft);
    const double cy = baseline - 4, bar = x + 15;
    p.save();
    p.setOpacity(p.opacity() * shown);
    p.translate((1.0 - shown) * -6.0, 0);
    p.fillRect(QRectF(bar, cy - 11, 1, 22), Faded(l.ink, 0.55));
    for (int i = 0; i < 3; ++i) {
        const GoalAbacus::Rod& rod = kind.rods[static_cast<std::size_t>(i)];
        const double y = cy + (i - 1) * 7.0;
        const bool in_hand = i == goal_rod;
        const int digit = digits[static_cast<std::size_t>(i)];
        const bool five = rod.heaven && digit >= 5;
        const int ones = rod.heaven ? digit % 5 : digit;
        if (in_hand) {
            HaloRule(p, x, x + 48, y - 0.5, Faded(l.accent, 0.9), dots_time, light_ground);
        } else {
            p.fillRect(QRectF(x, y - 0.5, 48, 1), l.rule);
        }
        shelf_hits.append({QRectF(x - 2, y - 3.5, 52, 7), 25, i});
        const auto bead = [&](int slot, double to, bool counts) {
            const int key = which * 64 + i * 8 + slot;
            const auto found = goal_beads.find(key);
            const double at = found == goal_beads.end() ? to : *found + (to - *found) * ease;
            goal_beads[key] = at;
            if (counts && in_hand) {
                HaloDot(p, QPointF(at, y), 2.3, l.accent, dots_time, light_ground);
            } else {
                p.setPen(Qt::NoPen);
                p.setBrush(counts ? l.ink : Faded(l.muted, 0.5));
                p.drawEllipse(QPointF(at, y), 2.3, 2.3);
            }
            shelf_hits.append({QRectF(to - 3, y - 3.5, 6, 7), 24, i * 8 + slot});
        };
        if (rod.heaven) {
            bead(0, five ? x + 11 : x + 4, five);
        }
        for (int j = 0; j < rod.earth; ++j) {
            const bool counts = j < ones;
            bead(j + 1, x + 19.5 + (counts ? j : j + 1) * 6.0, counts);
        }
    }
    PutHalo(p, mono, x + 57, baseline, goal_draft > 0 ? ShortCount(goal_draft) : QStringLiteral("OFF"), l.ink, l.accent, dots_time,
            light_ground);
    p.restore();
}

void HomeWindow::PaintStats(QPainter& p) {
    const ShelfLook& l = *shelf_look;
    const bool light_ground = l.ground.lightness() > 140;
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont mono = ShelfFont(l.mono, 11.5, 0.08);
    const QFont hero = ShelfFont(l.display, 27, 0.02);
    const QFont eta_face = ShelfFont(l.display, 14, 0.05);

    p.save();
    p.translate(tab_body_dx, 0);

    // Index daily reading data by ISO date.
    const QDate today = QDate::currentDate();
    QHash<QString, qint64> day_chars;
    QHash<QString, qint64> day_ms;
    QHash<qint64, qint64> jd_chars;
    day_chars.reserve(library.days.size());
    day_ms.reserve(library.days.size());
    jd_chars.reserve(library.days.size());
    qint64 year_chars = 0, year_ms = 0, recent30_chars = 0;
    qint64 period_chars = 0, period_ms = 0;
    int year_active = 0, period_active = 0;
    struct PeakDay {
        QDate date;
        qint64 chars{};
        qint64 ms{};
    };
    QList<PeakDay> peaks;
    const auto in_period = [&](const QDate& dt) {
        if (!dt.isValid()) {
            return false;
        }
        if (stats_range == 0) {
            const qint64 diff = dt.daysTo(today);
            return diff >= 0 && diff < 7;
        }
        if (stats_range == 1) {
            const qint64 diff = dt.daysTo(today);
            return diff >= 0 && diff < 30;
        }
        if (stats_range == 2) {
            return dt.year() == today.year();
        }
        return true;
    };
    for (const Day& d : library.days) {
        day_chars[d.day] += d.chars;
        day_ms[d.day] += d.active_ms;
        const QDate dt = QDate::fromString(d.day, Qt::ISODate);
        if (dt.isValid()) {
            jd_chars[dt.toJulianDay()] += d.chars;
            if (dt.year() == today.year()) {
                year_chars += d.chars;
                year_ms += d.active_ms;
                if (d.chars > 0) {
                    ++year_active;
                }
            }
            if (in_period(dt)) {
                period_chars += d.chars;
                period_ms += d.active_ms;
                if (d.chars > 0) {
                    ++period_active;
                }
            }
            if (dt.daysTo(today) >= 0 && dt.daysTo(today) < 30) {
                recent30_chars += d.chars;
            }
            if (d.chars > 0) {
                peaks.append({dt, d.chars, d.active_ms});
            }
        }
    }
    std::sort(peaks.begin(), peaks.end(), [](const PeakDay& a, const PeakDay& b) { return a.chars > b.chars; });

    const QString today_iso = today.toString(Qt::ISODate);
    const qint64 today_chars = day_chars.value(today_iso);
    const qint64 today_ms = day_ms.value(today_iso);
    // While a goal's soroban is open the bars and percentages follow its beads.
    const int daily_goal = goal_open == 1 ? goal_draft : DailyGoal();
    const int weekly_goal = goal_open == 3 ? goal_draft : WeeklyGoal();
    const int monthly_goal = goal_open == 4 ? goal_draft : MonthlyGoal();
    const int yearly_goal = goal_open == 2 ? goal_draft : YearlyGoal();
    const qint64 eff_year_goal = yearly_goal > 0 ? yearly_goal : (daily_goal > 0 ? qint64(daily_goal) * 365 : 5000000);
    const qint64 eff_daily_goal = daily_goal > 0 ? daily_goal : 10000;
    const qint64 eff_weekly_goal = weekly_goal > 0 ? weekly_goal : eff_daily_goal * 7;
    const qint64 eff_monthly_goal = monthly_goal > 0 ? monthly_goal : eff_daily_goal * 30;
    const int streak = Streak(library.days, today_iso);
    const int active_days = std::max(1, static_cast<int>(library.days.size()));
    const qint64 avg_day_chars = library.chars / active_days;
    const double avg_day_hrs = (library.active_ms / 3600000.0) / active_days;
    const qint64 chars_per_hr = library.active_ms > 60000 ? static_cast<qint64>(library.chars / (library.active_ms / 3600000.0)) : 0;
    int titles_read = 0;
    QSet<QString> seen_titles;
    for (const Game& g : library.games) {
        if (g.chars > 0 && !seen_titles.contains(g.id)) {
            seen_titles.insert(g.id);
            ++titles_read;
        }
    }
    for (const GameDay& gd : library.game_days) {
        if (gd.chars > 0 && !gd.game.isEmpty() && !seen_titles.contains(gd.game)) {
            seen_titles.insert(gd.game);
            ++titles_read;
        }
    }

    // ---- Band 1: 4 borderless hero telemetry pillars (y = 82..192) ----
    const double w_all = ShelfRight - ShelfLeft;
    const double col_w[4] = {w_all * 0.30, w_all * 0.27, w_all * 0.21, w_all * 0.22};
    double cx = ShelfLeft;
    for (int c = 0; c < 4; ++c) {
        if (c > 0) {
            p.fillRect(QRectF(cx, 84, 1, 96), l.rule);
        }
        const double px = c == 0 ? cx : cx + 18;
        const double pw = (c == 0 ? col_w[c] : col_w[c] - 18) - 16;
        if (c == 0) {
            static const char* const PeriodWords[4] = {"WEEK", "MONTH", "YEAR", "ALL TIME"};
            const qint64 eff_period_goal = stats_range == 0 ? eff_weekly_goal
                                         : stats_range == 1 ? eff_monthly_goal
                                         : stats_range == 2 ? eff_year_goal
                                                            : 0;
            const int pct = eff_period_goal > 0 ? std::min(100, static_cast<int>(period_chars * 100 / eff_period_goal)) : 0;

            // Vertical-slide period word (glow only when focused/open/hovered, same as soroban widget)
            const QString cur_word = QString::fromLatin1(PeriodWords[std::clamp(stats_range, 0, 3)]);
            const double word_w = Advance(tiny, cur_word) + 4.0;
            const QRectF drum_r(px - 2.0, 81.0, word_w + 4.0, 20.0);
            const bool drum_glow = (stats_focus == 0 && !history.open && goal_open == 0) || stats_period_open || ShelfHovered(21, 0);
            p.save();
            p.setClipRect(QRectF(px - 6.0, 80.0, word_w + 18.0, 22.0));
            const double pitch = 20.0;
            for (int r = 0; r < 4; ++r) {
                const double wy = 96.0 + (r - stats_range_at) * pitch;
                const QString lbl = QString::fromLatin1(PeriodWords[r]);
                if (drum_glow) {
                    PutHalo(p, tiny, px, wy, lbl, l.ink, l.accent, dots_time, light_ground);
                } else {
                    Put(p, tiny, px, wy, lbl, l.muted);
                }
            }
            p.restore();
            if (stats_period_open) {
                p.fillRect(QRectF(px, 100.5, word_w - 2.0, 1.2), Faded(l.accent, 0.85));
            }
            shelf_hits.append({drum_r.adjusted(-4, -4, 4, 4), 21, 0});

            Put(p, tiny, px + word_w + 4.0, 96, QStringLiteral("CHARACTERS"), l.muted);
            if (eff_period_goal > 0) {
                Put(p, tiny, px + pw, 96, QStringLiteral("%1%").arg(pct), SmallAccent(ColoursOf(l)), 1);
            }

            // Clickable / controller-enterable Characters figure (glow only when focused/hovered)
            const bool fig_glow = (stats_focus == 1 && !history.open && !stats_period_open && goal_open == 0) || ShelfHovered(27, 0);
            const QString chars_str = ShortCount(period_chars);
            const QString hrs_str = ShortHours(period_ms);
            const double vw = fig_glow ? PutHalo(p, hero, px, 134, chars_str, l.ink, l.accent, dots_time, light_ground)
                                       : Put(p, hero, px, 134, chars_str, l.ink);
            const double hw = Put(p, mono, px + vw + 8, 134, hrs_str, l.muted);
            shelf_hits.append({QRectF(px - 4.0, 106.0, std::min(pw + 8.0, vw + hw + 16.0), 34.0), 27, 0});

            // 24-dot segmented goal bar
            const int lit = eff_period_goal > 0 ? std::clamp(pct * 24 / 100, 0, 24) : 24;
            p.save();
            p.setPen(Qt::NoPen);
            for (int i = 0; i < 24; ++i) {
                p.setBrush(i < lit ? (i >= std::max(0, lit - 4) ? l.accent : l.ink) : Faded(l.muted, 0.26));
                p.drawEllipse(QPointF(px + 3 + i * 10.5, 152), 3.0, 3.0);
            }
            p.restore();
            if (stats_range == 0) {
                PaintGoal(p, 3, px, 174);
            } else if (stats_range == 1) {
                PaintGoal(p, 4, px, 174);
            } else if (stats_range == 2) {
                PaintGoal(p, 2, px, 174);
            } else {
                Put(p, tiny, px, 174, QStringLiteral("%1 TITLES").arg(titles_read), l.muted);
            }
            Put(p, tiny, px + pw, 174, QStringLiteral("%1 ACTIVE").arg(period_active), l.muted, 1);
        } else if (c == 1) {
            const int pct = eff_daily_goal > 0 ? std::min(100, static_cast<int>(today_chars * 100 / eff_daily_goal)) : 0;
            Put(p, tiny, px, 96, QStringLiteral("TODAY"), l.muted);
            Put(p, tiny, px + pw, 96, daily_goal > 0 ? QStringLiteral("%1%").arg(pct) : QString(), SmallAccent(ColoursOf(l)), 1);
            const double vw = Put(p, hero, px, 134, CountText(today_chars), l.ink);
            Put(p, mono, px + vw + 8, 134, ShortHours(today_ms), l.muted);
            const int lit = std::clamp(pct * 18 / 100, 0, 18);
            p.save();
            p.setPen(Qt::NoPen);
            for (int i = 0; i < 18; ++i) {
                p.setBrush(i < lit ? l.accent : Faded(l.muted, 0.26));
                p.drawEllipse(QPointF(px + 3 + i * 10.5, 152), 3.0, 3.0);
            }
            p.restore();
            PaintGoal(p, 1, px, 174);
        } else if (c == 2) {
            Put(p, tiny, px, 96, QStringLiteral("STREAK"), l.muted);
            Put(p, tiny, px + pw, 96, QStringLiteral("%1 DAYS").arg(library.days.size()), l.muted, 1);
            const double vw = Put(p, hero, px, 134, QString::number(streak), l.ink);
            Put(p, mono, px + vw + 8, 134, QStringLiteral("DAYS"), l.muted);
            Put(p, tiny, px, 174, QStringLiteral("%1 TITLES").arg(titles_read), l.muted);
        } else {
            Put(p, tiny, px, 96, QStringLiteral("PACE"), l.muted);
            Put(p, tiny, px + pw, 96, QStringLiteral("SPEED"), l.muted, 1);
            const double vw = Put(p, hero, px, 134, CountText(avg_day_chars), l.ink);
            Put(p, mono, px + vw + 6, 134, QStringLiteral("/D"), l.muted);
            Put(p, tiny, px, 174, QStringLiteral("%1H / DAY").arg(avg_day_hrs, 0, 'f', 1), l.muted);
            Put(p, tiny, px + pw, 174, chars_per_hr > 0 ? QStringLiteral("%1 / H").arg(ShortCount(chars_per_hr)) : QStringLiteral("—"), l.muted, 1);
        }
        cx += col_w[c];
    }
    p.fillRect(QRectF(ShelfLeft, 192, w_all, 1), l.rule);

    // ---- Band 2: Milestone Ruler (y = 200..268) ----
    static constexpr qint64 Milestones[7] = {500000, 1000000, 2000000, 5000000, 8000000, 15000000, 30000000};
    static const char* const MilestoneLabels[7] = {"500K", "1M", "2M", "5M", "8M", "15M", "30M"};
    int next_ms = 6;
    for (int i = 0; i < 7; ++i) {
        if (library.chars < Milestones[i]) {
            next_ms = i;
            break;
        }
    }
    Put(p, tiny, ShelfLeft, 224, QStringLiteral("MILESTONE"), l.muted);
    Put(p, ShelfFont(l.mono, 15, 0.05), ShelfLeft, 246, CountText(library.chars) + QStringLiteral(" CH"), l.ink);

    const double tr_l = ShelfLeft + 185, tr_r = ShelfRight - 185, tr_w = tr_r - tr_l, tr_y = 228;
    p.fillRect(QRectF(tr_l, tr_y, tr_w, 6), Faded(l.muted, 0.24));
    // Compute piecewise progress along the 7 evenly spaced ticks.
    double frac = 0.0;
    const double seg = 1.0 / 7.0;
    qint64 prev_m = 0;
    for (int i = 0; i < 7; ++i) {
        if (library.chars <= Milestones[i]) {
            const double in_seg = Milestones[i] > prev_m ? static_cast<double>(library.chars - prev_m) / (Milestones[i] - prev_m) : 0.0;
            frac = (i + std::clamp(in_seg, 0.0, 1.0)) * seg;
            break;
        }
        frac = (i + 1) * seg;
        prev_m = Milestones[i];
    }
    p.fillRect(QRectF(tr_l, tr_y, tr_w * std::clamp(frac, 0.0, 1.0), 6), l.ink);
    for (int i = 0; i < 7; ++i) {
        const double tx = tr_l + tr_w * ((i + 1) * seg);
        const bool is_next = i == next_ms && library.chars < Milestones[i];
        const bool passed = library.chars >= Milestones[i];
        if (is_next) {
            p.fillRect(QRectF(tx - 1.5, tr_y - 7, 3, 20), l.accent);
        } else {
            p.fillRect(QRectF(tx - 0.75, tr_y - 5, 1.5, 16), passed ? l.ink : Faded(l.muted, 0.55));
        }
        Put(p, tiny, tx, tr_y + 26, QString::fromLatin1(MilestoneLabels[i]), is_next ? l.ink : l.muted, 2);
    }

    QString eta_str = QStringLiteral("—");
    const qint64 rem = std::max<qint64>(0, Milestones[next_ms] - library.chars);
    const double pace30 = recent30_chars > 0 ? recent30_chars / 30.0 : static_cast<double>(avg_day_chars);
    if (rem == 0) {
        eta_str = QStringLiteral("REACHED");
    } else if (pace30 > 50.0) {
        const qint64 days_needed = std::min<qint64>(36500, static_cast<qint64>(std::ceil(rem / pace30)));
        eta_str = today.addDays(days_needed).toString(QStringLiteral("d MMM yyyy")).toUpper();
    }
    PutHalo(p, eta_face, ShelfRight, 232, eta_str, l.ink, l.accent, dots_time, light_ground, 1);
    Put(p, tiny, ShelfRight, 250, QStringLiteral("NEXT · %1").arg(CountText(Milestones[next_ms])), SmallAccent(ColoursOf(l)), 1);
    p.fillRect(QRectF(ShelfLeft, 268, w_all, 1), l.rule);

    // ---- Band 3: 52-Week Dot Heatmap + Daily Seismograph (y = 282..486, dot-free backdrop!) ----
    const int weeks = 52;
    const QDate first_day = today.addDays(-(today.dayOfWeek() - 1) - 7 * (weeks - 1));
    const qint64 first_jd = first_day.toJulianDay();
    const qint64 today_jd = today.toJulianDay();
    qint64 max_day = 1;
    for (qint64 jd = first_jd; jd <= today_jd; ++jd) {
        max_day = std::max(max_day, jd_chars.value(jd));
    }
    const double col_gap = w_all / weeks;
    const double dot_top = 304.0, row_gap = 14.2;
    int last_month = -1;
    QPolygonF wave;
    wave.reserve(weeks * 7);
    int hovered_dot = -1;
    p.save();
    for (int w = 0; w < weeks; ++w) {
        const QDate wstart = first_day.addDays(w * 7);
        if (wstart.month() != last_month) {
            last_month = wstart.month();
            Put(p, tiny, ShelfLeft + w * col_gap, 294, wstart.toString(QStringLiteral("MMM")).toUpper(), l.muted);
        }
        for (int d = 0; d < 7; ++d) {
            const qint64 jd = first_jd + w * 7 + d;
            if (jd > today_jd) {
                continue;
            }
            const qint64 ch = jd_chars.value(jd);
            const double norm = std::clamp(static_cast<double>(ch) / max_day, 0.0, 1.0);
            const double dx = ShelfLeft + (w + 0.5) * col_gap;
            const double dy = dot_top + (d + 0.5) * row_gap;
            const int dot_idx = w * 7 + d;
            shelf_hits.append({QRectF(dx - col_gap * 0.5, dy - row_gap * 0.5, col_gap, row_gap), 26, dot_idx});
            if (!history.open && ShelfHovered(26, dot_idx)) {
                hovered_dot = dot_idx;
            }
            if (jd == today_jd) {
                p.setPen(QPen(l.accent, 2.0));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(QPointF(dx, dy), 5.0, 5.0);
            } else if (ch <= 0) {
                p.setPen(Qt::NoPen);
                p.setBrush(Faded(l.muted, 0.18));
                p.drawEllipse(QPointF(dx, dy), 2.1, 2.1);
            } else {
                const bool hit_goal = daily_goal > 0 ? ch >= daily_goal : norm >= 0.72;
                p.setPen(Qt::NoPen);
                p.setBrush(hit_goal ? Faded(l.accent, 0.78 + norm * 0.22) : Faded(l.ink, 0.24 + norm * 0.68));
                const double rad = 2.5 + std::sqrt(norm) * 2.5;
                p.drawEllipse(QPointF(dx, dy), rad, rad);
            }
            const int day_idx = w * 7 + d;
            const double wx = ShelfLeft + (static_cast<double>(day_idx) / (weeks * 7)) * w_all;
            const double wy = 474.0 - norm * 48.0;
            wave.append(QPointF(wx, wy));
        }
    }
    p.fillRect(QRectF(ShelfLeft, 475.0, w_all, 1), l.rule);
    if (wave.size() > 1) {
        QPolygonF fill_poly = wave;
        fill_poly.append(QPointF(wave.last().x(), 475.0));
        fill_poly.append(QPointF(wave.first().x(), 475.0));
        p.setPen(Qt::NoPen);
        p.setBrush(Faded(l.ink, 0.07));
        p.drawPolygon(fill_poly);
        p.setPen(QPen(Faded(l.ink, 0.88), 1.4));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(wave);
    }
    // Floating tooltip for hovered or controller-focused daily dot
    const int active_dot = hovered_dot >= 0 ? hovered_dot
                         : (!history.open && stats_focus == 4 ? stats_dot_week * 7 + stats_dot_day : -1);
    if (active_dot >= 0) {
        const int aw = active_dot / 7;
        const int ad = active_dot % 7;
        const QDate adt = first_day.addDays(active_dot);
        if (adt <= today) {
            const double dx = ShelfLeft + (aw + 0.5) * col_gap;
            const double dy = dot_top + (ad + 0.5) * row_gap;
            p.setPen(QPen(l.accent, 2.0));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QPointF(dx, dy), 7.0, 7.0);

            const QString iso = adt.toString(Qt::ISODate);
            const qint64 ch = day_chars.value(iso);
            const qint64 ms = day_ms.value(iso);
            const QString date_str = adt.toString(QStringLiteral("ddd · d MMM yyyy")).toUpper();
            const QString ch_str = ch > 0 ? (CountText(ch) + QStringLiteral(" CH")) : QStringLiteral("0 CH");
            const QString tm_str = ch > 0 ? ShortHours(ms) : QStringLiteral("No reading");

            const double tw = std::max({150.0, Advance(tiny, date_str) + 24.0, Advance(mono, ch_str) + Advance(tiny, tm_str) + 34.0});
            const double th = 48.0;
            const double tx = std::clamp(dx - tw * 0.5, ShelfLeft, ShelfRight - tw);
            const double ty = (dy - th - 12.0 >= 274.0) ? (dy - th - 12.0) : (dy + 12.0);
            const QRectF tip(tx, ty, tw, th);
            QColor bg = l.ground;
            bg.setAlphaF(0.94);
            p.setBrush(bg);
            p.setPen(QPen(Faded(l.accent, 0.72), 1.2));
            p.drawRoundedRect(tip, 8.0, 8.0);
            Put(p, tiny, tip.left() + 12.0, tip.top() + 17.0, date_str, l.muted);
            const double cw = Put(p, mono, tip.left() + 12.0, tip.top() + 37.0, ch_str, l.ink);
            Put(p, tiny, tip.left() + 12.0 + cw + 10.0, tip.top() + 36.0, tm_str, l.muted);
        }
    }
    p.restore();
    p.fillRect(QRectF(ShelfLeft, 488, w_all, 1), l.rule);

    // ---- Band 4: Bottom Split — Arc Graph (automatically respects period selector) + Peak Days ----
    const double arc_left = ShelfLeft, arc_w = w_all * 0.61;
    const double peak_left = ShelfLeft + arc_w + 34, peak_w = ShelfRight - peak_left;

    static const char* const RangeNames[4] = {"WEEK", "MONTH", "YEAR", "ALL TIME"};
    Put(p, tiny, arc_left, 510, QStringLiteral("CHARACTERS ARC"), l.muted);
    Put(p, tiny, arc_left + arc_w, 510, QString::fromLatin1(RangeNames[std::clamp(stats_range, 0, 3)]), l.muted, 1);

    // Build Arc Graph points for the chosen range (characters only)
    struct ArcPt {
        QString label;
        qint64 value{};
    };
    QList<ArcPt> pts;
    if (stats_range == 0) { // Week: last 7 days
        for (int i = 6; i >= 0; --i) {
            const QDate d = today.addDays(-i);
            pts.append({d.toString(QStringLiteral("ddd")).toUpper(), day_chars.value(d.toString(Qt::ISODate))});
        }
    } else if (stats_range == 1) { // Month: last 4 weeks
        for (int w = 3; w >= 0; --w) {
            qint64 sum = 0;
            for (int d = 0; d < 7; ++d) {
                const QDate dt = today.addDays(-(w * 7 + d));
                sum += day_chars.value(dt.toString(Qt::ISODate));
            }
            pts.append({QStringLiteral("WK %1").arg(4 - w), sum});
        }
    } else if (stats_range == 2) { // Year: last 12 months
        for (int m = 11; m >= 0; --m) {
            const QDate first = QDate(today.year(), today.month(), 1).addMonths(-m);
            const int days_in_m = first.daysInMonth();
            qint64 sum = 0;
            for (int d = 0; d < days_in_m; ++d) {
                sum += day_chars.value(first.addDays(d).toString(Qt::ISODate));
            }
            pts.append({first.toString(QStringLiteral("MMM")).toUpper(), sum});
        }
    } else { // All time: up to 8 recent quarters
        const int cur_q = (today.month() - 1) / 3;
        for (int q = 7; q >= 0; --q) {
            int yy = today.year();
            int qq = cur_q - q;
            while (qq < 0) {
                qq += 4;
                --yy;
            }
            const QDate qstart(yy, qq * 3 + 1, 1);
            const QDate qend = qstart.addMonths(3).addDays(-1);
            qint64 sum = 0;
            for (QDate d = qstart; d <= qend && d <= today; d = d.addDays(1)) {
                sum += day_chars.value(d.toString(Qt::ISODate));
            }
            pts.append({QStringLiteral("Q%1 '%2").arg(qq + 1).arg(yy % 100, 2, 10, QLatin1Char('0')), sum});
        }
    }

    // Trim leading empty periods so the arc starts where reading activity began.
    int first_active = -1;
    for (int i = 0; i < pts.size(); ++i) {
        if (pts[i].value > 0) {
            first_active = i;
            break;
        }
    }
    if (first_active < 0) {
        pts.clear();
    } else if (first_active > 0) {
        pts = pts.mid(first_active);
    }

    qint64 raw_max = 1;
    for (const ArcPt& pt : pts) {
        raw_max = std::max(raw_max, pt.value);
    }
    const qint64 y_top = ReadingHistory::GraphTop(raw_max); // three tidy steps
    const double g_left = arc_left + 44, g_right = arc_left + arc_w - 6;
    const double g_top = 528.0, g_bot = 610.0;

    // 3 Y-axis labels at 1/3, 2/3, 3/3 of y_top + whisper-thin guide lines
    if (!pts.isEmpty()) {
        for (int tick = 1; tick <= 3; ++tick) {
            const double ty = g_bot - (g_bot - g_top) * (tick / 3.0);
            p.fillRect(QRectF(g_left, ty, g_right - g_left, 1), Faded(l.rule, 0.45));
            Put(p, tiny, g_left - 8, ty + 3.5, ShortCount(y_top * tick / 3), l.muted, 1);
        }
    }
    p.fillRect(QRectF(g_left, g_bot, g_right - g_left, 1), l.rule);

    if (pts.isEmpty()) {
        Put(p, tiny, (g_left + g_right) * 0.5, (g_top + g_bot) * 0.5 + 4, QStringLiteral("NO ACTIVITY YET"), l.muted, 2);
    } else if (pts.size() == 1) {
        const double px = (g_left + g_right) * 0.5;
        const double py = g_bot - (static_cast<double>(pts[0].value) / std::max<qint64>(1, y_top)) * (g_bot - g_top);
        p.save();
        p.setPen(QPen(l.accent, 2.2));
        p.setBrush(l.ground);
        p.drawEllipse(QPointF(px, py), 4.2, 4.2);
        Put(p, tiny, px, g_bot + 16, pts[0].label, l.muted, 2);
        p.restore();
    } else {
        QList<QPointF> coords;
        for (int i = 0; i < pts.size(); ++i) {
            const double px = g_left + 8 + (static_cast<double>(i) / (pts.size() - 1)) * (g_right - g_left - 16);
            const double py = g_bot - (static_cast<double>(pts[i].value) / std::max<qint64>(1, y_top)) * (g_bot - g_top);
            coords.append(QPointF(px, py));
        }
        p.save();
        if (coords.size() > 2) {
            QPolygonF solid;
            for (int i = 0; i < coords.size() - 1; ++i) {
                solid.append(coords[i]);
            }
            p.setPen(QPen(l.ink, 1.8));
            p.drawPolyline(solid);
        }
        QPen dashed(l.accent, 1.8, Qt::DashLine);
        p.setPen(dashed);
        p.drawLine(coords[coords.size() - 2], coords.last());

        for (int i = 0; i < coords.size(); ++i) {
            if (i == coords.size() - 1) {
                p.setPen(QPen(l.accent, 2.2));
                p.setBrush(l.ground);
                p.drawEllipse(coords[i], 4.2, 4.2);
            } else {
                p.setPen(Qt::NoPen);
                p.setBrush(l.ink);
                p.drawEllipse(coords[i], 2.8, 2.8);
            }
            if (pts.size() <= 8 || i % 2 == 0 || i == pts.size() - 1) {
                Put(p, tiny, coords[i].x(), g_bot + 16, pts[i].label, l.muted, 2);
            }
        }
        p.restore();
    }

    // Right side: Peak Days (top 3 reading days)
    Put(p, tiny, peak_left, 510, QStringLiteral("PEAK DAYS"), l.muted);
    Put(p, tiny, ShelfRight, 510, QStringLiteral("ALL TIME"), l.ink, 1);
    const qint64 best_peak = peaks.isEmpty() ? 1 : std::max<qint64>(1, peaks.first().chars);
    for (int i = 0; i < 3; ++i) {
        const double py = 536.0 + i * 32.0;
        if (i < peaks.size()) {
            const PeakDay& pk = peaks[i];
            const QString left_lbl = pk.date.toString(QStringLiteral("d MMM")).toUpper();
            const QString right_lbl = QStringLiteral("%1 CH · %2").arg(CountText(pk.chars), ShortHours(pk.ms));
            Put(p, mono, peak_left, py, left_lbl, Faded(l.ink, 0.78));
            Put(p, mono, ShelfRight, py, right_lbl, l.ink, 1);
            p.fillRect(QRectF(peak_left, py + 7, peak_w, 4), Faded(l.muted, 0.20));
            const double fill_w = peak_w * (static_cast<double>(pk.chars) / best_peak);
            p.fillRect(QRectF(peak_left, py + 7, fill_w, 4), i == 0 ? l.accent : l.ink);
        } else {
            Put(p, mono, peak_left, py, QStringLiteral("—"), l.muted);
            p.fillRect(QRectF(peak_left, py + 7, peak_w, 4), Faded(l.muted, 0.14));
        }
    }

    p.restore();
    p.fillRect(QRectF(ShelfLeft, 646, w_all, 1), l.rule);
    if (!PaintNotice(p)) {
        PutKeys(p, tiny, ShelfRight, 674,
                {{QStringLiteral("↑"), Qt::Key_Up}, {QStringLiteral("↓ FOCUS"), Qt::Key_Down},
                 {QStringLiteral("←"), Qt::Key_Left}, {QStringLiteral("→ MOVE"), Qt::Key_Right},
                 {QStringLiteral("Q"), Qt::Key_Q}, {QStringLiteral("E TAB"), Qt::Key_E},
                 {QStringLiteral("ESC LIBRARY"), Qt::Key_Escape}});
    }
}

void HomeWindow::PaintExtTab(QPainter& p) {
    const QList<Edition::Command>& tabs = TheEdition().tabs;
    const int idx = shelf_ext_tab >= 0 ? shelf_ext_tab : shelf_ext_shown;
    if (idx < 0 || idx >= tabs.size()) {
        return;
    }
    const Edition::Command& tab = tabs[idx];
    const ShelfLook& l = *shelf_look;
    const QFont title_font = ShelfFont(l.display, 48, 0.06);
    const QFont btn_font = ShelfFont(l.display, 13, 0.16);
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);

    p.save();
    p.translate(tab_body_dx, 0);
    const QString title = tab.label.toUpper();
    const QString action = (tab.button.isEmpty() ? QStringLiteral("OPEN ") + tab.label : tab.button).toUpper();
    Put(p, title_font, SheetW / 2, 300, title, l.ink, 2);

    const double bw = std::max(280.0, Advance(btn_font, action) + 64.0);
    const QRectF button(SheetW / 2 - bw / 2, 344, bw, 48);
    p.fillRect(button, ShelfHovered(28, idx) ? Faded(l.ink, 0.82) : l.ink);
    Put(p, btn_font, button.center().x(), button.center().y() + 4.8, action, l.ground, 2);
    shelf_hits.append({button.translated(tab_body_dx, 0), 28, idx});
    p.restore();

    p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
    if (!PaintNotice(p)) {
        PutKeys(p, tiny, ShelfRight, 674,
                {{QStringLiteral("ENTER OPEN"), Qt::Key_Return},
                 {QStringLiteral("Q"), Qt::Key_Q}, {QStringLiteral("E TAB"), Qt::Key_E},
                 {QStringLiteral("ESC LIBRARY"), Qt::Key_Escape}});
    }
}

void HomeWindow::PaintPages(QPainter& p) {
    const ShelfLook& l = *shelf_look;
    const QList<Item> items = Items();
    axis_choice = std::clamp(axis_choice, 0, static_cast<int>(items.size()) - 1);
    const Item& item = items[axis_choice];
    const QList<Row> rows = Rows(item);
    const int chosen = std::clamp(RowChoice(item), 0, std::max(0, static_cast<int>(rows.size()) - 1));
    const QFont small = ShelfFont(l.mono, 11, 0.14);
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont value = ShelfFont(l.mono, 12.5, 0.05);
    // What the page's rows are called under: a settings page's own name, else its label.
    const QString page_name = item.kind == Item::Settings || item.kind == Item::Dictionaries || item.kind == Item::Scripts || item.kind == Item::Cores || item.kind == Item::Saves || item.kind == Item::Ocr ? item.system : QStringLiteral("Consoles");
    const auto page_label = [&](const Item& one) { return Labelled(QStringLiteral("Page"), one.label).toUpper(); };

    p.save();
    p.translate(tab_body_dx, 0);

    // The sections, as words: halo alone shows selection (plus horizontal beam on Nocturne).
    const bool light_ground = l.ground.lightness() > 140;
    int sections = 0;
    for (const Item& one : items) {
        sections += (one.kind == Item::System || HiddenItem(one)) ? 0 : 1;
    }
    const bool searching = !find_text.isNull();
    PaintSearchField(p);
    const double pitch = std::min(50.0, (ShelfBottom - ShelfTop - 68) / std::max(1, sections - 1));
    const QFont section_face = ShelfFont(l.display, pitch < 50 ? 24 : 27, 0.02);
    double y = ShelfTop + 60;
    for (int i = 0; i < items.size(); ++i) {
        if (items[i].kind == Item::System || HiddenItem(items[i])) {
            continue;
        }
        const double lit = Ease(5, i, ShelfHovered(5, i));
        // A core's options stand under Cores: the section stays lit while they are shown.
        const bool here = !searching && (i == axis_choice || (HiddenItem(item) && items[i].kind == Item::Cores));
        const QString lbl = page_label(items[i]);
        if (here) {
            if (l.beam) {
                PaintBeam(p, ShelfLeft - 10, std::min(ShelfLeft + Advance(section_face, lbl) + 28, 420.0), y - 11, l.ink, l.accent, dots_time);
            }
            PutHalo(p, section_face, ShelfLeft, y, lbl, pages_rows || find_in_hand ? Faded(l.ink, 0.85) : l.ink, l.accent, dots_time, light_ground);
        } else {
            Put(p, section_face, ShelfLeft + 4 * lit, y, lbl, Mix(Faded(QuietInk(l), 0.8), l.ink, lit));
        }
        // The whole width of the list, whatever the word's: a click beside a short one counts too.
        shelf_hits.append({QRectF(ShelfLeft, y - 9 - pitch / 2, 380, pitch), 5, i});
        y += pitch;
    }

    const bool popup_page = item.kind == Item::Settings && item.system == QStringLiteral("Popup");
    // The Popup page's rows leave the right half to the popup itself, a little less with large text.
    const double left = 440, right = popup_page && !searching ? 830 + 150 * (MenuText::Sizes[MenuText::chosen] - 1) : ShelfRight, row_height = 34;
    const QFont name = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 15.5);

    if (searching) {
        PaintFound(p, left, right);
        p.restore();
        p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
        PutKeys(p, tiny, ShelfRight, 674,
                {{QStringLiteral("↑"), Qt::Key_Up}, {QStringLiteral("↓ CHOOSE"), Qt::Key_Down}, {QStringLiteral("ENTER OPEN"), Qt::Key_Return},
                 {QStringLiteral("ESC BACK"), Qt::Key_Escape}});
        return;
    }
    if (item.kind == Item::Dictionaries || item.kind == Item::Scripts || item.kind == Item::Cores || item.kind == Item::Saves || item.kind == Item::Ocr) {
        // A list of its own stands here (dictionary_panel.h, placed by PlaceDictionaries): only
        // the foot is the page's.
        p.restore();
        p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
        if (!notice.isEmpty()) {
            const QFont say = ShelfFont(l.text, 14);
            Put(p, say, SheetW / 2, 676, Paint::Fit(notice, say, ShelfRight - ShelfLeft), l.ink, 2);
        } else if (!pages_rows) {
            PutKeys(p, tiny, ShelfRight, 674,
                    {{QStringLiteral("↑"), Qt::Key_Up}, {QStringLiteral("↓ SECTION"), Qt::Key_Down}, {QStringLiteral("ENTER OPEN"), Qt::Key_Return},
                     {pages_back ? QStringLiteral("ESC BACK TO GAME") : QStringLiteral("ESC LIBRARY"), Qt::Key_Escape}});
        } else if (item.kind == Item::Dictionaries ? static_cast<bool>(dictionary_panel)
                   : item.kind == Item::Scripts    ? static_cast<bool>(scripts_panel)
                   : item.kind == Item::Saves      ? static_cast<bool>(saves_panel)
                   : item.kind == Item::Ocr        ? static_cast<bool>(ocr_panel)
                                                   : static_cast<bool>(cores_panel)) {
            PutKeys(p, tiny, ShelfRight, 674,
                    item.kind == Item::Dictionaries ? dictionary_panel->KeyHints()
                    : item.kind == Item::Scripts    ? scripts_panel->KeyHints()
                    : item.kind == Item::Saves      ? saves_panel->KeyHints()
                    : item.kind == Item::Ocr        ? ocr_panel->KeyHints()
                                                    : cores_panel->KeyHints());
        }
        return;
    }
    // Its rows: what each is, and what it is set to; the one in hand marked. The list stands
    // where the wheel left it; a row taken in hand by the keys is brought into it.
    const int count = static_cast<int>(rows.size());
    // A core's options have the core above them: the way back, its system, what it is.
    // Default settings (core_page 0) have the way back and their name, and no core of their own.
    const bool core_head = HiddenItem(item);
    const bool one_core = core_head && core_page > 0 && core_page <= consoles.size();
    const double list_top = ShelfTop + 8 + (core_head ? 84 : 0);
    const RowsRoom rows_room = RoomFor(count, list_top, row_height);
    const int shown = pages_room = rows_room.whole;
    if (core_head) {
        const double top = ShelfTop + 4;
        const double back_lit = Ease(32, 0, ShelfHovered(32, 0));
        const QColor back_ink = Mix(l.muted, l.ink, back_lit);
        const double back_wide = Put(p, small, left, top + 12, QStringLiteral("‹ CORES"), back_ink);
        shelf_hits.append({QRectF(left - 6, top - 4, back_wide + 12, 24), 32, 0});
        const QFont head_face = ShelfFont(l.display, 24, 0.02);
        if (!one_core) {
            Put(p, head_face, left, top + 46, QStringLiteral("DEFAULT SETTINGS"), l.ink);
            const int every = static_cast<int>(consoles.size());
            Put(p, small, left, top + 68, every == 1 ? QStringLiteral("1 CORE") : QStringLiteral("%1 CORES").arg(every), l.muted);
        }
    }
    if (one_core) {
        const double top = ShelfTop + 4;
        const QFont head_face = ShelfFont(l.display, 24, 0.02);
        const PlayConsole& shown_core = consoles[core_page - 1];
        const CoreRow* found = cores_panel != nullptr ? cores_panel->RowForConsole(shown_core.key) : nullptr;
        const CoreRow core = found != nullptr ? *found : CoreRow{};
        const QString system = core.system.isEmpty() ? CoreSystem(core_page) : core.system;
        QStringList facts;
        if (!core.name.isEmpty()) {
            const QString version = PlainVersion(core.version, core.name.isEmpty() ? core.id : core.name);
            facts.append(version.isEmpty() ? core.name : core.name + QLatin1Char(' ') + version);
        }
        if (core.built_in) {
            facts.append(QStringLiteral("built in"));
        }
        const int games = cores_panel != nullptr ? cores_panel->LibraryCount(shown_core.key)
                                                 : static_cast<int>(console_games.value(shown_core.key).size());
        facts.append(games == 1 ? QStringLiteral("1 game") : QStringLiteral("%1 games").arg(games));
        // Its install, update, roll back, licences and games are on its own page.
        const QString details = core.Update() ? QStringLiteral("UPDATE AVAILABLE") : QStringLiteral("CORE DETAILS");
        const double details_wide = Advance(small, details) + 26;
        const QRectF details_box(right - details_wide, top + 26, details_wide, 28);
        const double details_lit = Ease(33, 0, ShelfHovered(33, 0));
        if (core.Update()) {
            p.fillRect(details_box, Mix(l.accent, l.ink, details_lit * 0.4));
        } else {
            p.setPen(QPen(Mix(l.rule, l.ink, details_lit), 1));
            p.setBrush(details_lit > 0 ? QBrush(Faded(l.ink, 0.06 * details_lit)) : QBrush(Qt::NoBrush));
            p.drawRect(details_box.adjusted(0.5, 0.5, -0.5, -0.5));
        }
        Put(p, small, details_box.center().x(), details_box.top() + 18, details, core.Update() ? l.ground : l.ink, 2);
        shelf_hits.append({details_box, 33, 0});
        Put(p, head_face, left, top + 46, Paint::Fit(system.toUpper(), head_face, details_box.left() - left - 24), l.ink);
        Put(p, small, left, top + 68, Paint::Fit(facts.join(QStringLiteral(" · ")).toUpper(), small, right - left), l.muted);
    }
    const int last_first = std::max(0, count - shown);
    if (pages_seen != item.label) {
        // Another page: from its top, or where its row in hand is; its rows come in.
        pages_seen = item.label;
        pages_first = std::clamp(chosen - shown + 1, 0, last_first);
        pages_first_at = pages_first;
        pages_bar_at = chosen;
        pages_seen_row = chosen;
        page_t = shelf_still ? 1 : 0;
    } else if (pages_seen_row != chosen) {
        pages_seen_row = chosen;
        pages_first = std::clamp(pages_first, chosen - shown + 1, chosen);
    }
    if (pages_show_to >= 0) {
        pages_first = std::max(pages_first, std::min(chosen, pages_show_to - shown + 1));
        pages_show_to = -1;
    }
    pages_first = std::clamp(pages_first, 0, last_first);
    GlideTo(pages_bar_at, chosen, 0.035);
    shelf_busy = shelf_busy || pages_first_at != pages_first || page_t != 1;

    const double list_tall = rows_room.tall;
    if (popup_page) {
        popup_preview_area = QRectF(right + 24, list_top, ShelfRight + 8 - right - 24, ShelfBottom + 14 - list_top);
    }
    row_places.clear();
    p.fillRect(QRectF(left, list_top, right - left, 1), l.rule);
    p.save();
    p.setClipRect(QRectF(left - 2, list_top + 1, right - left + 4, list_tall));
    p.setOpacity(p.opacity() * page_t);
    p.translate(12 * (1 - page_t) * (1 - page_t), 0);
    // Soft atmospheric wash on the active row (no left selection bar); Nocturne adds its horizontal beam.
    const double bar_y = list_top + 1 + (pages_bar_at - pages_first_at) * row_height;
    if (pages_rows && chosen < count) {
        QLinearGradient wash(left, bar_y, right, bar_y);
        wash.setColorAt(0.0, Faded(l.accent, 0.11));
        wash.setColorAt(0.65, Faded(l.accent, 0.04));
        wash.setColorAt(1.0, Faded(l.accent, 0.0));
        p.fillRect(QRectF(left, bar_y, right - left, row_height - 1), wash);
        if (l.beam) {
            PaintBeam(p, left - 8, right + 8, bar_y + (row_height - 1) * 0.5, l.ink, l.accent, dots_time);
        }
    }
    const int from = std::max(0, static_cast<int>(std::floor(pages_first_at)));
    for (int i = from; i < std::min(count, from + shown + 1); ++i) {
        const Row& row = rows[i];
        const bool on = i == chosen;
        const bool active_row = on && pages_rows;
        const double base = list_top + 22 + (i - pages_first_at) * row_height;
        const bool over = ShelfHovered(6, i) || ShelfHovered(15, i) || ShelfHovered(16, i) || ShelfHovered(ResetHit, i);
        const double lit = Ease(6, i, over);
        const double before_row = p.opacity();
        p.setOpacity(before_row * RowShare(base - 21, row_height, list_top + list_tall));
        const QRectF area = QRectF(left, base - 22, right - left, row_height).intersected(QRectF(left, list_top, right - left, list_tall));
        row_places.insert(i, area);
        // The value, with room at its right for the sign of what the row is. A switch is its
        // own value; what else is said of it stays.
        QString said = row.value;
        if (row.sign == Sign::Switch) {
            static const QRegularExpression state(QStringLiteral("^(ON|OFF)( · |$)"), QRegularExpression::CaseInsensitiveOption);
            said.remove(state);
        }
        const double value_right = right - 49;
        const bool grouped = row.nest == 1 || row.nest == 2;
        // A group's settings are set in under it, a line joining them to it.
        const bool inside = row.nest == 3 || row.nest == 4;
        const double label_left = left + 16 + (grouped ? 20 : inside ? 34 : 0);
        const QString label = Labelled(page_name, row.title);
        // A long value has the room that its label leaves. A folder's name loses its middle: its
        // end says which folder it is.
        const double value_room = std::max(std::min(290.0, (right - left) * 0.42), value_right - label_left - Advance(name, label) - (row.yours ? 110 : 32));
        const bool path = said.contains(QLatin1Char('/')) || said.contains(QLatin1Char('\\'));
        const QString fit_val = said.isEmpty() ? QString()
                                : path         ? QFontMetricsF(value).elidedText(Capitals(said), Qt::ElideMiddle, value_room)
                                               : Paint::Fit(Capitals(said), value, value_room);
        double value_left = value_right - (fit_val.isEmpty() ? 0 : Advance(value, fit_val));
        // RESET, for a changed row in hand or under the pointer.
        const bool reset = row.yours && !renaming && (active_row || over);
        const QString reset_said = QStringLiteral("RESET");
        const QRectF reset_box(value_left - (fit_val.isEmpty() ? 0 : 12) - Advance(tiny, reset_said) - 16, base - 16, Advance(tiny, reset_said) + 16, 21);
        value_left = reset ? reset_box.left() : value_left;
        // A core's option says where an inherited value comes from, or which cores have their own.
        const bool side_note = core_head && !reset && !row.meta.isEmpty() && (row.steps || grouped);
        const double room = value_left - 16 - label_left - (side_note ? 200 : 0);
        const QString label_str = Paint::Fit(label, name, room);
        const double row_top = base - 22, row_mid = row_top + row_height * 0.5;
        if (inside) {
            p.fillRect(QRectF(left, row_top, right - left, row_height), Faded(l.ink, 0.035));
            const QColor line = Mix(l.rule, l.muted, 0.5);
            p.fillRect(QRectF(left + 21, row_top, 2, (row.nest == 4 ? row_mid : row_top + row_height) - row_top), line);
            if (row.nest == 4) {
                p.fillRect(QRectF(left + 21, row_mid - 1, 14, 2), line);
            }
        }
        if (grouped) {
            // The group's arrow: pointing at its name while closed, down while open.
            const QColor ink = on || row.nest == 2 ? l.ink : Mix(RowInk(l), l.ink, lit);
            const double cx = left + 22, cy = base - 6;
            QPainterPath arrow;
            if (row.nest == 1) {
                arrow.moveTo(cx - 2.5, cy - 5);
                arrow.lineTo(cx + 2.5, cy);
                arrow.lineTo(cx - 2.5, cy + 5);
            } else {
                arrow.moveTo(cx - 5, cy - 2.5);
                arrow.lineTo(cx, cy + 2.5);
                arrow.lineTo(cx + 5, cy - 2.5);
            }
            p.save();
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(ink, 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPath(arrow);
            p.restore();
        }
        if (side_note) {
            Put(p, tiny, value_left - 16, base - 1, Paint::Fit(row.meta, tiny, 180), QuietInk(l), 1);
        }
        if (active_row) {
            PutHalo(p, name, label_left, base, label_str, l.ink, l.accent, dots_time, light_ground);
        } else {
            Put(p, name, label_left, base, label_str, on || row.nest == 2 ? l.ink : Mix(RowInk(l), l.ink, lit));
        }
        if (row.yours) {
            // A changed row is marked; RESET and Backspace put it back.
            p.fillRect(QRectF(left + 6, base - 9, 5, 5), l.accent);
        }
        shelf_hits.append({area, 6, i});
        const QColor value_ink = on ? l.ink : row.dim ? QuietInk(l) : Mix(QuietInk(l), l.ink, lit);
        if (!fit_val.isEmpty()) {
            // Without the name's glow, which small type is hard to read in.
            Put(p, value, value_right, base - 1, fit_val, value_ink, 1);
        }
        if (!renaming) {
            PaintSign(p, row, i, base - 5, right, active_row ? l.ink : value_ink, active_row);
            if (row.sign == Sign::Number) {
                shelf_hits.append({QRectF(right - 46, base - 22, 22, row_height).intersected(area), 15, i});
                shelf_hits.append({QRectF(right - 24, base - 22, 24, row_height).intersected(area), 16, i});
            }
        }
        if (reset) {
            const double reset_lit = Ease(ResetHit, i, ShelfHovered(ResetHit, i));
            p.setPen(QPen(Mix(l.rule, l.ink, reset_lit), 1));
            p.setBrush(reset_lit > 0 ? QBrush(Faded(l.ink, 0.08 * reset_lit)) : QBrush(Qt::NoBrush));
            p.drawRect(reset_box.adjusted(0.5, 0.5, -0.5, -0.5));
            Put(p, tiny, reset_box.center().x(), base - 2, reset_said, Mix(QuietInk(l), l.ink, reset_lit), 2);
            shelf_hits.append({QRectF(reset_box.left() - 4, base - 22, reset_box.width() + 8, row_height).intersected(area), ResetHit, i});
        }
        p.setOpacity(before_row);
        p.fillRect(QRectF(left, base + row_height - 22, right - left, 1), Faded(l.rule, 0.65));
    }
    p.restore();
    if (count > shown) {
        // Scrollbar track and draggable thumb showing the visible portion of the list.
        const QRectF track(right + 12, list_top + 1, 2, list_tall - 1);
        const double lit = Ease(18, 0, ShelfHovered(18, 0) || pages_drag == 2);
        p.fillRect(track, Faded(l.rule, 0.7));
        p.fillRect(QRectF(track.left() - lit, track.top() + track.height() * pages_first_at / count, 2 + 2 * lit, track.height() * shown / count),
                   Mix(l.muted, l.ink, lit));
        shelf_hits.append({track.adjusted(-10, 0, 10, 0), 18, 0});
    }
    p.restore();
    p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
    if (!notice.isEmpty()) {
        const QFont say = ShelfFont(l.text, 14);
        Put(p, say, SheetW / 2, 676, Paint::Fit(notice, say, ShelfRight - ShelfLeft), l.ink, 2);
        return;
    }
    if (!pages_rows && !renaming) {
        PutKeys(p, tiny, ShelfRight, 674,
                {{QStringLiteral("↑"), Qt::Key_Up}, {QStringLiteral("↓ SECTION"), Qt::Key_Down}, {QStringLiteral("ENTER OPEN"), Qt::Key_Return},
                 {QStringLiteral("/ SEARCH"), Qt::Key_Slash},
                 {pages_back ? QStringLiteral("ESC BACK TO GAME") : QStringLiteral("ESC LIBRARY"), Qt::Key_Escape}});
        return;
    }
    QList<QPair<QString, int>> row_keys{{QStringLiteral("↑"), Qt::Key_Up},
                                        {QStringLiteral("↓ ROW"), Qt::Key_Down},
                                        {QStringLiteral("←"), Qt::Key_Left},
                                        {QStringLiteral("→ CHANGE"), Qt::Key_Right},
                                        {QStringLiteral("Q"), Qt::Key_Q},
                                        {QStringLiteral("E SECTION"), Qt::Key_E},
                                        {QStringLiteral("ENTER SELECT"), Qt::Key_Return},
                                        {QStringLiteral("BACKSPACE RESET"), Qt::Key_Backspace}};
    if (one_core) {
        row_keys.append({QStringLiteral("F5 DETAILS"), Qt::Key_F5});
    }
    row_keys.append({QStringLiteral("/ SEARCH"), Qt::Key_Slash});
    row_keys.append({core_head ? QStringLiteral("ESC CORES") : QStringLiteral("ESC SECTIONS"), Qt::Key_Escape});
    PutKeys(p, tiny, ShelfRight, 674, row_keys);
}

/// Text hooks are tried with the game the next time OCR reads it, from the first again.
void HomeWindow::TryHooksOf(const QString& id) {
    Lines::Sources sources = Lines::Load(SharedFolder());
    for (Lines::Title& title : sources.titles) {
        if (title.id == id) {
            title.hooks = QStringLiteral("try");
            title.tried.clear();
        }
    }
    if (!Lines::Save(SharedFolder(), sources)) {
        sounds.Play(Sound::Refuse);
        Say(QStringLiteral("Couldn't save the change. Check that Furoshiki's data folder can be written"));
        return;
    }
    sounds.Play(Sound::Select);
    hooks_to_try.remove(id);
    Say(QStringLiteral("Text hooks will be tried the next time you read this game"));
    update();
}

void HomeWindow::PaintStage(QPainter& p) {
    const ShelfLook& l = *shelf_look;
    const QList<ShelfTitle>& titles = ShelfTitles();
    if (shelf_choice >= titles.size()) {
        return;
    }
    const ShelfTitle& title = titles[shelf_choice];
    const Game& game = title.game;
    const TitleRecord record = RecordOf(game.id);
    const QFont small = ShelfFont(l.mono, 11, 0.14);
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont value = ShelfFont(l.mono, 12.5, 0.05);

    // The head: the way back, which title of how many, and its ID.
    double x = ShelfLeft;
    x += Put(p, small, x, 49, QStringLiteral("‹  LIBRARY"), ShelfHovered(4, 0) ? l.ink : l.muted);
    x += Put(p, small, x, 49, QStringLiteral(" · "), l.muted);
    Put(p, small, x, 49, QStringLiteral("%1 OF %2").arg(shelf_choice + 1).arg(titles.size()), l.muted);
    double right = ShelfRight;
    right -= Put(p, small, right, 49, shelf_minute, l.ink, 1);
    Put(p, small, right, 49, game.id.toUpper() + QStringLiteral(" · "), l.muted, 1);
    p.fillRect(QRectF(ShelfLeft, 64, ShelfRight - ShelfLeft, 1), l.rule);
    shelf_hits.append({QRectF(ShelfLeft, 30, 140, 30), 4, 0});

    // Its cover at the right, whole and at its own shape (a Switch case, a DVD case, a jewel
    // case...): as tall as the page lets, or as wide as the right half does; never cut.
    const QPixmap cover = TitleCover(game);
    QRectF plate(ShelfRight - 330, ShelfTop, 330, ShelfBottom - ShelfTop);
    if (cover.isNull()) {
        Paint::PaintFill(p, plate, SystemArt(title.system));
    } else {
        const double shape = static_cast<double>(cover.width()) / std::max(1, cover.height());
        const double tall = ShelfBottom - ShelfTop, most = 500;
        const QSizeF size = tall * shape <= most ? QSizeF(tall * shape, tall) : QSizeF(most, most / shape);
        plate = QRectF(ShelfRight - size.width(), ShelfTop, size.width(), size.height());
        p.save();
        p.setOpacity(p.opacity() * BoxAlpha(game, 1));
        p.drawPixmap(plate, cover, QRectF(0, 0, cover.width(), cover.height()));
        p.restore();
    }
    p.setPen(QPen(l.rule, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(plate.adjusted(0.5, 0.5, -0.5, -0.5));
    PaintCornerTicks(p, plate, l.accent, 8.0);
    PaintBoxArtKey(p, plate, game);

    // Its name, as large as three lines of the column let it be.
    const double column = plate.left() - 48 - ShelfLeft;
    const QString said = ShelfTitleOf(game.id, game.title);
    const bool japanese = HasJapanese(said);
    const QString name = japanese ? said : said.toUpper();
    const QRectF name_box(ShelfLeft, ShelfTop + 6, column, 168);
    int size = japanese ? 60 : 54;
    for (; size > 18; size -= 2) {
        const QFont face = japanese ? ShelfFont(l.text, size) : ShelfFont(l.display, size, 0.01);
        const QRectF need = QFontMetricsF(face).boundingRect(QRectF(0, 0, column, 2000), Qt::TextWordWrap | Qt::AlignLeft, name);
        if (need.height() <= name_box.height() && need.width() <= column + 1) {
            break;
        }
    }
    p.setFont(japanese ? ShelfFont(l.text, size) : ShelfFont(l.display, size, 0.01));
    p.setPen(l.ink);
    p.drawText(name_box, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, name);
    if (!japanese && HasJapanese(game.title)) {
        // Its own name, as the game writes it, small under the English.
        const QFont own = ShelfFont(l.text, 15);
        Put(p, own, ShelfLeft, name_box.bottom() + 22, Paint::Fit(ShelfName(game.title), own, column), l.muted);
    }

    // The one filled thing: the key that plays it.
    const QRectF key(ShelfLeft, ShelfTop + 214, 280, 44);
    p.fillRect(key, ShelfHovered(3, 0) ? Faded(l.ink, 0.82) : l.ink);
    const TrackerTitle* tracked = TrackerOf(game.id);
    const qint64 read = tracked != nullptr ? tracked->read : game.chars;
    const QString day = tracked != nullptr ? std::max(tracked->last, game.last_day) : game.last_day;
    Put(p, ShelfFont(l.display, 13, 0.16), key.center().x(), key.center().y() + 4.8, KeyWord(game, read),
        l.ground, 2);
    shelf_hits.append({key, 3, 0});
    const double keys_bottom = PaintGameKeys(p, ShelfLeft, key.bottom() + 12, ShelfLeft + column, shelf_choice, game, true);
    // Beside it, the last day read, and where it starts when it was quit with its place kept.
    const qint64 resume = ResumeSaved(game);
    Put(p, small, key.right() + 22, resume > 0 ? key.top() + 17 : key.center().y() + 4,
        IsMissing(game) ? ReadSaid(game) : day.isEmpty() ? (ReadingMode() ? QStringLiteral("NOT STARTED") : QStringLiteral("NOT PLAYED")) : LastWord() + DayText(day, true), l.muted);
    if (resume > 0) {
        PutResumeLine(p, small, key.right() + 22, key.bottom() - 6, resume, l.ink, l.muted, column - (key.right() + 22 - ShelfLeft));
    }
    if (tracked != nullptr && tracked->total > 0) {
        // How far through it: a hairline, filled to what was read.
        const QRectF bar(ShelfLeft, keys_bottom + 16, column, 2);
        p.fillRect(bar, l.rule);
        p.fillRect(QRectF(bar.left(), bar.top(), bar.width() * std::clamp(static_cast<double>(read) / tracked->total, 0.0, 1.0), bar.height()), l.ink);
    }

    // What is known of it, as a table of real things.
    const App* app = AppOf(game.app);
    QList<QPair<QString, QString>> facts;
    // What reads it: a core and its console, or lines and how they come.
    const QString way = Lines::WayOf(game.path);
    Q_UNUSED(app);
    if (!ReadingMode()) {
        facts.append({QStringLiteral("CONSOLE"), SystemShown(game, title.system).toUpper()});
        if (game.active_ms > 0) {
            facts.append({QStringLiteral("PLAY TIME"), PlayClock(game.active_ms)});
        }
    } else {
        facts.append({QStringLiteral("TEXT FROM"),
                  !way.isEmpty() ? Lines::ReadByOf(game.path)
                                 // A game no script reads is read from the emulator's own picture.
                                 : QStringLiteral("%1 · %2").arg(IsMissing(game) ? QStringLiteral("FUROSHIKI SCRIPT") : ReadSaid(game), SystemShown(game, title.system).toUpper())});
    }
    QString from; // whose figures the rows under it are
    // Jiten's figures of the title, from its record; the tracker adds what this reader knows of it.
    QStringList jiten;
    if (record.figures.Known()) {
        jiten.append(QStringLiteral("%1/5 · %2").arg(Home::Jiten::BadgeText(record.figures.difficulty).toUpper(),
                                                     Home::Jiten::WordsText(record.figures.words).toUpper()));
    } else if (record.figures.none) {
        jiten.append(QStringLiteral("NOT ON JITEN"));
    }
    if (tracked != nullptr) {
        from = QStringLiteral("STUDY TRACKER");
        facts.append({QStringLiteral("READ"), tracked->total > 0 ? QStringLiteral("%1 OF %2 CHARACTERS · %3%").arg(CountText(read), CountText(tracked->total))
                                                                       .arg(static_cast<int>(std::lround(100.0 * read / tracked->total)))
                                                                 : QStringLiteral("%1 CHARACTERS").arg(CountText(read))});
        if (tracked->hours > 0) {
            facts.append({QStringLiteral("READING TIME"), QStringLiteral("%1%2%3").arg(PlayClock(static_cast<qint64>(tracked->hours * 3.6e6)),
                                                                              tracked->speed > 0 ? QStringLiteral(" · %1 AN HOUR").arg(CountText(tracked->speed)) : QString(),
                                                                              tracked->sessions > 0 ? QStringLiteral(" · %1 SESSIONS").arg(tracked->sessions) : QString())});
        }
        if (tracked->difficulty > 0 && !record.figures.Known()) {
            jiten.append(QStringLiteral("DIFFICULTY %1").arg(tracked->difficulty, 0, 'f', 2));
        }
        if (tracked->unique > 0) {
            jiten.append(QStringLiteral("%1 DIFFERENT WORDS").arg(CountText(tracked->unique)));
        }
        if (tracked->coverage > 0) {
            jiten.append(QStringLiteral("%1% KNOWN").arg(static_cast<int>(std::lround(tracked->coverage))));
        }
    } else if (game.chars > 0) {
        from = QStringLiteral("THIS DEVICE");
        const double hours = game.active_ms / 3.6e6;
        facts.append({QStringLiteral("READ"), QStringLiteral("%1 CHARACTERS · %2%3").arg(CountText(game.chars), PlayClock(game.active_ms),
                                                                                              hours > 0.05 ? QStringLiteral(" · %1 AN HOUR").arg(CountText(static_cast<qint64>(game.chars / hours))) : QString())});
    }
    if (!jiten.isEmpty()) {
        facts.append({QStringLiteral("JITEN"), jiten.join(QStringLiteral(" · "))});
    }
    if (const auto other = elsewhere.constFind(game.id); other != elsewhere.constEnd() && other->second > game.last_day) {
        // Read on another device since it was read here: its save is fetched as the game starts.
        facts.append({QStringLiteral("OTHER DEVICE"), QStringLiteral("%1 · %2").arg(other->first.toUpper(), DayText(other->second, true).toUpper())});
    }
#ifndef READER_NO_SAVE_SYNC // the guides are the dev line's
    if (!record.guide.isEmpty()) {
        facts.append({QStringLiteral("GUIDE"), record.guide.toUpper().replace(QLatin1Char('-'), QLatin1Char(' '))});
    }
#endif
    const bool art_missing = ArtMissing(game);
    if (art_missing || art_said_of == game.id) {
        const bool looking = art_finder != nullptr && art_finder->Busy() && art_finder->GameId() == game.id;
        facts.append({QStringLiteral("BOX ART"), looking ? QStringLiteral("SEARCHING…") : art_said_of == game.id && !art_said.isEmpty() ? art_said
                                                         : QStringLiteral("MISSING · F TO FIND")});
    }
    const TitleReading& reading = ReadingOf(game.id);
    if (!reading.days.isEmpty()) {
        facts.append({QStringLiteral("30 DAYS"), QString()});
    }
    if (reading.line_count > 0) {
        facts.append({QStringLiteral("BACKLOG"), QStringLiteral("%1 LINES ON THIS DEVICE").arg(CountText(reading.line_count))});
    }
    double y = std::max(ShelfTop + 312, keys_bottom + 54);
    for (const auto& fact : facts) {
        p.fillRect(QRectF(ShelfLeft, y - 19, column, 1), l.rule);
        Put(p, tiny, ShelfLeft, y, fact.first, l.muted);
        Put(p, value, ShelfLeft + 150, y, Paint::Fit(fact.second, value, column - 150 - 130), l.ink);
        if (fact.first == QStringLiteral("READ")) {
            Put(p, tiny, ShelfLeft + column, y, from, l.muted, 1);
        }
        if (fact.first == QStringLiteral("30 DAYS")) {
            // What was read of it here on each of its last days, oldest at the left: bars to scale.
            qint64 most = 1;
            for (const auto& day : reading.days) {
                most = std::max(most, day.second);
            }
            const int count = static_cast<int>(reading.days.size());
            for (int d = 0; d < count; ++d) {
                const double tall = std::max(1.0, 16.0 * reading.days[count - 1 - d].second / most);
                p.fillRect(QRectF(ShelfLeft + 150 + d * 9, y + 2 - tall, 6, tall), l.ink);
            }
            Put(p, tiny, ShelfLeft + column, y, QStringLiteral("BEST DAY %1").arg(CountText(most)), l.muted, 1);
        }
        y += 30;
    }
    // Its people: as the game writes them, and how they are said.
    int more = 0;
    const int room = static_cast<int>((ShelfBottom - 8 - y) / 30) - 0;
    const QList<CastMember> cast = CastOf(record.key, std::clamp(room, 0, 5), &more);
    const QFont person = ShelfFont(l.text, 15.5);
    for (int i = 0; i < cast.size(); ++i) {
        p.fillRect(QRectF(ShelfLeft, y - 19, column, 1), l.rule);
        if (i == 0) {
            Put(p, tiny, ShelfLeft, y, QStringLiteral("NAMES"), l.muted);
        }
        const double at = ShelfLeft + 150 + Put(p, person, ShelfLeft + 150, y + 1, cast[i].name, l.ink);
        Put(p, tiny, at + 16, y, cast[i].romaji.toUpper(), l.muted);
        if (i == cast.size() - 1 && more > 0) {
            Put(p, tiny, ShelfLeft + column, y, QStringLiteral("+ %1 MORE").arg(more), l.muted, 1);
        }
        y += 30;
    }
    p.fillRect(QRectF(ShelfLeft, y - 19, column, 1), l.rule);

    p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
    if (!notice.isEmpty()) {
        const QFont say = ShelfFont(l.text, 14);
        Put(p, say, SheetW / 2, 676, Paint::Fit(notice, say, ShelfRight - ShelfLeft), l.ink, 2);
        return;
    }
    Put(p, small, ShelfLeft, 674, SystemShown(title.game, title.system).toUpper(), l.ink);
    QList<QPair<QString, int>> stage_keys{{QStringLiteral("ENTER ") + KeyWord(game, read), Qt::Key_Return},
                                          {QStringLiteral("←"), Qt::Key_Left}, {QStringLiteral("→ NEXT GAME"), Qt::Key_Right},
                                          {QStringLiteral("↑ LIBRARY"), Qt::Key_Up}};
    if (!IsMissing(game)) {
        stage_keys.append({QStringLiteral("↓ BACKLOG"), Qt::Key_Down});
    }
    if (art_missing) {
        stage_keys.append({QStringLiteral("F BOX ART"), Qt::Key_F});
    }
    if (!IsMissing(game)) {
        stage_keys.append({QStringLiteral("DEL REMOVE"), Qt::Key_Delete});
    }
    stage_keys.append({QStringLiteral("F2 SETTINGS"), Qt::Key_F2});
    PutKeys(p, tiny, ShelfRight, 674, stage_keys);
}

void HomeWindow::PaintShelfBody(QPainter& p) {
    const ShelfLook& l = *shelf_look;
    const QList<ShelfTitle>& titles = ShelfTitles();
    const int count = static_cast<int>(titles.size());

    const QFont small = ShelfFont(l.mono, 11, 0.14);
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);

    if (shelf_layout == 1) {
        PaintLibraryCaseStage(p);
        return;
    }
    if (shelf_layout == 2) {
        PaintLibraryCoverFlow(p);
        return;
    }
    if (shelf_layout == 3) {
        PaintLibraryShelfNeo(p);
        return;
    }
    if (shelf_layout == 4) {
        PaintLibraryStageNeo(p);
        return;
    }
    if (shelf_layout == 5) {
        PaintLibraryFlowNeo(p);
        return;
    }

    p.save();
    p.translate(tab_body_dx, 0);

    // Shelves use a vertical lift layout: the active shelf fills the viewport beside a right-hand
    // floor rail, transitioning vertically when switching consoles (shelf_shift, shelf_fade).
    const double shelf_right = ShelfRight - FloorColumn;
    const auto tint = [&](const Game& game) {
        const QString key = game.id + QLatin1Char('\n') + game.cover;
        if (!shelf_tints.contains(key)) {
            const QPixmap cover = TitleCover(game);
            shelf_tints.insert(key, cover.isNull() ? l.muted : cover.toImage().scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).pixelColor(0, 0));
        }
        return shelf_tints.value(key);
    };
    p.save();
    p.setClipRect(QRectF(0, 66, shelf_right + 1, 578));
    p.translate(0, shelf_shift);
    p.setOpacity(p.opacity() * shelf_fade);
    // The shelves above and below, as a thin line of their titles' colours at the edges.
    for (const int other : {shelf_section - 1, shelf_section + 1}) {
        const QList<Game> games = SectionGames(other);
        const double y = other < shelf_section ? ShelfTop - 13 : ShelfBottom + 8;
        double at = ShelfLeft;
        for (int g = 0; g < games.size() && at < shelf_right; ++g) {
            p.fillRect(QRectF(at, y, std::min(40.0, shelf_right - at), 5), Faded(tint(games[g]), 0.6));
            at += 46;
        }
    }

    const double height = ShelfBottom - ShelfTop;
    // After the last title stands one more spine, which adds a title (wizard_page.inc).
    const int spines = count + AddSpine();
    // The spines' widths: closed ones share what the open one leaves, within their bounds;
    // more than fit go off the side, the open one kept in sight.
    const double room = shelf_right - ShelfLeft;
    const double closed = spines > 1 ? std::clamp((room - SpineOpen - SpineGap * (spines - 1)) / (spines - 1), SpineMin, SpineMax) : 0;
    // A closed title with a real spine uses its spine's natural aspect ratio. When expanded, the
    // cover plate matches the front cover's aspect ratio at full shelf height beside the text column.
    QList<double> widths, lefts, plates;
    double total = 0;
    for (int i = 0; i < spines; ++i) {
        const QPixmap spine = i < count ? ShelfSpine(titles[i].game) : QPixmap();
        const double own = spine.isNull() ? closed : std::clamp((height - SpinePlate) * spine.width() / std::max(1, spine.height()), 26.0, 92.0);
        double open = std::max(0.0, 1 - std::fabs(i - shelf_at));
        open = open * open * (3 - 2 * open);
        double plate = SpineOpen * PlateShare;
        if (i < count && open > 0) {
            const QPixmap cover = TitleCover(titles[i].game);
            if (!cover.isNull()) {
                plate = std::clamp(height * cover.width() / std::max(1, cover.height()), 180.0, 430.0);
            }
        }
        const double whole = i < count ? plate + SpineOpen * (1 - PlateShare) : SpineOpen;
        plates.append(plate);
        lefts.append(total);
        widths.append(own + (whole - own) * open);
        total += widths.last() + SpineGap;
    }
    total -= SpineGap;
    const int before = std::clamp(static_cast<int>(std::floor(shelf_at)), 0, spines - 1);
    const int after = std::min(before + 1, spines - 1);
    const double part = std::clamp(shelf_at - before, 0.0, 1.0);
    const double centre = (lefts[before] + widths[before] / 2) * (1 - part) + (lefts[after] + widths[after] / 2) * part;
    const double camera = total > room ? std::clamp(centre - room / 2, 0.0, total - room) : 0;
    double left = ShelfLeft - camera;
    static QHash<QString, int> title_sizes;
    for (int i = 0; i < count; ++i) {
        double open = std::max(0.0, 1 - std::fabs(i - shelf_at));
        open = open * open * (3 - 2 * open);
        const double width = widths[i];
        const double lift = spine_lift.value(i) * (1 - open);
        const QRectF box(left, ShelfTop - 10 * lift, width, height);
        left += width + SpineGap;
        if (box.right() < 0 || box.left() > shelf_right) {
            continue;
        }
        const ShelfTitle& title = titles[i];
        const Game& game = title.game;
        shelf_hits.append({box.adjusted(0, 0, 0, 10 * lift), 1, i});
        // A missing game's spine lets the page through; open, only its cover does.
        p.save();
        const auto unveil = qScopeGuard([&p] { p.restore(); });
        const double veil = BoxAlpha(game, lift);
        p.setOpacity(p.opacity() * (veil + (1 - veil) * open));
        p.fillRect(box, l.raised);
        const QString console = SystemLabel(library, title.system).toUpper();
        // No game script reads it and OCR does not either: marked, closed and open.
        // How it is read, marked on every spine under its difficulty mark, closed and open.
        const ReadBy how = HowRead(game);
        // A game quit with its place kept has the ribbon under that mark.
        const bool resumes = ResumeSaved(game) > 0;
        const double mark_room = resumes ? 33 : 18;

        if (open < 0.98) {
            // Closed: its cover's own colour as a band, its difficulty mark, its name set down it.
            const double seen = 1 - open;
            const QColor band = tint(game);
            const QPixmap spine = ShelfSpine(game);
            if (!spine.isNull()) {
                // Its real spine, as its box has it, filling the spine here; its difficulty mark on
                // a small plate of the ground so that it can be seen on any picture.
                p.save();
                p.setClipRect(box, Qt::IntersectClip);
                p.setOpacity(p.opacity() * seen);
                const QRectF picture = box.adjusted(0, SpinePlate + mark_room, 0, 0);
                const double scale = std::max(picture.width() / spine.width(), picture.height() / spine.height());
                const QSizeF part(picture.width() / scale, picture.height() / scale);
                p.drawPixmap(picture, spine, QRectF((spine.width() - part.width()) / 2, (spine.height() - part.height()) / 2, part.width(), part.height()));
                p.fillRect(QRectF(box.left(), box.top(), box.width(), SpinePlate + mark_room), l.raised);
                if (const Home::Jiten::Figures figures = RecordOf(game.id).figures; figures.Known()) {
                    p.fillRect(QRectF(box.center().x() - 6, box.top() + 13, 12, 3), Home::Jiten::BandColour(figures.difficulty));
                }
                PutReadBy(p, tiny, box.center().x(), box.top() + 40, how, ReadColour(how), l.muted, false, 1e9, true);
                if (resumes) {
                    PutResumeMark(p, tiny, box.center().x(), box.top() + 55, l.ink, true);
                }
                p.restore();
            }
            p.save();
            p.setClipRect(box, Qt::IntersectClip);
            if (!spine.isNull()) {
                p.setOpacity(0); // drawn above; what follows is the drawn spine's
            }
            p.fillRect(QRectF(box.left(), box.top(), box.width(), 5), Faded(band, seen));
            if (const Home::Jiten::Figures figures = RecordOf(game.id).figures; figures.Known()) {
                // Its Jiten difficulty at a glance: a short bar of the badge's colour.
                p.fillRect(QRectF(box.center().x() - 6, box.top() + 17, 12, 3), Faded(Home::Jiten::BandColour(figures.difficulty), seen));
            }
            PutReadBy(p, tiny, box.center().x(), box.top() + 44, how, Faded(ReadColour(how), seen), l.muted, false, 1e9, true);
            if (resumes) {
                PutResumeMark(p, tiny, box.center().x(), box.top() + 59, Faded(l.ink, seen), true);
            }
            const double from = box.top() + 36 + mark_room, until = box.bottom() - 16 - Advance(tiny, console) - 14;
            const QColor ink = Faded(l.ink, seen * (0.86 + 0.14 * spine_lift.value(i)));
            const QString name = ShelfTitleOf(game.id, game.title);
            if (HasJapanese(name)) {
                const QFont face = ShelfFont(l.text, 17);
                const double cell = 18.6;
                p.setFont(face);
                p.setPen(ink);
                double y = from;
                for (int c = 0; c < name.size(); ++c) {
                    const QChar ch = name[c];
                    if (ch.isSpace()) {
                        y += cell * 0.45;
                        continue;
                    }
                    // A run of Latin letters or figures: one or two stand upright in a cell,
                    // more lie on their side, as in any book set downwards.
                    int run = 0;
                    while (c + run < name.size() && (IsLatin(name[c + run]) || (run > 0 && name[c + run] == QLatin1Char(' ')))) {
                        ++run;
                    }
                    if (run > 0 && !(run == 1 && LiesDown(ch))) {
                        const QString word = name.mid(c, run).trimmed();
                        const double length = word.size() <= 2 ? cell : Advance(face, word) + 4;
                        if (y + length > until) {
                            p.drawText(QRectF(box.center().x() - cell / 2, y, cell, cell), Qt::AlignCenter, QStringLiteral("⋮"));
                            break;
                        }
                        if (word.size() <= 2) {
                            p.drawText(QRectF(box.center().x() - cell, y, cell * 2, cell), Qt::AlignCenter, word);
                        } else {
                            p.save();
                            p.translate(box.center().x(), y + 2);
                            p.rotate(90);
                            p.drawText(QPointF(0, 6.2), word);
                            p.restore();
                        }
                        y += length;
                        c += run - 1;
                        continue;
                    }
                    const bool last_fits = y + cell * 2 > until && c < name.size() - 1;
                    const QRectF at(box.center().x() - cell / 2, y, cell, cell);
                    if (last_fits) {
                        p.drawText(at, Qt::AlignCenter, QStringLiteral("⋮"));
                        break;
                    }
                    if (LiesDown(ch)) {
                        p.save();
                        p.translate(at.center());
                        p.rotate(90);
                        p.drawText(QRectF(-cell / 2, -cell / 2, cell, cell), Qt::AlignCenter, QString(ch));
                        p.restore();
                    } else {
                        p.drawText(at, Qt::AlignCenter, QString(ch));
                    }
                    y += cell;
                }
            } else {
                const QFont face = ShelfFont(l.display, 12.5, 0.06);
                p.save();
                p.translate(box.center().x(), from);
                p.rotate(90);
                Put(p, face, 0, 4.4, Paint::Fit(name.toUpper(), face, until - from), ink);
                p.restore();
            }
            p.save();
            p.translate(box.center().x(), box.bottom() - 16);
            p.rotate(90);
            Put(p, tiny, 0, 3.4, console, Faded(l.muted, seen), 1);
            p.restore();
            p.restore();
        }
        if (open > 0.02) {
            // Open: laid out at its whole width from its left edge, seen through what is open of it.
            p.save();
            p.setClipRect(box, Qt::IntersectClip);
            p.setOpacity(p.opacity() * open);
            const QRectF plate(box.left(), box.top(), plates[i], height);
            const QPixmap cover = TitleCover(game);
            if (cover.isNull()) {
                Paint::PaintFill(p, plate, SystemArt(title.system));
            } else {
                // The whole cover at its own shape: a box wider than the plate lets stands in the
                // middle of it, on the ground; never cut, never stretched.
                const double scale = std::min(plate.width() / cover.width(), plate.height() / cover.height());
                const QSizeF shown(cover.width() * scale, cover.height() * scale);
                p.fillRect(plate, l.ground);
                const QRectF shown_rect(plate.left() + (plate.width() - shown.width()) / 2, plate.top() + (plate.height() - shown.height()) / 2, shown.width(), shown.height());
                p.save();
                p.setOpacity(p.opacity() * BoxAlpha(game, 1));
                p.drawPixmap(shown_rect, cover, QRectF(0, 0, cover.width(), cover.height()));
                p.restore();
                PaintCornerTicks(p, shown_rect, l.accent, 7.0);
            }
            p.fillRect(QRectF(plate.right(), box.top(), 1, height), l.rule);
            const double tx = plate.right() + 28, tw = box.left() + plates[i] + SpineOpen * (1 - PlateShare) - 28 - tx;
            // What reads it: a core and its console, or lines and how they come.
            const QString way = Lines::WayOf(game.path);
            double at = tx + Put(p, small, tx, box.top() + 36, way.isEmpty() ? SystemShown(game, title.system).toUpper() + (IsMissing(game) ? QStringLiteral(" · ") + ReadSaid(game) : ocr_games.contains(game.id) ? QStringLiteral(" · OCR") : QString()) : SystemShown(game, title.system).toUpper() + QStringLiteral(" · ") + Lines::ReadByOf(game.path), SmallAccent(ColoursOf(l)));
            at += Put(p, small, at, box.top() + 36, QStringLiteral(" · "), l.muted);
            const double read_end = PutReadBy(p, small, at + 2, box.top() + 36, how, ReadColour(how), l.muted, how == ReadBy::None, tx + tw - at - 2);
            if (resumes && read_end + 16 < tx + tw) {
                PutResumeMark(p, small, read_end + 10, box.top() + 36, l.ink);
            }

            // Its name, as large as the column and two lines let it be, with Strong Halo.
            const bool light_ground = l.ground.lightness() > 140;
            if (l.beam) {
                PaintBeam(p, box.left() - 4, box.right() + 4, box.top() + 1, l.ink, l.accent, dots_time);
            }
            const QString said = ShelfTitleOf(game.id, game.title);
            const bool japanese = HasJapanese(said);
            const bool has_sub = !japanese && HasJapanese(game.title);
            const QString name = japanese ? said : said.toUpper();
            const QRectF name_box(tx, box.top() + 52, tw, has_sub ? 68 : 86);
            const QString size_key = l.display + (has_sub ? QStringLiteral(":as:") : QStringLiteral(":a:")) + name;
            int size = title_sizes.value(size_key);
            if (size == 0) {
                for (size = japanese ? 34 : 26; size > 14; size -= 2) {
                    const QFont face = japanese ? ShelfFont(l.text, size) : ShelfFont(l.display, size, 0.02);
                    const QRectF need = QFontMetricsF(face).boundingRect(QRectF(0, 0, tw, 2000), Qt::TextWordWrap | Qt::AlignLeft, name);
                    if (need.height() <= name_box.height() && need.width() <= tw + 1) {
                        break;
                    }
                }
                title_sizes.insert(size_key, size);
            }
            const QFont title_face = japanese ? ShelfFont(l.text, size) : ShelfFont(l.display, size, 0.02);
            const QString single_line = Paint::Fit(name, title_face, tw);
            double title_bottom = box.top() + 56 + size + 4;
            if (single_line == name) {
                PutHalo(p, title_face, tx, box.top() + 56 + size, name, l.ink, l.accent, dots_time, light_ground);
            } else {
                p.setFont(title_face);
                p.setPen(l.ink);
                p.drawText(name_box, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, name);
                const QRectF used = QFontMetricsF(title_face).boundingRect(QRectF(0, 0, tw, 2000), Qt::TextWordWrap | Qt::AlignLeft, name);
                title_bottom = box.top() + 52 + std::min(used.height(), name_box.height());
            }
            if (has_sub) {
                const QFont sub = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 12.5);
                Put(p, sub, tx, std::min(title_bottom + 18.0, box.top() + 138.0), Paint::Fit(ShelfName(game.title), sub, tw), l.muted);
            }

            // Story Bookmark: last read line from the title's backlog (omitted when none yet).
            const TitleReading& reading = ReadingOf(game.id);
            if (!reading.lines.isEmpty()) {
                const double bm_top = box.top() + 148;
                const double bm_h = 64;
                QLinearGradient bm_bg(tx, bm_top, tx + tw, bm_top);
                bm_bg.setColorAt(0.0, Faded(l.accent, 0.09));
                bm_bg.setColorAt(1.0, Faded(l.accent, 0.0));
                p.fillRect(QRectF(tx, bm_top, tw, bm_h), bm_bg);
                p.fillRect(QRectF(tx, bm_top, 2.5, bm_h), l.accent);
                const auto& last_line = reading.LastRead();
                const QString who = last_line.speaker.isEmpty() ? QStringLiteral("LAST LINE")
                                                                : QStringLiteral("LAST LINE · ") + last_line.speaker;
                Put(p, tiny, tx + 12, bm_top + 16, Paint::Fit(who, tiny, tw - 90), l.muted);
                Put(p, tiny, tx + tw - 4, bm_top + 16, QStringLiteral("BOOKMARK"), l.muted, 1);
                const QFont jp_face = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 13.5);
                p.setFont(jp_face);
                p.setPen(l.ink);
                p.drawText(QRectF(tx + 12, bm_top + 24, tw - 16, bm_h - 28), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, last_line.text);
            }

            // Its difficulty and words on Jiten, over the figures.
            PutJiten(p, tiny, tx, box.top() + 230, RecordOf(game.id).figures, l.muted, tw);

            // 3-column telemetry + segmented 24-dot progress bar.
            const QFont value = ShelfFont(l.mono, 13.5, 0.04);
            const TrackerTitle* tracked = TrackerOf(game.id);
            const qint64 read = tracked != nullptr ? tracked->read : game.chars;
            const qint64 spent = tracked != nullptr && tracked->hours > 0 ? static_cast<qint64>(tracked->hours * 3.6e6) : game.active_ms;
            const QString day = tracked != nullptr ? std::max(tracked->last, game.last_day) : game.last_day;
            const int pct = tracked != nullptr && tracked->total > 0
                                ? std::clamp(static_cast<int>(std::lround(100.0 * read / tracked->total)), 0, 100)
                                : -1;
            const double tele_top = box.top() + 242;
            if (!IsMissing(game)) { // its figures, which a missing game has none of
            p.fillRect(QRectF(tx, tele_top, tw, 1), l.rule);
            p.fillRect(QRectF(tx, tele_top + 52, tw, 1), l.rule);
            const double c1 = tx, c2 = tx + tw * 0.50, c3 = tx + tw;
            if (ReadingMode()) {
                Put(p, tiny, c1, tele_top + 18, QStringLiteral("CHARACTERS"), l.muted);
            Put(p, value, c1, tele_top + 38, read > 0 ? (pct >= 0 ? QStringLiteral("%1 · %2%").arg(ShortCount(read)).arg(pct) : CountText(read)) : QStringLiteral("0"), l.ink);
            }
            Put(p, tiny, c2, tele_top + 18, QStringLiteral("PLAY TIME"), l.muted, 2);
            Put(p, value, c2, tele_top + 38, PlayClock(spent), l.ink, 2);
            Put(p, tiny, c3, tele_top + 18, LastWord().trimmed(), l.muted, 1);
            Put(p, value, c3, tele_top + 38, day.isEmpty() ? QStringLiteral("—") : DayText(day, true).toUpper(), l.ink, 1);

            // Segmented dot progress bar (24 dots).
            const int dots_n = 24;
            const double dot_step = std::min(11.0, (tw - 6.0) / std::max(1, dots_n - 1));
            const int lit_dots = pct >= 0 ? std::clamp(pct * dots_n / 100, 0, dots_n)
                                          : (read > 0 ? std::clamp(static_cast<int>(std::min<qint64>(read / 10000 + 1, dots_n)), 1, dots_n) : 0);
            p.save();
            p.setPen(Qt::NoPen);
            for (int d = 0; d < (ReadingMode() ? dots_n : 0); ++d) {
                p.setBrush(d < lit_dots ? (d >= std::max(0, lit_dots - 3) ? l.accent : l.ink) : Faded(l.muted, 0.26));
                p.drawEllipse(QPointF(tx + 3 + d * dot_step, tele_top + 69), 2.7, 2.7);
            }
            p.restore();

            // Recent 14-day session sparkline for this game.
            if (ReadingMode()) {
            const double sp_top = tele_top + 96;
            qint64 sp_max = 1;
            const int sp_n = 14;
            QList<qint64> sp_vals(sp_n, 0);
            const int have_days = std::min<int>(sp_n, static_cast<int>(reading.days.size()));
            for (int d = 0; d < have_days; ++d) {
                const qint64 v = reading.days[have_days - 1 - d].second;
                sp_vals[sp_n - have_days + d] = v;
                sp_max = std::max(sp_max, v);
            }
            Put(p, tiny, tx, sp_top, QStringLiteral("RECENT 14 DAYS"), l.muted);
            Put(p, tiny, tx + tw, sp_top, have_days > 0 ? QStringLiteral("PEAK · %1").arg(ShortCount(sp_max)) : QStringLiteral("NO SESSIONS"), l.muted, 1);
            const double bar_gap = 4.0;
            const double bar_w = (tw - bar_gap * (sp_n - 1)) / sp_n;
            const double bar_base = sp_top + 38;
            for (int d = 0; d < sp_n; ++d) {
                const double bx = tx + d * (bar_w + bar_gap);
                if (sp_vals[d] <= 0) {
                    p.fillRect(QRectF(bx, bar_base - 2, bar_w, 2), Faded(l.muted, 0.22));
                } else {
                    const double bh = std::max(4.0, 28.0 * sp_vals[d] / sp_max);
                    p.fillRect(QRectF(bx, bar_base - bh, bar_w, bh), sp_vals[d] == sp_max ? l.accent : Faded(l.ink, 0.56));
                }
            }

            }

            }

            // Actions: CONTINUE (accent) + BACKLOG (ghost, when lines exist).
            const bool has_log = reading.line_count > 0;
            const double btn_w = has_log ? (tw - 10) * 0.56 : tw;
            const QRectF key(tx, box.bottom() - 54, btn_w, 38);
            p.fillRect(key, ShelfHovered(3, 0) ? Faded(l.accent, 0.84) : l.accent);
            if (open > 0.5) {
                shelf_hits.append({key, 3, 0});
            }
            const QFont key_face = ShelfFont(l.display, 11, 0.16);
            Put(p, key_face, key.center().x(), key.center().y() + 4.0, KeyWord(game, read), KeyInk(l.accent, l.ground), 2);
            if (has_log) {
                const QRectF bkey(key.right() + 10, box.bottom() - 54, tw - btn_w - 10, 38);
                p.setPen(QPen(ShelfHovered(24, 0) ? l.ink : l.rule, 1));
                p.setBrush(Qt::NoBrush);
                p.drawRect(bkey.adjusted(0.5, 0.5, -0.5, -0.5));
                if (open > 0.5) {
                    shelf_hits.append({bkey, 24, 0});
                }
                Put(p, key_face, bkey.center().x(), bkey.center().y() + 4.0, QStringLiteral("BACKLOG"), l.ink, 2);
            }
            p.restore();
        }
        // Its edge: a hairline, the open one's in ink.
        p.setPen(QPen(open > 0.5 ? l.ink : l.rule, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
    }

    // The spine that adds a title: a plus and those words down it; open, the three ways in
    // and the key that begins.
    if (const QRectF box(left, ShelfTop, widths[count], height); box.right() >= 0 && box.left() <= shelf_right) {
        double open = std::max(0.0, 1 - std::fabs(count - shelf_at));
        open = open * open * (3 - 2 * open);
        shelf_hits.append({box, 1, count});
        if (open < 0.98) {
            p.save();
            p.setClipRect(box, Qt::IntersectClip);
            const double seen = 1 - open;
            Put(p, ShelfFont(l.text, 17), box.center().x(), box.top() + 31, QStringLiteral("＋"), Faded(l.ink, seen), 2);
            const QFont face = ShelfFont(l.display, 12.5, 0.06);
            p.translate(box.center().x(), box.top() + 46);
            p.rotate(90);
            Put(p, face, 0, 4.4, QStringLiteral("ADD GAME"), Faded(l.muted, seen));
            p.restore();
        }
        if (open > 0.02) {
            p.save();
            p.setClipRect(box, Qt::IntersectClip);
            p.setOpacity(p.opacity() * open);
            const double tx = box.left() + 28, tw = SpineOpen - 56;
            const double at = tx + Put(p, small, tx, box.top() + 36, QStringLiteral("＋"), SmallAccent(ColoursOf(l)));
            // An empty shelf because Show games hides every game says so.
            const QString empty = !all_games && !Systems().isEmpty() ? QStringLiteral(" · NO GAMES WITH A GAME SCRIPT") : QStringLiteral(" · LIBRARY IS EMPTY");
            Put(p, small, at, box.top() + 36, count == 0 ? empty : QStringLiteral(" · NEW"), l.muted);
            Put(p, ShelfFont(l.display, 32, 0.02), tx, box.top() + 104, QStringLiteral("ADD GAME"), l.ink);
            // Hint text for unscripted games in the library, explaining OCR and where to find scripts.
            QString hint;
            if (!unread_games.isEmpty() && scripts != nullptr && scripts->Work().busy) {
                // Scripts are currently being fetched and installed via ScriptShelf::InstallFound.
                hint = unread_games.size() == 1 ? QStringLiteral("1 game found. Getting its game script…")
                                                : QStringLiteral("%1 games found. Getting their game scripts…").arg(unread_games.size());
            } else if (!unread_games.isEmpty()) {
                hint = unread_games.size() == 1
                           ? QStringLiteral("1 game in the library has no script yet. Use OCR to read it, or check Settings › Game scripts for updates.")
                           : QStringLiteral("%1 games in the library have no script yet. Use OCR to read them, or check Settings › Game scripts for updates.")
                                 .arg(unread_games.size());
            } else if (count == 0) {
                hint = QStringLiteral("Press Add to choose a games folder, a single game file, or a PC window. Game scripts for found games install automatically.");
            }
            if (!hint.isEmpty()) {
                p.setFont(ShelfFont(l.mono, 11.5, 0.03));
                p.setPen(l.muted);
                p.drawText(QRectF(tx, box.top() + 132, tw, box.bottom() - 190 - (box.top() + 132)),
                           Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, hint);
            }
            const QList<QPair<QString, QString>> doors = {{QStringLiteral("FOLDER, DISC OR FILE"), QStringLiteral("EMULATOR")},
                                                          {QStringLiteral("GAME WINDOW"), QStringLiteral("TEXT HOOK · OCR")},
                                                          {QStringLiteral("TEXTHOOKER"), QStringLiteral("OR CLIPBOARD")}};
            double y = box.bottom() - 150;
            for (int d = 0; d < doors.size(); ++d) {
                p.fillRect(QRectF(tx, y - 17, tw, 1), l.rule);
                const double name = tx + Put(p, tiny, tx, y, QString(QChar('A' + d)), SmallAccent(ColoursOf(l)));
                Put(p, ShelfFont(l.display, 10.5, 0.08), name + 18, y, doors[d].first, l.ink);
                Put(p, tiny, tx + tw, y, doors[d].second, l.muted, 1);
                y += 26;
            }
            const QRectF key(tx, box.bottom() - 62, tw, 36);
            p.fillRect(key, l.ink);
            Put(p, ShelfFont(l.display, 12, 0.16), key.center().x(), key.center().y() + 4.4, QStringLiteral("ADD"), l.ground, 2);
            p.restore();
        }
        p.setPen(QPen(open > 0.5 ? l.ink : l.rule, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
    }

    p.restore();

    // The floors: halo-only console rail on the right (no hard vertical bar).
    const QStringList sections = ShelfSections();
    const QFont floor_font = FloorFont(l.display);
    const double floor_left = ShelfRight - FloorColumn + 18;
    const bool light_ground = l.ground.lightness() > 140;
    for (int i = 0; i <= sections.size(); ++i) {
        const double y = ShelfTop + 10 + i * FloorStep(sections.size());
        const bool here = i == shelf_section;
        const QString name = i == 0 ? QStringLiteral("ALL") : SystemLabel(library, sections[i - 1]).toUpper();
        const QString fit_name = Paint::Fit(name, floor_font, FloorColumn - 42);
        if (here) {
            PutHalo(p, floor_font, ShelfRight - 4, y + 22, fit_name, l.ink, l.accent, dots_time, light_ground, 1);
        } else {
            Put(p, floor_font, ShelfRight - 4, y + 22, fit_name, ShelfHovered(10, i) ? l.ink : Faded(l.muted, 0.72), 1);
        }
        Put(p, tiny, floor_left, y + 22, QString::number(SectionGames(i).size()), Faded(here ? l.ink : l.muted, 0.65));
        shelf_hits.append({QRectF(floor_left - 8, y, ShelfRight - floor_left + 8, FloorStep(sections.size()) - 2), 10, i});
    }

    p.restore();
    // The foot: which shelf this is, and the keys; or what the page has to say.
    p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
    if (!notice.isEmpty()) {
        const QFont say = ShelfFont(l.text, 14);
        Put(p, say, SheetW / 2, 676, Paint::Fit(notice, say, ShelfRight - ShelfLeft), l.ink, 2);
        return;
    }
    if (shelf_sorting) {
        PaintSortLine(p, 674);
        return;
    }
    PutKeys(p, tiny, ShelfRight, 674,
            WithMusic({{QStringLiteral("↑"), Qt::Key_Up}, {QStringLiteral("↓ CONSOLE"), Qt::Key_Down}, {QStringLiteral("←"), Qt::Key_Left},
             {QStringLiteral("→ BROWSE"), Qt::Key_Right}, {QStringLiteral("ENTER OPEN"), Qt::Key_Return}, {QStringLiteral("Q / E TAB"), Qt::Key_E},
             {QStringLiteral("ESC QUIT"), Qt::Key_Escape}}));
}

ScriptWork HomeWindow::FoundScriptWork() const {
    return scripts != nullptr && !unread_games.isEmpty() ? scripts->Work() : ScriptWork{};
}

void HomeWindow::PaintLibraryCaseStage(QPainter& p) {
    // The case stage: the title in hand large at the top, and under it the games' cases lying in
    // a stack, each showing its real spine (its own picture, else one drawn in its console's look,
    // as Furoshiki for Android draws it). Everything moves on the springs of StepFlow: the stack
    // scrolls, the case in hand slides out of it, the cover above follows with its own depth, a
    // console's cases come in from the side one after another.
    const ShelfLook& l = *shelf_look;
    const bool light_ground = l.ground.lightness() > 140;
    const QList<ShelfTitle>& titles = ShelfTitles();
    const int count = static_cast<int>(titles.size());
    const QStringList sections = ShelfSections();
    const QFont small = ShelfFont(l.mono, 11, 0.14);
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont mono = ShelfFont(l.mono, 11.5, 0.08);
    const QFont row_face = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 14.5);
    const QFont key_face = ShelfFont(l.display, 11, 0.16);
    const double w_all = ShelfRight - ShelfLeft;
    const double pos = flow_pos.at;
    const double open = flow_open.at;
    const double enter = flow_enter.at;
    const double device = p.worldTransform().m11() * (p.device() != nullptr ? p.device()->devicePixelRatioF() : 1.0);

    p.save();
    p.translate(tab_body_dx, 0);

    // ---- Console navigation header (y = 65..129) ----
    const int section_count = static_cast<int>(sections.size()) + 1;
    const double hero_in = std::clamp(enter * 1.4, 0.0, 1.0);
    const double hero_dx = (1 - enter) * flow_dir * 110;
    {
        auto short_name = [&](int sec) {
            return sec == 0 ? QStringLiteral("ALL") : SystemLabel(library, sections.value(sec - 1)).toUpper();
        };
        const double cx = (ShelfLeft + ShelfRight) * 0.5;
        const QFont nav_face = ShelfFont(l.display, 12.5, 0.14);
        const QFont arrow_face = ShelfFont(l.mono, 11, 0.0);
        const QFont head_face = ShelfFont(l.display, 22, 0.14);

        if (section_count > 1) {
            const int prev_sec = (shelf_section + section_count - 1) % section_count;
            const int next_sec = (shelf_section + 1) % section_count;
            const QString prev_lbl = short_name(prev_sec);
            const QString next_lbl = short_name(next_sec);

            const bool prev_hot = ShelfHovered(11, Qt::Key_Left);
            const QRectF prev_pill(ShelfLeft, 86, 26, 18);
            p.save();
            p.setPen(Qt::NoPen);
            p.setBrush(prev_hot ? l.accent : l.ink);
            p.drawRoundedRect(prev_pill, 9, 9);
            p.restore();
            Put(p, arrow_face, prev_pill.center().x(), prev_pill.center().y() + 4.0, QStringLiteral("←"), l.ground, 2);
            const double pw = Put(p, nav_face, ShelfLeft + 34, 99, prev_lbl, prev_hot ? l.ink : l.muted);
            shelf_hits.append({QRectF(ShelfLeft - 4, 74, 34 + pw + 14, 42), 11, Qt::Key_Left});

            const bool next_hot = ShelfHovered(11, Qt::Key_Right);
            const QRectF next_pill(ShelfRight - 26, 86, 26, 18);
            p.save();
            p.setPen(Qt::NoPen);
            p.setBrush(next_hot ? l.accent : l.ink);
            p.drawRoundedRect(next_pill, 9, 9);
            p.restore();
            Put(p, arrow_face, next_pill.center().x(), next_pill.center().y() + 4.0, QStringLiteral("→"), l.ground, 2);
            const double nw = Put(p, nav_face, ShelfRight - 34, 99, next_lbl, next_hot ? l.ink : l.muted, 1);
            shelf_hits.append({QRectF(ShelfRight - 34 - nw - 10, 74, 34 + nw + 14, 42), 11, Qt::Key_Right});
        }

        const QString cur_short = short_name(shelf_section);
        const QString cur_full = shelf_section == 0 ? QStringLiteral("ALL CONSOLES") : sections.value(shelf_section - 1).toUpper();
        const int owned = ShelfOwned();
        const QString cur_sub = QStringLiteral("%1 · %2 %3").arg(cur_full).arg(owned).arg(owned == 1 ? QStringLiteral("GAME") : QStringLiteral("GAMES"));
        p.save();
        p.setOpacity(p.opacity() * hero_in);
        p.translate((1 - enter) * flow_dir * 28, 0);
        PutHalo(p, head_face, cx, 95, cur_short, l.ink, l.accent, dots_time, light_ground, 2);
        Put(p, tiny, cx, 111, cur_sub, l.muted, 2);
        p.restore();

        if (section_count > 1) {
            const double pip_w = section_count > 12 ? 12.0 : 18.0;
            const double pip_gap = 5.0;
            const double total_w = section_count * pip_w + (section_count - 1) * pip_gap;
            const double start_x = cx - total_w * 0.5;
            for (int i = 0; i < section_count; ++i) {
                const double px = start_x + i * (pip_w + pip_gap);
                const bool on = i == shelf_section;
                const bool hot = ShelfHovered(10, i);
                p.fillRect(QRectF(px, 119, pip_w, 3), on ? l.accent : (hot ? l.ink : Faded(l.rule, 0.9)));
                shelf_hits.append({QRectF(px - 2, 113, pip_w + 4, 15), 10, i});
            }
        }
        p.fillRect(QRectF(ShelfLeft, 129, w_all, 1), l.rule);
    }

    // ---- The title in hand (y = 136..322) ----
    // Its cover and the one it takes over from: each where the stack has it, the cover moving
    // further than the words beside it (two depths), tipped a little by the stack's speed.
    const double tilt = std::clamp(-flow_pos.speed * 2.6, -14.0, 14.0);
    for (int idx = static_cast<int>(std::floor(pos)); idx <= static_cast<int>(std::floor(pos)) + 1; ++idx) {
        const double d = idx - pos;
        double alpha = std::clamp(1 - std::fabs(d) * 1.3, 0.0, 1.0) * hero_in;
        if (idx < 0 || idx >= count || alpha <= 0.01) {
            continue;
        }
        alpha *= BoxAlpha(titles[idx].game, 1);
        const ShelfTitle& title = titles[idx];
        const QPixmap cover = TitleCover(title.game);
        const QRectF plate(-72, -88, 144, 176);
        QRectF dst = plate;
        if (!cover.isNull()) {
            const double sc = std::min(plate.width() / cover.width(), plate.height() / cover.height());
            dst = QRectF(-cover.width() * sc / 2, -cover.height() * sc / 2, cover.width() * sc, cover.height() * sc);
        }
        p.save();
        p.setOpacity(p.opacity() * alpha);
        QTransform at;
        at.translate(ShelfLeft + 14 + 72 + hero_dx * 1.25, 229 + d * 64 - 10 * open);
        if (std::fabs(tilt) > 0.05) {
            at.rotate(tilt, Qt::XAxis);
        }
        const double grow = (1 - 0.06 * std::min(1.0, std::fabs(d))) * (1 + 0.08 * open);
        at.scale(grow, grow);
        p.setTransform(at, true);
        // The case's own spine as its left edge, in shadow.
        const QRectF edge(dst.left() - 12, dst.top(), 12, dst.height());
        const QPixmap spine = ShelfSpine(title.game);
        if (!spine.isNull()) {
            p.drawPixmap(edge, spine, QRectF(0, 0, spine.width(), spine.height()));
        } else {
            p.fillRect(edge, Faded(l.raised, 0.9));
        }
        QLinearGradient side(edge.left(), 0, edge.right(), 0);
        side.setColorAt(0, QColor(0, 0, 0, 70));
        side.setColorAt(1, QColor(0, 0, 0, 150));
        p.fillRect(edge, side);
        if (cover.isNull()) {
            Paint::PaintFill(p, dst, SystemArt(title.system));
        } else {
            p.drawPixmap(dst, cover, QRectF(0, 0, cover.width(), cover.height()));
        }
        p.setPen(QPen(l.rule, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(dst.adjusted(0.5, 0.5, -0.5, -0.5));
        if (std::fabs(d) < 0.5) {
            PaintCornerTicks(p, dst, l.accent, 6.0);
        }
        p.restore();
    }

    // Its words, on a nearer depth than the cover.
    const double text_d = shelf_choice - pos;
    p.save();
    p.setOpacity(p.opacity() * std::clamp(1 - std::fabs(text_d) * 1.6, 0.0, 1.0) * hero_in);
    p.translate(hero_dx * 0.7, text_d * 24 - 6 * open);
    if (shelf_choice < count) {
        const ShelfTitle& title = titles[shelf_choice];
        const Game& game = title.game;
        const double ix = ShelfLeft + 186;
        const double iw = ShelfRight - 220 - ix - 20;
        const TrackerTitle* tracked = TrackerOf(game.id);
        const qint64 read = tracked != nullptr ? tracked->read : game.chars;
        const qint64 spent = tracked != nullptr && tracked->hours > 0 ? static_cast<qint64>(tracked->hours * 3.6e6) : game.active_ms;
        const QString day = tracked != nullptr ? std::max(tracked->last, game.last_day) : game.last_day;
        const int pct = tracked != nullptr && tracked->total > 0 ? std::clamp(static_cast<int>(std::lround(100.0 * read / tracked->total)), 0, 100) : -1;

        const QString said = ShelfTitleOf(game.id, game.title);
        const bool jp = HasJapanese(said);
        const QFont tface = jp ? ShelfFont(l.text, 26) : ShelfFont(l.display, 24, 0.03);
        PutHalo(p, tface, ix, 190, Paint::Fit(jp ? said : said.toUpper(), tface, iw), l.ink, l.accent, dots_time, light_ground);
        if (!jp && HasJapanese(game.title)) {
            const QFont sub = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 12.5);
            Put(p, sub, ix, 212, Paint::Fit(ShelfName(game.title), sub, iw), l.muted);
        }

        const double jiten_end = PutJiten(p, tiny, ix, 229, RecordOf(game.id).figures, l.muted, iw);
        {
            const double at = jiten_end > ix ? jiten_end + 16 : ix;
            const double read_end = PutReadBy(p, tiny, at, 229, HowRead(game), ReadColour(HowRead(game)), l.muted, true, iw - (at - ix), false,
                                              ReadSaid(game));
            if (ResumeSaved(game) > 0 && read_end + 16 < ix + iw) {
                PutResumeMark(p, tiny, read_end + 10, 229, l.ink);
            }
        }
        const QString meta = IsMissing(game) ? QString() : !ReadingMode() ? PlayedText(spent, day) : QStringLiteral("%1 CH%2 · %3 · LAST %4")
                                 .arg(CountText(read), pct >= 0 ? QStringLiteral(" (%1%)").arg(pct) : QString(), PlayClock(spent),
                                      day.isEmpty() ? QStringLiteral("—") : DayText(day, true).toUpper());
        Put(p, mono, ix, 247, Paint::Fit(meta, mono, iw), l.ink);
        const int dots_n = 28;
        const int lit_dots = pct >= 0 ? std::clamp(pct * dots_n / 100, 0, dots_n)
                                      : (read > 0 ? std::clamp(static_cast<int>(std::min<qint64>(read / 10000 + 1, dots_n)), 1, dots_n) : 0);
        p.save();
        p.setPen(Qt::NoPen);
        for (int d = 0; d < (ReadingMode() && !IsMissing(game) ? dots_n : 0); ++d) {
            p.setBrush(d < lit_dots ? (d >= std::max(0, lit_dots - 4) ? l.accent : l.ink) : Faded(l.muted, 0.26));
            p.drawEllipse(QPointF(ix + 3 + d * 11.0, 269), 2.8, 2.8);
        }
        p.restore();
        const TitleReading& reading = ReadingOf(game.id);
        if (!reading.lines.isEmpty()) {
            const QFont jp_face = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 12.5);
            Put(p, jp_face, ix, 301, Paint::Fit(reading.lines.last().text, jp_face, iw), Faded(l.ink, 0.72));
        }

        const QRectF ckey(ShelfRight - 210, 178, 210, 40);
        p.fillRect(ckey, ShelfHovered(3, 0) ? Faded(l.accent, 0.84) : l.accent);
        shelf_hits.append({ckey, 3, 0});
        Put(p, key_face, ckey.center().x(), ckey.center().y() + 4.0, KeyWord(game, read), KeyInk(l.accent, l.ground), 2);
        if (reading.line_count > 0) {
            const QRectF bkey(ShelfRight - 210, 228, 210, 38);
            p.setPen(QPen(ShelfHovered(24, 0) ? l.ink : l.rule, 1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(bkey.adjusted(0.5, 0.5, -0.5, -0.5));
            shelf_hits.append({bkey, 24, 0});
            Put(p, key_face, bkey.center().x(), bkey.center().y() + 4.0, QStringLiteral("BACKLOG"), l.ink, 2);
        }
    } else {
        PutHalo(p, ShelfFont(l.display, 26, 0.03), ShelfLeft, 196, QStringLiteral("ADD GAME"), l.ink, l.accent, dots_time, light_ground);
        Put(p, mono, ShelfLeft, 228, QStringLiteral("Press Enter to add a game from file, window, or texthooker"), l.muted);
    }
    p.restore();
    p.fillRect(QRectF(ShelfLeft, 326, w_all, 1), l.rule);

    // ---- The stack of cases (y = 334..628, seven rows shown) ----
    const int total = count + AddSpine(); // and the case that adds a game
    const int shown = 7;
    const double row_h = 42.0, top_y = 334.0;
    const double list_top = flow_list.at;
    p.save();
    p.setClipRect(QRectF(ShelfLeft - 30, 328, w_all + 60, shown * row_h + 6), Qt::IntersectClip);
    // The mark of the title in hand glides between the rows on the same spring as the stack.
    const double mark_y = top_y + (pos - list_top) * row_h;
    {
        p.save();
        p.setOpacity(p.opacity() * hero_in);
        QLinearGradient wash(ShelfLeft, 0, ShelfRight, 0);
        wash.setColorAt(0.0, Faded(l.accent, 0.13));
        wash.setColorAt(0.65, Faded(l.accent, 0.04));
        wash.setColorAt(1.0, Faded(l.accent, 0.0));
        p.fillRect(QRectF(ShelfLeft, mark_y, w_all, row_h), wash);
        if (l.beam) {
            PaintBeam(p, ShelfLeft - 8, ShelfRight + 8, mark_y + row_h * 0.5, l.ink, l.accent, dots_time);
        }
        p.restore();
    }
    const double case_h = 30; // the spine's height on the sheet, at its most
    const int from = std::max(0, static_cast<int>(std::floor(list_top)) - 1);
    const int to = std::min(total - 1, static_cast<int>(std::ceil(list_top)) + shown);
    for (int idx = from; idx <= to; ++idx) {
        const double slot = idx - list_top;
        const bool on = idx == shelf_choice;
        // Coming in after a change of console: row after row from the side.
        const double delay = 0.05 * std::clamp(slot, 0.0, 7.0);
        const double e = std::clamp((enter - delay) / (1 - delay), 0.0, 1.2);
        double alpha = std::clamp(e * 1.6, 0.0, 1.0) * std::clamp(1 + slot, 0.0, 1.0) * std::clamp(shown - slot, 0.0, 1.0);
        if (!on) {
            alpha *= 1 - 0.55 * open;
        }
        if (alpha <= 0.01) {
            continue;
        }
        const double dx = (1 - e) * flow_dir * 180;
        // As a title opens, the others make way above and below it.
        const double away = on ? 0 : open * (idx < shelf_choice ? -1 : 1) * 10 * std::min(3, std::abs(idx - shelf_choice));
        const double ry = top_y + slot * row_h + away;
        const double closeness = std::max(0.0, 1 - std::fabs(idx - pos));
        const double hover = spine_lift.value(idx, 0);
        const double pull = 26 * closeness + 9 * hover + (on ? 70 * open : 0);
        const double yc = ry + row_h * 0.5;
        p.save();
        p.setOpacity(p.opacity() * alpha);
        p.translate(dx, 0);
        const double x0 = ShelfLeft + 110 + pull;
        const double sh = case_h - 6 + 6 * closeness;
        if (idx < count) {
            const ShelfTitle& t = titles[idx];
            const Game& g = t.game;
            const QFont sys_face = ShelfFont(l.display, 9.5, 0.08);
            Put(p, sys_face, ShelfLeft + 10, ry + 19, Paint::Fit(SystemLabel(library, t.system).toUpper(), sys_face, 90), on ? l.ink : l.muted);
            const ReadBy how = HowRead(t.game);
            const double read_end = PutReadBy(p, sys_face, ShelfLeft + 10, ry + 33, how, ReadColour(how), l.muted, false);
            if (ResumeSaved(g) > 0) {
                PutResumeMark(p, sys_face, read_end + 6, ry + 33, on ? l.ink : l.muted);
            }
            QColor tint;
            const QPixmap laid = CaseSpine(g, case_h * device, &tint);
            double len = 300;
            p.save();
            p.setOpacity(p.opacity() * BoxAlpha(g, closeness));
            if (!laid.isNull()) {
                len = sh * laid.width() / laid.height();
                const double cap = 560;
                const QRectF src(0, 0, laid.width() * std::min(1.0, cap / len), laid.height());
                len = std::min(len, cap);
                const QRectF face(x0, yc - sh / 2, len, sh);
                const double depth = 3 + 4 * closeness;
                // Its shadow on the floor, left behind a little as it comes out.
                QLinearGradient shade(0, face.bottom(), 0, face.bottom() + 4 + 5 * closeness);
                shade.setColorAt(0, QColor(0, 0, 0, static_cast<int>(70 + 60 * closeness)));
                shade.setColorAt(1, QColor(0, 0, 0, 0));
                p.fillRect(QRectF(face.left() - pull * 0.3 + 4, face.bottom(), len, 4 + 5 * closeness), shade);
                // The case's top and its end, seen a little from above.
                const QColor body = tint.isValid() ? tint : l.raised;
                p.setPen(Qt::NoPen);
                p.setBrush(body.lighter(light_ground ? 112 : 135));
                p.drawPolygon(QPolygonF({face.topLeft(), face.topRight(), face.topRight() + QPointF(depth * 0.8, -depth),
                                         face.topLeft() + QPointF(depth * 0.8, -depth)}));
                p.setBrush(body.darker(150));
                p.drawPolygon(QPolygonF({face.topRight(), face.topRight() + QPointF(depth * 0.8, -depth),
                                         face.bottomRight() + QPointF(depth * 0.8, -depth), face.bottomRight()}));
                p.drawPixmap(face, laid, src);
                p.setPen(QPen(on ? Faded(l.accent, 0.4 + 0.6 * closeness) : Faded(l.rule, 0.8), on ? 1.2 : 1));
                p.setBrush(Qt::NoBrush);
                p.drawRect(face.adjusted(0.5, 0.5, -0.5, -0.5));
                len += depth;
            } else {
                const QRectF pill(x0, yc - sh / 2, len, sh);
                p.fillRect(pill, Faded(l.raised, 0.65));
                const SpineStyle* st = SpineStyleOf(t.system);
                p.fillRect(QRectF(pill.left(), pill.top(), 3.5, pill.height()), st != nullptr ? st->body : l.accent);
            }
            p.restore();
            const double lx = x0 + len + 14;
            const double room = ShelfRight - 370 - lx;
            if (room > 50) {
                const QString label = Paint::Fit(ShelfTitleOf(g.id, g.title), row_face, room);
                if (on) {
                    PutHalo(p, row_face, lx, ry + 26, label, l.ink, l.accent, dots_time, light_ground);
                } else {
                    Put(p, row_face, lx, ry + 26, label, Faded(l.ink, 0.72));
                }
            }
            Put(p, tiny, ShelfRight - 250, ry + 25, g.id.toUpper(), l.muted, 1);
            const TrackerTitle* tr = TrackerOf(g.id);
            const qint64 ch = tr != nullptr ? tr->read : g.chars;
            const qint64 ms = tr != nullptr && tr->hours > 0 ? static_cast<qint64>(tr->hours * 3.6e6) : g.active_ms;
            const QString dy = tr != nullptr ? std::max(tr->last, g.last_day) : g.last_day;
            Put(p, mono, ShelfRight - 170, ry + 25, ch > 0 ? CountText(ch) + QStringLiteral(" CH") : ReadingMode() && !IsMissing(g) ? QStringLiteral("—") : QString(), on ? l.ink : l.muted, 1);
            Put(p, mono, ShelfRight - 6, ry + 25, IsMissing(g) ? ReadSaid(g) : dy.isEmpty() ? PlayClock(ms) : QStringLiteral("%1 · %2").arg(DayText(dy, true).toUpper(), PlayClock(ms)), l.muted, 1);
        } else {
            // The case that adds a game: an empty one, drawn in outline.
            const QRectF ghost(x0, yc - sh / 2, 260, sh);
            QPen dash(on ? l.accent : Faded(l.rule, 0.9), 1, Qt::DashLine);
            p.setPen(dash);
            p.setBrush(Qt::NoBrush);
            p.drawRect(ghost.adjusted(0.5, 0.5, -0.5, -0.5));
            const QString add_lbl = QStringLiteral("＋ ADD GAME");
            if (on) {
                PutHalo(p, row_face, ghost.left() + 16, ry + 26, add_lbl, l.ink, l.accent, dots_time, light_ground);
            } else {
                Put(p, row_face, ghost.left() + 16, ry + 26, add_lbl, l.muted);
            }
        }
        p.fillRect(QRectF(ShelfLeft, ry + row_h - 1, w_all, 1), Faded(l.rule, 0.45));
        p.restore();
        if (slot > -0.5 && slot < shown - 0.5) {
            shelf_hits.append({QRectF(ShelfLeft, ry, w_all, row_h), 1, idx});
        }
    }
    p.restore();

    p.restore();
    p.fillRect(QRectF(ShelfLeft, 646, w_all, 1), l.rule);
    if (PaintNotice(p)) {
        return;
    }
    PutKeys(p, tiny, ShelfRight, 674,
            WithMusic({{QStringLiteral("↑"), Qt::Key_Up}, {QStringLiteral("↓ GAME"), Qt::Key_Down}, {QStringLiteral("←"), Qt::Key_Left},
             {QStringLiteral("→ CONSOLE"), Qt::Key_Right}, {QStringLiteral("ENTER OPEN"), Qt::Key_Return}, {QStringLiteral("Q / E TAB"), Qt::Key_E},
             {QStringLiteral("ESC QUIT"), Qt::Key_Escape}}));
}

void HomeWindow::PaintLibraryCoverFlow(QPainter& p) {
    // The cover flow: the covers in a row on a dark floor with their reflections, the one in hand
    // facing out, the others turned towards it in depth. They move on the springs of StepFlow:
    // the row slides and leans with its speed and settles, a title opening comes forward as the
    // others make way, a console's covers rise in after a change of console, the far ones last.
    const ShelfLook& l = *shelf_look;
    const bool light_ground = l.ground.lightness() > 140;
    const QList<ShelfTitle>& titles = ShelfTitles();
    const int count = static_cast<int>(titles.size());
    const QStringList sections = ShelfSections();
    const QFont small = ShelfFont(l.mono, 11, 0.14);
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont mono = ShelfFont(l.mono, 11.5, 0.08);
    const QFont key_face = ShelfFont(l.display, 11, 0.16);
    const double area_w = ShelfRight - FloorColumn - ShelfLeft;
    const double center_x = ShelfLeft + area_w * 0.5;
    const double pos = flow_pos.at;
    const double open = flow_open.at;
    const double enter = flow_enter.at;
    const double device = p.worldTransform().m11() * (p.device() != nullptr ? p.device()->devicePixelRatioF() : 1.0);

    p.save();
    p.translate(tab_body_dx, 0);

    // ---- The covers (y = 80..478) ----
    const int total = count + AddSpine();
    const double floor_y = 478;
    QList<int> order;
    for (int idx = static_cast<int>(std::floor(pos)) - 3; idx <= static_cast<int>(std::floor(pos)) + 4; ++idx) {
        if (idx >= 0 && idx < total && std::fabs(idx - pos) < 3.3) {
            order.append(idx);
        }
    }
    std::sort(order.begin(), order.end(), [pos](int a, int b) { return std::fabs(a - pos) > std::fabs(b - pos); });
    const double lean = std::clamp(-flow_pos.speed * 2.0, -12.0, 12.0);
    const double spread = 1 + 0.5 * open;
    const QRectF stage_area(ShelfLeft - 10, 70, area_w + 20, floor_y - 70);
    const auto paint_covers = [&](QPainter& p, QList<Hit>& hits) {
        for (const int idx : order) {
            const double d = idx - pos;
            const double ad = std::fabs(d);
            const double side = std::clamp(d, -1.0, 1.0);
            const bool chosen = idx == shelf_choice;
            const double x = center_x + (ad <= 1 ? d * 222 : (d > 0 ? 1 : -1) * (222 + (ad - 1) * 112)) * spread;
            const double hover = spine_lift.value(idx, 0);
            const double delay = 0.08 * std::min(ad, 3.0);
            const double e = std::clamp((enter - delay) / (1 - delay), 0.0, 1.25);
            double y = 266 - (chosen ? 18 * open : 0) - 10 * hover + (1 - e) * flow_dir * 150 * (1 + 0.35 * ad);
            double alpha = std::clamp(1 - 0.16 * std::min(ad, 1.0) - 0.26 * std::max(0.0, ad - 1), 0.0, 1.0) *
                           std::clamp(3.2 - ad, 0.0, 1.0) * std::clamp(e * 1.5, 0.0, 1.0);
            if (!chosen) {
                alpha *= 1 - 0.6 * open;
            }
            if (alpha <= 0.01) {
                continue;
            }
            const double grow = (1 - 0.24 * std::min(ad, 1.0) - 0.07 * std::max(0.0, ad - 1)) * (chosen ? 1 + 0.12 * open : 1);
            QSizeF size(244, 350);
            QPixmap shown, below;
            if (idx < count) {
                // The case behind the cover is drawn at this opacity too, and the two add up.
                alpha *= BoxAlpha(titles[idx].game, chosen ? 0.3 : 0);
                const QPixmap cover = TitleCover(titles[idx].game);
                if (!cover.isNull()) {
                    const double aspect = static_cast<double>(cover.width()) / cover.height();
                    size = aspect * 350 > 300 ? QSizeF(300, 300 / aspect) : QSizeF(std::max(180.0, 350 * aspect), 350);
                    const QPair<QPixmap, QPixmap> made = FlowCover(titles[idx].game, size * device * 1.12);
                    shown = made.first;
                    below = made.second;
                }
            }
            // Standing on the floor: a shorter cover stands as low as a tall one.
            y += (350 - size.height()) / 2;
            const QRectF card(-size.width() / 2, -size.height() / 2, size.width(), size.height());
            // Each title is a case in three dimensions: the cover in front, its spine on the
            // left side, the case's top and its open edge, turned on the Y axis towards the one in
            // hand and seen a little from above. The faces are projected by hand (an eye 1024 in
            // front, as QTransform's own turn has it) and each picture is mapped onto its face.
            QColor tint;
            QPixmap spine;
            double depth = 0;
            if (idx < count) {
                const Game& g = titles[idx].game;
                const QPixmap raw = ShelfSpine(g);
                depth = raw.isNull() ? 24.0 : std::clamp(size.height() * raw.width() / std::max(1, raw.height()), 12.0, 60.0);
                CaseSpine(g, 8, &tint);
                spine = FlowSpine(g, QSizeF(depth, size.height()) * device * 1.12);
            }
            const QColor body = tint.isValid() ? tint : l.raised;
            const double rad = 3.14159265358979 / 180, turn = (-side * 50 + lean) * rad, pitch = 8 * rad;
            const double tc = std::cos(turn), ts = std::sin(turn), pc = std::cos(pitch), ps = std::sin(pitch);
            struct Seen { double x, y, t; };
            // z is the depth behind the cover; t is towards the eye.
            const auto seen = [&](double lx, double ly, double lz) {
                lx *= grow, ly *= grow, lz *= grow;
                const double sx = lx * tc + lz * ts, st = lx * ts - lz * tc;
                return Seen{sx, ly * pc + st * ps, st * pc - ly * ps};
            };
            const auto on_screen = [&](double lx, double ly, double lz) {
                const Seen v = seen(lx, ly, lz);
                const double f = 1 / std::max(0.2, 1 - v.t / 1024);
                return QPointF(x + v.x * f, y + v.y * f);
            };
            const auto faces_eye = [&](double cx, double cy, double cz, double nx, double ny, double nz) {
                const Seen c = seen(cx, cy, cz);
                const Seen n = {nx * tc + nz * ts, ny * pc + (nx * ts - nz * tc) * ps, (nx * ts - nz * tc) * pc - ny * ps};
                return -n.x * c.x - n.y * c.y + n.t * (1024 - c.t) > 0;
            };
            const auto onto = [&](const QPixmap& pix, const QPolygonF& quad) {
                QTransform map;
                if (QTransform::quadToQuad(QPolygonF(QRectF(pix.rect())), quad, map)) {
                    p.save();
                    p.setTransform(map, true);
                    p.drawPixmap(0, 0, pix);
                    p.restore();
                }
            };
            const double w2 = size.width() / 2, h2 = size.height() / 2, h = size.height();
            const QPolygonF front({on_screen(-w2, -h2, 0), on_screen(w2, -h2, 0), on_screen(w2, h2, 0), on_screen(-w2, h2, 0)});
            QTransform at;
            QTransform::quadToQuad(QPolygonF(card), front, at);
            p.save();
            p.setOpacity(p.opacity() * alpha);
            p.setPen(Qt::NoPen);
            QRectF bounds = front.boundingRect();
            if (idx < count) {
                // The reflections first, the floor being under all of it.
                const double reach = h * 0.3;
                if (!below.isNull()) {
                    onto(below, QPolygonF({on_screen(-w2, h2 + 3, 0), on_screen(w2, h2 + 3, 0), on_screen(w2, h2 + 3 + reach, 0), on_screen(-w2, h2 + 3 + reach, 0)}));
                }
                for (const int end : {-1, 1}) {
                    if (faces_eye(end * w2, 0, depth / 2, end, 0, 0)) {
                        const QPolygonF mirror({on_screen(end * w2, h2 + 3, 0), on_screen(end * w2, h2 + 3, depth), on_screen(end * w2, h2 + 3 + reach, depth), on_screen(end * w2, h2 + 3 + reach, 0)});
                        QLinearGradient fade(mirror[0], mirror[3]);
                        fade.setColorAt(0, Faded(end < 0 ? body : body.darker(160), 0.3));
                        fade.setColorAt(1, Faded(body, 0));
                        p.setBrush(fade);
                        p.drawPolygon(mirror);
                    }
                }
                // The spine on the left, read from the back of the case to its front.
                if (faces_eye(-w2, 0, depth / 2, -1, 0, 0)) {
                    const QPolygonF face({on_screen(-w2, -h2, depth), on_screen(-w2, -h2, 0), on_screen(-w2, h2, 0), on_screen(-w2, h2, depth)});
                    if (!spine.isNull()) {
                        onto(spine, face);
                    } else {
                        p.setBrush(body.darker(120));
                        p.drawPolygon(face);
                    }
                    p.setBrush(QColor(0, 0, 0, static_cast<int>(30 + 40 * std::fabs(ts))));
                    p.drawPolygon(face);
                    bounds = bounds.united(face.boundingRect());
                }
                // The open edge on the right: the case's plastic, darker.
                if (faces_eye(w2, 0, depth / 2, 1, 0, 0)) {
                    const QPolygonF face({on_screen(w2, -h2, 0), on_screen(w2, -h2, depth), on_screen(w2, h2, depth), on_screen(w2, h2, 0)});
                    QLinearGradient edge(face[0], face[1]);
                    edge.setColorAt(0, body.darker(150));
                    edge.setColorAt(1, body.darker(230));
                    p.setBrush(edge);
                    p.drawPolygon(face);
                    bounds = bounds.united(face.boundingRect());
                }
                // Its top, lit from above.
                if (faces_eye(0, -h2, depth / 2, 0, -1, 0)) {
                    const QPolygonF face({on_screen(-w2, -h2, depth), on_screen(w2, -h2, depth), on_screen(w2, -h2, 0), on_screen(-w2, -h2, 0)});
                    p.setBrush(body.lighter(light_ground ? 112 : 140));
                    p.drawPolygon(face);
                }
            }
            p.setTransform(at, true);
            if (idx < count) {
                if (!shown.isNull()) {
                    p.drawPixmap(card, shown, QRectF(shown.rect()));
                } else {
                    Paint::PaintFill(p, card, SystemArt(titles[idx].system));
                }
                p.setPen(QPen(ad < 0.5 ? l.accent : l.rule, ad < 0.5 ? 1.5 : 1.0));
                p.setBrush(Qt::NoBrush);
                p.drawRect(card.adjusted(0.5, 0.5, -0.5, -0.5));
                if (ad < 0.5) {
                    PaintCornerTicks(p, card, l.accent, 9.0);
                }
            } else {
                p.fillRect(card, Faded(l.raised, 0.72));
                p.setPen(QPen(ad < 0.5 ? l.accent : l.rule, 1, Qt::DashLine));
                p.setBrush(Qt::NoBrush);
                p.drawRect(card.adjusted(0.5, 0.5, -0.5, -0.5));
                Put(p, ShelfFont(l.display, 16, 0.12), 0, 4, QStringLiteral("＋ ADD GAME"), l.ink, 2);
            }
            p.restore();
            hits.append({bounds, 1, idx});
        }
    };
    // At rest the covers are one picture at the screen's pixels, made again only when something
    // about them changes: the dot matrix behind them still moves thirty times a second, and the
    // covers turned in depth took a third of such a frame.
    bool hovering = false;
    for (auto lift = spine_lift.cbegin(); lift != spine_lift.cend(); ++lift) {
        hovering = hovering || (lift.value() != 0 && lift.value() != 1);
    }
    const bool resting = !FlowMoving() && !hovering && tab_body_dx == 0;
    QString key = QStringLiteral("%1|%2|%3|%4|%5|%6|").arg(l.key).arg(shelf_section).arg(shelf_choice).arg(flow_open.to).arg(device).arg(count);
    for (auto lift = spine_lift.cbegin(); lift != spine_lift.cend(); ++lift) {
        key += QStringLiteral("h%1:%2,").arg(lift.key()).arg(lift.value());
    }
    for (const int idx : order) {
        key += QString::number(idx < count ? TitleCover(titles[idx].game).cacheKey() : 0) +
               (idx < count && IsMissing(titles[idx].game) ? QLatin1Char('m') : QLatin1Char(','));
    }
    if (resting) {
        if (flow_layer.isNull() || key != flow_layer_key) {
            const QSize pixels(static_cast<int>(std::ceil(stage_area.width() * device)), static_cast<int>(std::ceil(stage_area.height() * device)));
            QImage made(pixels, QImage::Format_ARGB32_Premultiplied);
            made.fill(Qt::transparent);
            QPainter q(&made);
            q.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
            q.scale(device, device);
            q.translate(-stage_area.topLeft());
            flow_layer_hits.clear();
            paint_covers(q, flow_layer_hits);
            q.end();
            flow_layer = made;
            flow_layer_key = key;
        }
        p.drawImage(stage_area, flow_layer, QRectF(flow_layer.rect()));
        shelf_hits.append(flow_layer_hits);
    } else {
        flow_layer = QImage();
        p.save();
        p.setClipRect(stage_area, Qt::IntersectClip);
        paint_covers(p, shelf_hits);
        p.restore();
    }

    // ---- What is known of it, under the floor (y = 482..626) ----
    p.fillRect(QRectF(ShelfLeft, 480, area_w, 1), l.rule);
    if (l.beam) {
        PaintBeam(p, ShelfLeft, ShelfLeft + area_w, 480.5, l.ink, l.accent, dots_time);
    }
    const double text_d = shelf_choice - pos;
    p.save();
    p.setOpacity(p.opacity() * std::clamp(1 - std::fabs(text_d) * 1.6, 0.0, 1.0) * std::clamp(enter * 1.4, 0.0, 1.0));
    p.translate(text_d * 34, (1 - enter) * flow_dir * 40 - 6 * open);
    if (shelf_choice < count) {
        const ShelfTitle& t = titles[shelf_choice];
        const Game& g = t.game;
        const TrackerTitle* tr = TrackerOf(g.id);
        const qint64 read = tr != nullptr ? tr->read : g.chars;
        const qint64 spent = tr != nullptr && tr->hours > 0 ? static_cast<qint64>(tr->hours * 3.6e6) : g.active_ms;
        const int pct = tr != nullptr && tr->total > 0 ? std::clamp(static_cast<int>(std::lround(100.0 * read / tr->total)), 0, 100) : -1;
        // The badges begin at the left edge; a PC game's system and core come first.
        const QString core_line = CoreShown(g).isEmpty() ? QString() : SystemShown(g, t.system).toUpper();
        const double id_end = core_line.isEmpty() ? ShelfLeft - 16 : ShelfLeft + Put(p, tiny, ShelfLeft, 504, core_line, l.muted);
        const double jiten_end = PutJiten(p, tiny, id_end + 16, 504, RecordOf(g.id).figures, l.muted, area_w - 360 - (id_end + 16 - ShelfLeft));
        const double read_end = PutReadBy(p, tiny, jiten_end + (jiten_end > id_end + 16 ? 16 : 0), 504, HowRead(g), ReadColour(HowRead(g)),
                                          l.muted, true, ShelfLeft + area_w - 360 - jiten_end - 16, false, ReadSaid(g));
        if (ResumeSaved(g) > 0 && read_end + 16 < ShelfLeft + area_w - 360) {
            PutResumeMark(p, tiny, read_end + 10, 504, l.ink);
        }
        const QString said = ShelfTitleOf(g.id, g.title);
        const bool jp = HasJapanese(said);
        const QFont tface = jp ? ShelfFont(l.text, 28) : ShelfFont(l.display, 26, 0.03);
        PutHalo(p, tface, ShelfLeft, 546, Paint::Fit(jp ? said : said.toUpper(), tface, area_w - 360), l.ink, l.accent, dots_time, light_ground);

        const int dots_n = 20;
        const int lit_dots = pct >= 0 ? std::clamp(pct * dots_n / 100, 0, dots_n)
                                      : (read > 0 ? std::clamp(static_cast<int>(std::min<qint64>(read / 10000 + 1, dots_n)), 1, dots_n) : 0);
        p.save();
        p.setPen(Qt::NoPen);
        for (int d = 0; d < (ReadingMode() && !IsMissing(g) ? dots_n : 0); ++d) {
            p.setBrush(d < lit_dots ? (d >= std::max(0, lit_dots - 3) ? l.accent : l.ink) : Faded(l.muted, 0.26));
            p.drawEllipse(QPointF(ShelfLeft + 3 + d * 10.5, 578), 2.7, 2.7);
        }
        p.restore();
        Put(p, mono, ShelfLeft + (ReadingMode() ? dots_n * 10.5 + 16 : 0), 582,
            IsMissing(g) ? QString() : !ReadingMode() ? PlayedText(spent, g.last_day)
                           : QStringLiteral("%1 CH%2 · %3").arg(CountText(read), pct >= 0 ? QStringLiteral(" · %1%").arg(pct) : QString(), PlayClock(spent)), l.muted);

        const TitleReading& reading = ReadingOf(g.id);
        const bool has_log = reading.line_count > 0;
        const QRectF ckey(ShelfLeft + area_w - (has_log ? 316 : 186), 532, 180, 42);
        p.fillRect(ckey, ShelfHovered(3, 0) ? Faded(l.accent, 0.84) : l.accent);
        shelf_hits.append({ckey, 3, 0});
        Put(p, key_face, ckey.center().x(), ckey.center().y() + 4.0, KeyWord(g, read), KeyInk(l.accent, l.ground), 2);
        if (has_log) {
            const QRectF bkey(ckey.right() + 10, 532, 126, 42);
            p.setPen(QPen(ShelfHovered(24, 0) ? l.ink : l.rule, 1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(bkey.adjusted(0.5, 0.5, -0.5, -0.5));
            shelf_hits.append({bkey, 24, 0});
            Put(p, key_face, bkey.center().x(), bkey.center().y() + 4.0, QStringLiteral("BACKLOG"), l.ink, 2);
        }
    } else {
        PutHalo(p, ShelfFont(l.display, 26, 0.03), ShelfLeft, 546, QStringLiteral("ADD GAME"), l.ink, l.accent, dots_time, light_ground);
    }
    p.restore();

    // The consoles at the right, a mark beside the one in hand that slides to the next.
    const QFont floor_font = FloorFont(l.display);
    const double floor_left = ShelfRight - FloorColumn + 18;
    p.fillRect(QRectF(floor_left - 12, ShelfTop + 10 + flow_floor.at * FloorStep(sections.size()) + 10, 3, 17), l.accent);
    for (int i = 0; i <= sections.size(); ++i) {
        const double y = ShelfTop + 10 + i * FloorStep(sections.size());
        const bool here = i == shelf_section;
        const QString name = i == 0 ? QStringLiteral("ALL") : SystemLabel(library, sections[i - 1]).toUpper();
        const QString fit_name = Paint::Fit(name, floor_font, FloorColumn - 42);
        if (here) {
            PutHalo(p, floor_font, ShelfRight - 4, y + 22, fit_name, l.ink, l.accent, dots_time, light_ground, 1);
        } else {
            Put(p, floor_font, ShelfRight - 4, y + 22, fit_name, ShelfHovered(10, i) ? l.ink : Faded(l.muted, 0.72), 1);
        }
        Put(p, tiny, floor_left, y + 22, QString::number(SectionGames(i).size()), Faded(here ? l.ink : l.muted, 0.65));
        shelf_hits.append({QRectF(floor_left - 8, y, ShelfRight - floor_left + 8, FloorStep(sections.size()) - 2), 10, i});
    }

    p.restore();
    p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
    if (PaintNotice(p)) {
        return;
    }
    PutKeys(p, tiny, ShelfRight, 674,
            WithMusic({{QStringLiteral("←"), Qt::Key_Left}, {QStringLiteral("→ GAME"), Qt::Key_Right}, {QStringLiteral("↑"), Qt::Key_Up},
             {QStringLiteral("↓ CONSOLE"), Qt::Key_Down}, {QStringLiteral("ENTER OPEN"), Qt::Key_Return}, {QStringLiteral("Q / E TAB"), Qt::Key_E},
             {QStringLiteral("ESC QUIT"), Qt::Key_Escape}}));
}

bool HomeWindow::PaintNotice(QPainter& p) const {
    if (notice.isEmpty()) {
        return false;
    }
    const QFont say = ShelfFont(shelf_look->text, 14);
    Put(p, say, SheetW / 2, 676, Paint::Fit(notice, say, ShelfRight - ShelfLeft), shelf_look->ink, 2);
    return true;
}

#include "neo_shelf.inc"
