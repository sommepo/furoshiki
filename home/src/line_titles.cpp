// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "line_titles.h"

#include <cmath>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>
#include "line_feed.h"

namespace Home::Lines {

namespace {
bool IsWay(const QString& by) {
    return by == QStringLiteral("websocket") || by == QStringLiteral("clipboard") || by == QStringLiteral("ocr") || by == QStringLiteral("hook");
}

bool IsEngine(const QString& engine) {
    return engine == QStringLiteral("agent") || engine == QStringLiteral("luna") || engine == QStringLiteral("textractor");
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

QJsonObject Read(const QString& file) {
    QFile in(file);
    return in.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(in.readAll()).object() : QJsonObject();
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

bool Write(const QString& file, const QJsonObject& root) {
    QDir().mkpath(QFileInfo(file).path());
    QSaveFile out(file);
    return out.open(QIODevice::WriteOnly) && out.write(QJsonDocument(root).toJson()) > 0 && out.commit();
}
} // namespace

Sources Load(const QString& folder) {
    Sources sources;
    const QJsonObject root = Read(folder + QStringLiteral("/program/sources.json"));
    const QString address = root.value(QStringLiteral("address")).toString().trimmed();
    if (!address.isEmpty()) {
        sources.address = address;
    }
    const QJsonObject helper = root.value(QStringLiteral("ocr")).toObject();
    sources.ocr.address = CleanHelperAddress(helper.value(QStringLiteral("address")).toString());
    sources.ocr.token = helper.value(QStringLiteral("token")).toString();
    sources.ocr.program = helper.value(QStringLiteral("program")).toString();
    if (const QString engine = helper.value(QStringLiteral("engine")).toString(); OcrEngines.contains(engine)) {
        sources.ocr.engine = engine;
    }
    if (const QString source = helper.value(QStringLiteral("source")).toString().trimmed(); !source.isEmpty()) {
        sources.ocr.source = source;
    }
    if (const QString where = helper.value(QStringLiteral("where")).toString(); where == OcrOnService || where == OcrBuiltIn) {
        sources.ocr.where = where;
    }
    sources.ocr.auto_games = helper.value(QStringLiteral("auto")).toBool(true);
    if (const QString builtin = helper.value(QStringLiteral("builtin")).toString();
        builtin == BuiltInVocr || builtin == BuiltInMeikiOcr || builtin == BuiltInScreenAi || builtin == BuiltInOneOcr || builtin == BuiltInLens) {
        sources.ocr.builtin_engine = builtin;
    }
    // The OCR helper is no longer used: a device that read with it reads with the same engine
    // built into the program (meikiocr, Screen AI, OneOCR or Google Lens).
    const QString old_where = helper.value(QStringLiteral("where")).toString();
    if (old_where == OcrOnComputer || (old_where.isEmpty() && (!sources.ocr.address.isEmpty() || !sources.ocr.program.isEmpty()))) {
        sources.ocr.where = OcrBuiltIn;
        if (sources.ocr.builtin_engine.isEmpty() && sources.ocr.engine != QStringLiteral("meikiocr")) {
            sources.ocr.builtin_engine = sources.ocr.engine;
        }
    }
    const QJsonObject service = helper.value(QStringLiteral("service")).toObject();
    sources.ocr.service_address = CleanHelperAddress(service.value(QStringLiteral("address")).toString());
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
        if (title.by == QStringLiteral("ocr") && !title.area.isValid()) {
            continue; // a window read by OCR is nothing without its area
        }
        if (title.by == QStringLiteral("ocr")) {
            // The program whose window it is, once seen: Continue starts it.
            title.process = entry.value(QStringLiteral("process")).toString();
            title.path = entry.value(QStringLiteral("path")).toString();
        }
        for (const QJsonValue& other : entry.value(QStringLiteral("areas")).toArray()) {
            const QJsonArray rect = other.toObject().value(QStringLiteral("rect")).toArray();
            const QRectF box = rect.size() == 4 ? CleanArea(QRectF(rect[0].toDouble(), rect[1].toDouble(), rect[2].toDouble(), rect[3].toDouble())) : QRectF();
            if (box.isValid()) {
                title.more.append({box, other.toObject().value(QStringLiteral("read")).toString() == QStringLiteral("ask")});
            }
        }
        if (title.by == QStringLiteral("hook")) {
            title.engine = entry.value(QStringLiteral("engine")).toString();
            title.script = entry.value(QStringLiteral("script")).toString();
            title.process = entry.value(QStringLiteral("process")).toString();
            title.codes = Strings(entry.value(QStringLiteral("codes")));
            title.threads = Strings(entry.value(QStringLiteral("threads")));
            title.hook_auto = entry.value(QStringLiteral("auto")).toBool(true);
            title.path = entry.value(QStringLiteral("path")).toString();
            if (!IsEngine(title.engine) || title.process.isEmpty() || (title.engine == QStringLiteral("agent") && title.script.isEmpty())) {
                continue; // a hook is nothing without its engine and the program it is put in
            }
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
        if (title.by == QStringLiteral("ocr")) {
            entry.insert(QStringLiteral("window"), title.window);
            entry.insert(QStringLiteral("area"), QJsonArray{title.area.x(), title.area.y(), title.area.width(), title.area.height()});
            QJsonArray areas;
            for (const Box& box : title.more) {
                areas.append(QJsonObject{{QStringLiteral("rect"), QJsonArray{box.rect.x(), box.rect.y(), box.rect.width(), box.rect.height()}},
                                         {QStringLiteral("read"), box.ask ? QStringLiteral("ask") : QStringLiteral("always")}});
            }
            if (!areas.isEmpty()) {
                entry.insert(QStringLiteral("areas"), areas);
            }
            if (!title.process.isEmpty()) {
                entry.insert(QStringLiteral("process"), title.process);
            }
            if (!title.path.isEmpty()) {
                entry.insert(QStringLiteral("path"), title.path);
            }
        }
        if (title.by == QStringLiteral("hook")) {
            entry.insert(QStringLiteral("engine"), title.engine);
            entry.insert(QStringLiteral("process"), title.process);
            if (!title.script.isEmpty()) {
                entry.insert(QStringLiteral("script"), title.script);
            }
            if (!title.codes.isEmpty()) {
                entry.insert(QStringLiteral("codes"), QJsonArray::fromStringList(title.codes));
            }
            if (!title.threads.isEmpty()) {
                entry.insert(QStringLiteral("threads"), QJsonArray::fromStringList(title.threads));
            }
            entry.insert(QStringLiteral("auto"), title.hook_auto);
            if (!title.path.isEmpty()) {
                entry.insert(QStringLiteral("path"), title.path);
            }
        }
        if (!title.console.isEmpty()) {
            entry.insert(QStringLiteral("console"), title.console);
        }
        titles.append(entry);
    }
    QJsonObject helper{{QStringLiteral("address"), sources.ocr.address},
                       {QStringLiteral("source"), sources.ocr.source},
                       {QStringLiteral("token"), sources.ocr.token}};
    if (!sources.ocr.program.isEmpty()) {
        helper.insert(QStringLiteral("program"), sources.ocr.program);
    }
    if (!sources.ocr.engine.isEmpty()) {
        helper.insert(QStringLiteral("engine"), sources.ocr.engine);
    }
    if (!sources.ocr.where.isEmpty()) {
        helper.insert(QStringLiteral("where"), sources.ocr.where);
    }
    if (!sources.ocr.auto_games) {
        helper.insert(QStringLiteral("auto"), false);
    }
    if (!sources.ocr.builtin_engine.isEmpty()) {
        helper.insert(QStringLiteral("builtin"), sources.ocr.builtin_engine);
    }
    if (!sources.ocr.service_address.isEmpty() || !sources.ocr.service_token.isEmpty() || sources.ocr.service_source != QStringLiteral("furoshiki")) {
        helper.insert(QStringLiteral("service"), QJsonObject{{QStringLiteral("address"), sources.ocr.service_address},
                                                             {QStringLiteral("source"), sources.ocr.service_source},
                                                             {QStringLiteral("token"), sources.ocr.service_token}});
    }
    QJsonObject root{{QStringLiteral("address"), sources.address}, {QStringLiteral("ocr"), helper}, {QStringLiteral("titles"), titles}};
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
    return Write(folder + QStringLiteral("/program/sources.json"), root);
}

QString OcrWhere(const Helper& helper, const QString& known_service) {
    if (helper.where == OcrOnService || helper.where == OcrBuiltIn) {
        return helper.where;
    }
    return !CleanHelperAddress(known_service).isEmpty() ? OcrOnService : OcrBuiltIn;
}

Helper InUse(const Helper& helper, const QString& known_service) {
    Helper use = helper;
    const QString where = OcrWhere(helper, known_service);
    if (where == OcrBuiltIn) {
        use.address = BuiltInAddress;
        use.program.clear();
        use.token.clear();
        return use;
    }
    if (where != OcrOnService) {
        return use;
    }
    use.address = helper.service_address.isEmpty() ? CleanHelperAddress(known_service) : helper.service_address;
    use.source = helper.service_source.trimmed().isEmpty() ? QStringLiteral("furoshiki") : helper.service_source.trimmed();
    use.token = helper.service_token;
    use.program.clear(); // someone else's to run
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

QString CleanHelperAddress(const QString& said) {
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
    if (!IsEngine(hook.engine) || hook.process.trimmed().isEmpty() || (hook.engine == QStringLiteral("agent") && hook.script.isEmpty())) {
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
            known.hook_auto = hook.hook_auto;
            known.path = hook.path;
        }
    }
    return id;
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
    const QJsonObject before = Read(file);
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
    return Write(file, root);
}

} // namespace Home::Lines
