// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "line_titles.h"

#include <cmath>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>
#include <QUrl>
#include "line_feed.h"
#include "reader/desktop/json_file.h"

namespace Home::Lines {

namespace {
bool IsWay(const QString& by) {
    return by == QStringLiteral("websocket") || by == QStringLiteral("clipboard") || by == QStringLiteral("ocr") || by == QStringLiteral("hook");
}

bool IsEngine(const QString& engine) {
    return engine == QStringLiteral("agent") || engine == QStringLiteral("luna") || engine == QStringLiteral("textractor");
}

bool HasHook(const Title& title) {
    return IsEngine(title.engine) && !title.process.trimmed().isEmpty() && (title.engine != QStringLiteral("agent") || !title.script.isEmpty());
}

QStringList Strings(const QJsonValue& value) {
    QStringList out;
    for (const QJsonValue& one : value.toArray()) {
        if (!one.toString().isEmpty()) {
            out.append(one.toString());
        }
    }
    return out;
}

QJsonArray RectJson(const QRectF& r) {
    return QJsonArray{r.x(), r.y(), r.width(), r.height()};
}

QRectF RectOf(const QJsonValue& value) {
    const QJsonArray r = value.toArray();
    return r.size() == 4 ? CleanArea(QRectF(r[0].toDouble(), r[1].toDouble(), r[2].toDouble(), r[3].toDouble())) : QRectF();
}

QList<Box> BoxesOf(const QJsonValue& value) {
    QList<Box> boxes;
    for (const QJsonValue& other : value.toArray()) {
        if (const QRectF box = RectOf(other.toObject().value(QStringLiteral("rect"))); box.isValid()) {
            boxes.append({box, other.toObject().value(QStringLiteral("read")).toString() == QStringLiteral("ask")});
        }
    }
    return boxes;
}

QJsonArray BoxesJson(const QList<Box>& boxes) {
    QJsonArray areas;
    for (const Box& box : boxes) {
        areas.append(QJsonObject{{QStringLiteral("rect"), RectJson(box.rect)}, {QStringLiteral("read"), box.ask ? QStringLiteral("ask") : QStringLiteral("always")}});
    }
    return areas;
}

} // namespace

Sources Load(const QString& folder) {
    Sources sources;
    const QJsonObject root = JsonFile::Read(folder + QStringLiteral("/program/sources.json"));
    const QString address = root.value(QStringLiteral("address")).toString().trimmed();
    if (!address.isEmpty()) {
        sources.address = address;
    }
    const QJsonObject ocr = root.value(QStringLiteral("ocr")).toObject();
    if (const QString engine = ocr.value(QStringLiteral("engine")).toString(); OcrEngines.contains(engine)) {
        sources.ocr.engine = engine;
    }
    if (const QString where = ocr.value(QStringLiteral("where")).toString(); where == OcrOnService || where == OcrBuiltIn) {
        sources.ocr.where = where;
    }
    sources.ocr.auto_games = ocr.value(QStringLiteral("auto")).toBool(true);
    if (const QString builtin = ocr.value(QStringLiteral("builtin")).toString();
        builtin == BuiltInVocr || builtin == BuiltInMeikiOcr || builtin == BuiltInScreenAi || builtin == BuiltInOneOcr || builtin == BuiltInLens) {
        sources.ocr.builtin_engine = builtin;
    }
    // Files of 0.6.5 and earlier may name a separate OCR program ("where": "computer", or its
    // "address" or "program" with no choice made): the same engine, built in, reads instead.
    const QString old_where = ocr.value(QStringLiteral("where")).toString();
    const auto names = [&ocr](const QString& key) { return !ocr.value(key).toString().isEmpty(); };
    if (old_where == QStringLiteral("computer") ||
        (old_where.isEmpty() && (names(QStringLiteral("address")) || names(QStringLiteral("program"))))) {
        sources.ocr.where = OcrBuiltIn;
        if (sources.ocr.builtin_engine.isEmpty() && sources.ocr.engine != QStringLiteral("meikiocr")) {
            sources.ocr.builtin_engine = sources.ocr.engine;
        }
    }
    const QJsonObject service = ocr.value(QStringLiteral("service")).toObject();
    sources.ocr.service_address = CleanServiceAddress(service.value(QStringLiteral("address")).toString());
    sources.ocr.service_token = service.value(QStringLiteral("token")).toString();
    if (const QString source = service.value(QStringLiteral("source")).toString().trimmed(); !source.isEmpty()) {
        sources.ocr.service_source = source;
    }
    for (const QJsonValue& value : root.value(QStringLiteral("games")).toArray()) {
        const QJsonObject entry = value.toObject();
        CoreGame game{entry.value(QStringLiteral("id")).toString(), entry.value(QStringLiteral("console")).toString(),
                      entry.value(QStringLiteral("title")).toString(), entry.value(QStringLiteral("path")).toString(),
                      RectOf(entry.value(QStringLiteral("area"))), BoxesOf(entry.value(QStringLiteral("areas"))),
                      entry.value(QStringLiteral("on")).toBool(true)};
        if (!game.id.isEmpty() && GameOf(sources, game.id) == nullptr) {
            sources.games.append(game);
        }
    }
    for (const QJsonValue& value : root.value(QStringLiteral("titles")).toArray()) {
        const QJsonObject entry = value.toObject();
        Title title{entry.value(QStringLiteral("id")).toString().toUpper(), entry.value(QStringLiteral("title")).toString(),
                    entry.value(QStringLiteral("by")).toString(), entry.value(QStringLiteral("window")).toString(), {}};
        const QJsonArray area = entry.value(QStringLiteral("area")).toArray();
        if (area.size() == 4) {
            title.area = CleanArea(QRectF(area[0].toDouble(), area[1].toDouble(), area[2].toDouble(), area[3].toDouble()));
        }
        // The program whose window it is, once seen (Continue starts it), or that a hook reads.
        title.process = entry.value(QStringLiteral("process")).toString();
        title.path = entry.value(QStringLiteral("path")).toString();
        for (const QJsonValue& other : entry.value(QStringLiteral("areas")).toArray()) {
            const QJsonArray rect = other.toObject().value(QStringLiteral("rect")).toArray();
            const QRectF box = rect.size() == 4 ? CleanArea(QRectF(rect[0].toDouble(), rect[1].toDouble(), rect[2].toDouble(), rect[3].toDouble())) : QRectF();
            if (box.isValid()) {
                title.more.append({box, other.toObject().value(QStringLiteral("read")).toString() == QStringLiteral("ask")});
            }
        }
        title.engine = entry.value(QStringLiteral("engine")).toString();
        title.script = entry.value(QStringLiteral("script")).toString();
        title.codes = Strings(entry.value(QStringLiteral("codes")));
        title.threads = Strings(entry.value(QStringLiteral("threads")));
        title.clean = CleaningOf(entry.value(QStringLiteral("clean")).toObject());
        title.hook_auto = entry.value(QStringLiteral("auto")).toBool(true);
        title.hooks = entry.value(QStringLiteral("hooks")).toString();
        title.tried = Strings(entry.value(QStringLiteral("tried")));
        // Nothing without what it is read with: a window without its area, a hook without its
        // engine and the program it is put in.
        if (title.by == QStringLiteral("ocr") ? !title.area.isValid()
                                              : title.by == QStringLiteral("hook") && !HasHook(title)) {
            continue;
        }
        title.console = entry.value(QStringLiteral("console")).toString();
        if (!title.id.isEmpty() && !title.title.isEmpty() && IsWay(title.by)) {
            sources.titles.append(title);
        }
    }
    return sources;
}

bool Save(const QString& folder, const Sources& sources) {
    QJsonArray titles;
    for (const Title& title : sources.titles) {
        QJsonObject entry{{QStringLiteral("id"), title.id}, {QStringLiteral("title"), title.title}, {QStringLiteral("by"), title.by}};
        if (title.area.isValid()) {
            entry.insert(QStringLiteral("window"), title.window);
            entry.insert(QStringLiteral("area"), RectJson(title.area));
            if (!title.more.isEmpty()) {
                entry.insert(QStringLiteral("areas"), BoxesJson(title.more));
            }
        }
        if (!title.process.isEmpty()) {
            entry.insert(QStringLiteral("process"), title.process);
        }
        if (!title.path.isEmpty()) {
            entry.insert(QStringLiteral("path"), title.path);
        }
        if (!title.engine.isEmpty()) {
            entry.insert(QStringLiteral("engine"), title.engine);
            if (!title.script.isEmpty()) {
                entry.insert(QStringLiteral("script"), title.script);
            }
            if (!title.codes.isEmpty()) {
                entry.insert(QStringLiteral("codes"), QJsonArray::fromStringList(title.codes));
            }
            if (!title.threads.isEmpty()) {
                entry.insert(QStringLiteral("threads"), QJsonArray::fromStringList(title.threads));
            }
            if (!title.clean.Empty()) {
                entry.insert(QStringLiteral("clean"), CleaningJson(title.clean));
            }
            entry.insert(QStringLiteral("auto"), title.hook_auto);
        }
        if (!title.hooks.isEmpty()) {
            entry.insert(QStringLiteral("hooks"), title.hooks);
        }
        if (!title.tried.isEmpty()) {
            entry.insert(QStringLiteral("tried"), QJsonArray::fromStringList(title.tried));
        }
        if (!title.console.isEmpty()) {
            entry.insert(QStringLiteral("console"), title.console);
        }
        titles.append(entry);
    }
    QJsonObject ocr;
    if (!sources.ocr.engine.isEmpty()) {
        ocr.insert(QStringLiteral("engine"), sources.ocr.engine);
    }
    if (!sources.ocr.where.isEmpty()) {
        ocr.insert(QStringLiteral("where"), sources.ocr.where);
    }
    if (!sources.ocr.auto_games) {
        ocr.insert(QStringLiteral("auto"), false);
    }
    if (!sources.ocr.builtin_engine.isEmpty()) {
        ocr.insert(QStringLiteral("builtin"), sources.ocr.builtin_engine);
    }
    if (!sources.ocr.service_address.isEmpty() || !sources.ocr.service_token.isEmpty() || sources.ocr.service_source != QStringLiteral("furoshiki")) {
        ocr.insert(QStringLiteral("service"), QJsonObject{{QStringLiteral("address"), sources.ocr.service_address},
                                                             {QStringLiteral("source"), sources.ocr.service_source},
                                                             {QStringLiteral("token"), sources.ocr.service_token}});
    }
    QJsonObject root{{QStringLiteral("address"), sources.address}, {QStringLiteral("ocr"), ocr}, {QStringLiteral("titles"), titles}};
    if (!sources.games.isEmpty()) {
        QJsonArray games;
        for (const CoreGame& game : sources.games) {
            QJsonObject entry{{QStringLiteral("id"), game.id}, {QStringLiteral("console"), game.console}, {QStringLiteral("title"), game.title},
                              {QStringLiteral("path"), game.path}, {QStringLiteral("on"), game.on}};
            if (game.area.isValid()) {
                entry.insert(QStringLiteral("area"), RectJson(game.area));
            }
            if (!game.more.isEmpty()) {
                entry.insert(QStringLiteral("areas"), BoxesJson(game.more));
            }
            games.append(entry);
        }
        root.insert(QStringLiteral("games"), games);
    }
    return JsonFile::Write(folder + QStringLiteral("/program/sources.json"), root);
}

QString OcrWhere(const OcrSettings& settings, const QString& known_service) {
    if (settings.where == OcrOnService || settings.where == OcrBuiltIn) {
        return settings.where;
    }
    return !CleanServiceAddress(known_service).isEmpty() ? OcrOnService : OcrBuiltIn;
}

OcrSettings InUse(const OcrSettings& settings, const QString& known_service) {
    OcrSettings use = settings;
    if (OcrWhere(settings, known_service) == OcrBuiltIn) {
        use.address = BuiltInAddress;
        use.token.clear();
        return use;
    }
    use.address = settings.service_address.isEmpty() ? CleanServiceAddress(known_service) : settings.service_address;
    use.source = settings.service_source.trimmed().isEmpty() ? QStringLiteral("furoshiki") : settings.service_source.trimmed();
    use.token = settings.service_token;
    return use;
}

const CoreGame* GameOf(const Sources& sources, const QString& id) {
    for (const CoreGame& game : sources.games) {
        if (game.id == id && !id.isEmpty()) {
            return &game;
        }
    }
    return nullptr;
}

bool SetGame(Sources& sources, const CoreGame& game) {
    if (game.id.isEmpty()) {
        return false;
    }
    CoreGame clean = game;
    clean.area = CleanArea(game.area);
    clean.more.clear();
    for (const Box& box : game.more) {
        if (const QRectF rect = CleanArea(box.rect); rect.isValid()) {
            clean.more.append({rect, box.ask});
        }
    }
    for (CoreGame& known : sources.games) {
        if (known.id == game.id) {
            known = clean;
            return true;
        }
    }
    sources.games.append(clean);
    return true;
}

QList<Box> AreasOf(const CoreGame& game) {
    QList<Box> out;
    if (game.area.isValid()) {
        out.append({game.area, false});
    }
    out.append(game.more);
    return out;
}

QList<Box> AreasForEditor(const CoreGame& game) {
    if (HasAreas(game)) {
        return AreasOf(game);
    }
    if (game.console == QStringLiteral("psp") && game.id == QStringLiteral("ULJM05941")) {
        // Bullet Butlers: the dialogue box above the page indicator.
        return {{QRectF(0.025, 0.63, 0.94, 0.30), false}};
    }
    if (game.console == QStringLiteral("siglus") && game.id == QStringLiteral("SIGLUS_67A89228")) {
        // Summer Pockets REFLECTION BLUE: the opening captions are outside the message window.
        return {{QRectF(0.08, 0.455, 0.84, 0.09), false}};
    }
    return {};
}

void SetAreas(CoreGame& game, const QList<Box>& drawn) {
    game.area = QRectF();
    game.more.clear();
    for (const Box& box : drawn) {
        if (!game.area.isValid() && !box.ask && box.rect.isValid()) {
            game.area = box.rect;
        } else {
            game.more.append(box);
        }
    }
}

bool RemoveGame(Sources& sources, const QString& id) {
    return sources.games.removeIf([&](const CoreGame& game) { return game.id == id; }) > 0;
}

QRectF CleanArea(const QRectF& area) {
    const QRectF whole(0, 0, 1, 1);
    QRectF in = area.normalized().intersected(whole);
    const auto round = [](double v) { return std::round(v * 1e5) / 1e5; };
    in = QRectF(round(in.x()), round(in.y()), round(in.width()), round(in.height()));
    return in.width() >= 0.01 && in.height() >= 0.01 ? in : QRectF();
}

QString CleanServiceAddress(const QString& said) {
    QString address = said.trimmed();
    while (address.endsWith(QLatin1Char('/'))) {
        address.chop(1);
    }
    const QUrl url(address);
    const bool web = url.scheme() == QStringLiteral("http") || url.scheme() == QStringLiteral("https");
    return url.isValid() && web && !url.host().isEmpty() ? address : QString();
}

QString OcrEngineName(const QString& engine) {
    return engine == QStringLiteral("oneocr")     ? QStringLiteral("OneOCR")
           : engine == QStringLiteral("screenai") ? QStringLiteral("Screen AI")
           : engine == QStringLiteral("glens")    ? QStringLiteral("Google Lens")
           : engine == QStringLiteral("meikiocr") ? QStringLiteral("meikiocr")
                                                  : QStringLiteral("Default");
}

QString AddWindow(Sources& sources, const QString& title, const QString& window, const QRectF& area, const QString& record_key,
                  const QList<Box>& more) {
    const QRectF in = CleanArea(area);
    if (!in.isValid()) {
        return {};
    }
    const QString id = Add(sources, title, QStringLiteral("ocr"), record_key);
    for (Title& known : sources.titles) {
        if (known.id == id) {
            known.window = window;
            known.area = in;
            known.more.clear();
            for (const Box& box : more) {
                if (const QRectF clean = CleanArea(box.rect); clean.isValid()) {
                    known.more.append({clean, box.ask});
                }
            }
        }
    }
    return id;
}

QString AddHook(Sources& sources, const QString& title, const Title& hook, const QString& record_key) {
    if (!HasHook(hook)) {
        return {};
    }
    const QString id = Add(sources, title, QStringLiteral("hook"), record_key);
    for (Title& known : sources.titles) {
        if (known.id == id) {
            known.engine = hook.engine;
            known.script = hook.script;
            known.process = hook.process.trimmed();
            known.codes = hook.codes;
            known.threads = hook.threads;
            known.clean = hook.clean;
            known.hook_auto = hook.hook_auto;
            known.path = hook.path;
            known.hooks.clear();
        }
    }
    return id;
}

bool CanRead(const Title& title, const QString& by) {
    return by == QStringLiteral("ocr") ? !title.window.isEmpty() && title.area.isValid() : by == QStringLiteral("hook") && HasHook(title);
}

bool ReadBy(Sources& sources, const QString& id, const QString& by) {
    for (Title& known : sources.titles) {
        if (known.id == id && CanRead(known, by)) {
            // Back to OCR by the user's choice: the hook is kept and not offered again.
            known.hooks = by == QStringLiteral("ocr") && HasHook(known) ? QStringLiteral("kept") : QString();
            known.by = by;
            return true;
        }
    }
    return false;
}

QList<Title> HookedIn(const Sources& sources, const QString& process) {
    QList<Title> found;
    for (const Title& title : sources.titles) {
        if (title.by == QStringLiteral("hook") && title.process.compare(process, Qt::CaseInsensitive) == 0) {
            found.append(title);
        }
    }
    if (found.size() != 1 || !found.first().hook_auto) {
        found.clear();
    }
    return found;
}

bool Remove(Sources& sources, const QString& id) {
    return sources.titles.removeIf([&](const Title& title) { return title.id == id; }) > 0;
}

QString Add(Sources& sources, const QString& title_, const QString& by, const QString& record_key) {
    const QString title = title_.trimmed();
    if (title.isEmpty() || !IsWay(by)) {
        return {};
    }
    const QString id = GameId(title, record_key);
    for (Title& known : sources.titles) {
        if (known.id == id) {
            known.by = by;
            return id;
        }
    }
    sources.titles.append({id, title, by});
    return id;
}

QString CoverOf(const QString& folder, const QString& id) {
    return folder + QStringLiteral("/program/covers/%1.jpg").arg(id);
}

QString PathOf(const Title& title) {
    // A hook says its engine too: "lines://hook-agent/<ID>".
    return QStringLiteral("lines://%1/%2").arg(title.by == QStringLiteral("hook") ? QStringLiteral("hook-") + title.engine : title.by, title.id);
}

QString WayOf(const QString& path) {
    const QString head = QStringLiteral("lines://");
    return path.startsWith(head) ? path.mid(head.size()).section(QLatin1Char('/'), 0, 0).toUpper() : QString();
}

QString ReadByOf(const QString& path) {
    const QString way = WayOf(path);
    if (way.isEmpty()) {
        return {};
    }
    if (way == QStringLiteral("OCR")) {
        return QStringLiteral("OCR · WINDOW");
    }
    if (way.startsWith(QStringLiteral("HOOK-"))) {
        const QString engine = way.mid(5);
        return QStringLiteral("TEXT HOOK · ") + (engine == QStringLiteral("LUNA") ? QStringLiteral("LUNAHOOK") : engine);
    }
    return way == QStringLiteral("WEBSOCKET") ? QStringLiteral("TEXTHOOKER") : way;
}

bool ConsoleOffered(const QString& console) {
#ifdef HOME_PUBLIC
    // A published build does not play it, so nothing read from a window or a hook is a game of it.
    return console != QStringLiteral("Nintendo Switch");
#else
    Q_UNUSED(console);
    return true;
#endif
}

QString EmulatorConsole(const QString& name, bool window) {
    static const QList<QPair<QString, QString>> known{
#ifndef HOME_PUBLIC
        {QStringLiteral("yuzu"), QStringLiteral("Nintendo Switch")},     {QStringLiteral("suyu"), QStringLiteral("Nintendo Switch")},
        {QStringLiteral("sudachi"), QStringLiteral("Nintendo Switch")},  {QStringLiteral("citron"), QStringLiteral("Nintendo Switch")},
        {QStringLiteral("ryujinx"), QStringLiteral("Nintendo Switch")},  {QStringLiteral("eden"), QStringLiteral("Nintendo Switch")},
#endif
        {QStringLiteral("ppsspp"), QStringLiteral("PlayStation Portable")}, {QStringLiteral("pcsx2"), QStringLiteral("PlayStation 2")},
        {QStringLiteral("vita3k"), QStringLiteral("PlayStation Vita")},  {QStringLiteral("rpcs3"), QStringLiteral("PlayStation 3")},
        {QStringLiteral("citra"), QStringLiteral("Nintendo 3DS")},       {QStringLiteral("azahar"), QStringLiteral("Nintendo 3DS")},
        {QStringLiteral("lime3ds"), QStringLiteral("Nintendo 3DS")},     {QStringLiteral("duckstation"), QStringLiteral("PlayStation")},
        {QStringLiteral("flycast"), QStringLiteral("Dreamcast")},        {QStringLiteral("redream"), QStringLiteral("Dreamcast")},
    };
    // What may follow the emulator's name. In a window's title: nothing, its version or kind of
    // build, or a separator with spaces around it and the game ("Eden's Garden" is a game). In a
    // program's name: nothing, or the rest of its file name ("pcsx2-qtx64.exe", "PPSSPPWindows64.exe").
    static const QRegularExpression after_title(
        QStringLiteral("^(?:$|\\s*\\||\\s+[-\u2013\u2014(\\[]|\\s+v?\\d|\\s+(?:nightly|canary|mainline|early access|emulator)\\b)"));
    static const QRegularExpression after_program(QStringLiteral("^(?:$|[^a-z]|(?:windows|qt|sdl|x64|x86)(?:$|[^a-z]))"));
    const QString lower = name.trimmed().toLower();
    for (const auto& [head, console] : known) {
        if (lower.startsWith(head) && (window ? after_title : after_program).match(lower.mid(head.size())).hasMatch()) {
            return console;
        }
    }
    return {};
}

QString ConsoleOf(const Title& title) {
    if (!title.console.isEmpty() && ConsoleOffered(title.console)) {
        return title.console;
    }
    const QString emulator = title.by == QStringLiteral("hook")  ? EmulatorConsole(title.process, false)
                             : title.by == QStringLiteral("ocr") ? EmulatorConsole(title.window, true)
                                                                 : QString();
    return emulator.isEmpty() ? System : emulator;
}

bool WriteApp(const QString& folder, const Sources& sources, const QString& program, const QJsonObject* stats) {
    const QString file = folder + QStringLiteral("/apps/%1.json").arg(AppKey);
    const QJsonObject before = JsonFile::Read(file);
    QJsonArray games;
    for (const Title& title : sources.titles) {
        // Its cover, where it has one: a window's picture as it was when the title was added.
        const QString cover = CoverOf(folder, title.id);
        QJsonObject game{{QStringLiteral("id"), title.id}, {QStringLiteral("title"), title.title},
                         {QStringLiteral("path"), PathOf(title)}, {QStringLiteral("cover"), QFileInfo::exists(cover) ? cover : QString()},
                         {QStringLiteral("readable"), true}};
        // A game of an emulator here stands on that console's shelf (library.cpp, "system").
        if (const QString console = ConsoleOf(title); console != System) {
            game.insert(QStringLiteral("system"), console);
        }
        games.append(game);
    }
    // The file every reader app writes (library.h): its console is the PC, after the consoles.
    QJsonObject root{{QStringLiteral("format"), 1},
                     {QStringLiteral("app"), AppKey},
                     {QStringLiteral("name"), QStringLiteral("Furoshiki")},
                     {QStringLiteral("system"), System},
                     {QStringLiteral("short"), QStringLiteral("PC")},
                     {QStringLiteral("order"), 90},
                     {QStringLiteral("program"), program},
                     {QStringLiteral("game_args"), QJsonArray{QStringLiteral("--lines"), QStringLiteral("%ID%")}},
                     {QStringLiteral("menu_args"), QJsonArray()},
                     {QStringLiteral("written"), QDateTime::currentMSecsSinceEpoch()},
                     {QStringLiteral("games"), games},
                     {QStringLiteral("stats"), stats != nullptr ? *stats : before.value(QStringLiteral("stats")).toObject()}};
    return JsonFile::Write(file, root);
}

} // namespace Home::Lines
