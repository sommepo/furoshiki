// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "window_list.h"
#include "aside.h"

#include <algorithm>
#include <memory>
#include <utility>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QImageReader>
#include <QPixmap>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <QScreen>

#ifdef _WIN32
#include <windows.h>
#else
#include "x11_windows.h"
#endif

namespace Home::Windows {

namespace {
QString own_title;
std::function<QImage()> own_grab;

QList<Entry> Fakes() {
    QList<Entry> found;
    const QString said = qEnvironmentVariable("READER_HOME_FAKE_WINDOWS");
    for (const QString& part : said.split(QDir::listSeparator(), Qt::SkipEmptyParts)) {
        const int equals = static_cast<int>(part.indexOf(QLatin1Char('=')));
        // "C:\..." has no name before its colon; a name has no slash in it.
        const bool named = equals > 0 && !part.left(equals).contains(QLatin1Char('/')) && !part.left(equals).contains(QLatin1Char('\\'));
        const QString file = named ? part.mid(equals + 1) : part;
        found.append({named ? part.left(equals) : QFileInfo(file).completeBaseName(), 0, file});
    }
    return found;
}

#ifdef _WIN32
BOOL CALLBACK Each(HWND window, LPARAM into) {
    if (!IsWindowVisible(window) || IsIconic(window) || GetWindow(window, GW_OWNER) != nullptr) {
        return TRUE;
    }
    // A tool window (a palette, a tray's own) is no game's window.
    if ((GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0) {
        return TRUE;
    }
    wchar_t text[512];
    const int length = GetWindowTextW(window, text, 512);
    RECT inside{};
    if (length <= 0 || !GetClientRect(window, &inside) || inside.right < 64 || inside.bottom < 64) {
        return TRUE;
    }
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process == GetCurrentProcessId()) {
        return TRUE; // the program's own windows are not read
    }
    static_cast<QList<Entry>*>(reinterpret_cast<void*>(into))->append(
        {QString::fromWCharArray(text, length), reinterpret_cast<quintptr>(window), QString()});
    return TRUE;
}

QImage GrabWindow(HWND window) {
    RECT inside{};
    if (!IsWindow(window) || IsIconic(window) || !GetClientRect(window, &inside) || inside.right <= 0 || inside.bottom <= 0) {
        return {};
    }
    const int width = inside.right, height = inside.bottom;
    QImage picture(width, height, QImage::Format_RGB32);
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height; // top down, as a QImage is
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool drawn = false;
    if (bitmap != nullptr && bits != nullptr) {
        HGDIOBJ before = SelectObject(memory, bitmap);
        // Its inside only (1), as the compositor has it (2: what Direct3D drew too, Windows 8.1 on).
        drawn = PrintWindow(window, memory, 1 | 2) != 0;
        if (!drawn) {
            // Else what is on the screen where it is (wrong while another window lies over it).
            HDC own = GetDC(window);
            drawn = BitBlt(memory, 0, 0, width, height, own, 0, 0, SRCCOPY) != 0;
            ReleaseDC(window, own);
        }
        GdiFlush();
        if (drawn) {
            for (int y = 0; y < height; ++y) {
                memcpy(picture.scanLine(y), static_cast<const uchar*>(bits) + static_cast<qsizetype>(y) * width * 4,
                       static_cast<size_t>(width) * 4);
            }
        }
        SelectObject(memory, before);
        DeleteObject(bitmap);
    }
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return drawn ? picture : QImage();
}
#endif

} // namespace

void SetOwn(const QString& title, std::function<QImage()> grab) {
    own_title = title;
    own_grab = std::move(grab);
}

QList<Entry> List() {
    QList<Entry> found;
#ifdef _WIN32
    EnumWindows(Each, reinterpret_cast<LPARAM>(static_cast<void*>(&found)));
#endif
    const QList<Entry> fakes = Fakes();
#ifndef _WIN32
    // An X display's windows, unless a test's stand-ins take their place.
    if (fakes.isEmpty()) {
        for (const X11::Window& window : X11::Windows()) {
            found.append({window.title, window.id, QString()});
        }
    }
#endif
    found.append(fakes);
#ifndef _WIN32
    // The program's own window is no game: it stands in for one only where a test asks for it.
    if (own_grab && qEnvironmentVariableIntValue("READER_HOME_OWN_WINDOW") != 0) {
        found.append({own_title, 0, QStringLiteral("own")});
    }
#endif
    return found;
}

Entry Find(const QString& title, quintptr handle) {
    const QList<Entry> all = List();
    for (const Entry& entry : all) {
        if (handle != 0 && entry.handle == handle) {
            return entry;
        }
    }
    for (const Entry& entry : all) {
        if (entry.title == title) {
            return entry;
        }
    }
    return {};
}

namespace {
/// Whether a word ends here: a space, a dash, a bracket. Letters, digits and kana do not.
bool Separates(QChar c) {
    return !c.isLetterOrNumber() && !c.isSurrogate() && c != QChar(0x30FC); // the long vowel mark is part of a word
}

/// What both titles begin with, cut back to the end of a word and without a separator at its end.
QString SharedStart(const QString& a, const QString& b) {
    const qsizetype shorter = std::min(a.size(), b.size());
    qsizetype n = 0;
    while (n < shorter && a[n] == b[n]) {
        ++n;
    }
    const auto ends = [](const QString& text, qsizetype at) { return at == text.size() || Separates(text[at]); };
    while (n > 0 && !Separates(a[n - 1]) && !(ends(a, n) && ends(b, n))) {
        --n;
    }
    while (n > 0 && Separates(a[n - 1])) {
        --n;
    }
    return a.left(n);
}

/// How much of a title a text is: a kanji or kana counts as two letters.
qsizetype Weight(const QString& text) {
    qsizetype weight = 0;
    for (const QChar c : text) {
        weight += c.unicode() >= 0x2E80 ? 2 : 1;
    }
    return weight;
}

/// Whether both titles begin with the same name, long enough to be a game's.
bool SameStart(const QString& saved, const QString& now) {
    const qsizetype shared = Weight(SharedStart(saved, now));
    return shared >= 8 && shared * 5 >= Weight(saved) * 2;
}

/// Programs whose windows are not one game's: browsers, and Windows' own host of Store apps.
bool ShowsManyThings(const QString& program) {
    static const QStringList many{
        QStringLiteral("chrome"), QStringLiteral("msedge"), QStringLiteral("firefox"), QStringLiteral("brave"), QStringLiteral("opera"),
        QStringLiteral("vivaldi"), QStringLiteral("chromium"), QStringLiteral("zen"), QStringLiteral("librewolf"), QStringLiteral("waterfox"),
        QStringLiteral("applicationframehost"), QStringLiteral("explorer"),
    };
    QString name = program.toLower();
    if (name.endsWith(QStringLiteral(".exe"))) {
        name.chop(4);
    }
    return many.contains(name);
}
} // namespace

int FindRenamed(const QString& saved, const QString& process, const QList<Candidate>& open, const QStringList& others) {
    int found = -1;
    if (!process.isEmpty()) {
        const bool many = ShowsManyThings(process);
        qsizetype most = -1;
        for (int i = 0; i < open.size(); ++i) {
            // Another game's window of the same program (two games of one engine): not this one's,
            // unless it begins the same, as one game added twice does.
            const bool alike = SameStart(saved, open[i].title);
            if (open[i].program.compare(process, Qt::CaseInsensitive) != 0 || ((many || others.contains(open[i].title)) && !alike)) {
                continue;
            }
            const qsizetype shared = SharedStart(saved, open[i].title).size();
            if (shared > most) {
                most = shared;
                found = i;
            }
        }
        return found;
    }
    for (int i = 0; i < open.size(); ++i) {
        if (others.contains(open[i].title) || !SameStart(saved, open[i].title)) {
            continue;
        }
        if (found >= 0) {
            return -1; // two begin alike: which one is the game's is not known
        }
        found = i;
    }
    return found;
}

QImage Grab(const Entry& window) {
    if (window.file == QStringLiteral("own")) {
        return own_grab ? own_grab() : QImage();
    }
    if (!window.file.isEmpty()) {
        // Read anew each time: a test writes the file again as a game draws its screen.
        QImageReader reader(window.file);
        reader.setAutoTransform(true);
        return reader.read().convertToFormat(QImage::Format_RGB32);
    }
#ifdef _WIN32
    return GrabWindow(reinterpret_cast<HWND>(window.handle));
#else
    if (QScreen* screen = QGuiApplication::primaryScreen(); screen != nullptr && window.handle != 0) {
        return screen->grabWindow(static_cast<WId>(window.handle)).toImage();
    }
    return {};
#endif
}

namespace {
struct Asked {
    int id{};
    QPointer<QObject> owner;
    std::function<void(const QImage&)> done;
};
/// Who waits for the picture of each window that is being pictured.
QHash<QString, QList<Asked>>& Pictured() {
    static QHash<QString, QList<Asked>> pictured;
    return pictured;
}

QString KeyOf(const Entry& window) {
    return window.file.isEmpty() ? QString::number(window.handle) : window.file;
}

/// Whether the picture is had without the other program: Qt takes an X window's from the X
/// server, on this thread only, and the program's own window is drawn here.
bool AtOnce(const Entry& window) {
#ifdef _WIN32
    return window.file == QStringLiteral("own");
#else
    return window.file.isEmpty() || window.file == QStringLiteral("own");
#endif
}
} // namespace

bool Grabbing(const Entry& window) {
    return Pictured().contains(KeyOf(window));
}

void GrabAside(const Entry& window, QObject* owner, std::function<void(const QImage&)> done) {
    if (AtOnce(window)) {
        done(Grab(window));
        return;
    }
    static int last = 0;
    const int id = ++last;
    const QString key = KeyOf(window);
    const bool taking_it = Pictured().contains(key);
    Pictured()[key].append({id, owner, std::move(done)});
    QTimer::singleShot(5000, owner, [key, id] {
        const auto found = Pictured().find(key);
        if (found == Pictured().end()) {
            return;
        }
        for (int i = 0; i < found->size(); ++i) {
            if (found->at(i).id == id) {
                const Asked asked = found->takeAt(i);
                qWarning("window: no picture after five seconds; its program does not answer");
                asked.done({});
                return;
            }
        }
    });
    if (taking_it) {
        return;
    }
    Aside(QCoreApplication::instance(), [window] { return Grab(window); }, [key](const QImage& picture) {
        const QList<Asked> all = Pictured().take(key);
        for (const Asked& one : all) {
            if (one.owner) {
                one.done(picture);
            }
        }
    });
}

namespace {
/// Whether a picture is all but black (a window whose drawing X cannot see).
bool Blank(const QImage& picture) {
    if (picture.isNull()) {
        return true;
    }
    for (int y = 1; y < 8; ++y) {
        for (int x = 1; x < 8; ++x) {
            const QRgb pixel = picture.pixel(picture.width() * x / 8, picture.height() * y / 8);
            if (qRed(pixel) + qGreen(pixel) + qBlue(pixel) > 24) {
                return false;
            }
        }
    }
    return true;
}

bool taking = false;
/// Who else asked while a picture was being taken: they are handed the same one.
QList<std::function<void(const QImage&)>> waiting;
} // namespace

void GrabLater(const Entry& window, QObject* owner, std::function<void(const QImage&)> done) {
    if (!AtOnce(window)) {
        GrabAside(window, owner, std::move(done));
        return;
    }
    QImage picture = Grab(window);
#ifdef _WIN32
    done(picture);
#else
    if (!window.file.isEmpty() || !Blank(picture)) {
        done(picture);
        return;
    }
    if (taking) {
        waiting.append(std::move(done));
        return;
    }
    // A tool of the compositor's writes the picture to a file.
    static int count = 0;
    const QString file = QStandardPaths::writableLocation(QStandardPaths::TempLocation) +
                         QStringLiteral("/furoshiki-picture-%1-%2.png").arg(QCoreApplication::applicationPid()).arg(++count);
    QString program;
    QStringList arguments;
    if (X11::Gamescope() && !QStandardPaths::findExecutable(QStringLiteral("gamescopectl")).isEmpty()) {
        // The window gamescope shows, at its own size, without what is laid over it.
        program = QStringLiteral("gamescopectl");
        arguments = {QStringLiteral("screenshot"), file};
    } else if (!qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && !QStandardPaths::findExecutable(QStringLiteral("spectacle")).isEmpty()) {
        // KDE's: the active window, which is the game (Furoshiki's windows take no focus).
        program = QStringLiteral("spectacle");
        arguments = {QStringLiteral("-b"), QStringLiteral("-n"), QStringLiteral("-a"), QStringLiteral("-o"), file};
    } else {
        done(picture);
        return;
    }
    taking = true;
    auto* process = new QProcess(owner);
    process->setStandardOutputFile(QProcess::nullDevice());
    process->setStandardErrorFile(QProcess::nullDevice());
    // gamescopectl asks and comes back before the file is written: the file is waited for (until
    // its size stays) for up to four seconds.
    auto* poll = new QTimer(owner);
    poll->setInterval(100);
    auto tries = std::make_shared<int>(0);
    auto size = std::make_shared<qint64>(-1);
    const auto finish = [process, poll, file](const QImage& got, const std::function<void(const QImage&)>& hand) {
        poll->stop();
        poll->deleteLater();
        process->deleteLater();
        QFile::remove(file);
        taking = false;
        const QList<std::function<void(const QImage&)>> others = std::exchange(waiting, {});
        hand(got);
        for (const auto& other : others) {
            other(got);
        }
    };
    QObject::connect(poll, &QTimer::timeout, owner, [=] {
        const QFileInfo info(file);
        const qint64 now = info.exists() ? info.size() : -1;
        if (now > 0 && now == *size && process->state() == QProcess::NotRunning) {
            QImageReader reader(file);
            const QImage got = reader.read().convertToFormat(QImage::Format_RGB32);
            finish(got.isNull() ? picture : got, done);
            return;
        }
        *size = now;
        if (++*tries > 40) {
            finish(picture, done);
        }
    });
    // Its owner gone first (the program closing), the next asks are not kept waiting for ever.
    QObject::connect(poll, &QObject::destroyed, [] {
        taking = false;
        waiting.clear();
    });
    process->start(program, arguments);
    poll->start();
#endif
}

QList<Shot> CarryPictures(const QList<Shot>& before, const QList<Entry>& now, const QList<qint64>& owners) {
    QList<Shot> out;
    for (int i = 0; i < now.size(); ++i) {
        Shot shot{now[i], owners.value(i)};
        for (const Shot& known : before) {
            if (known.window.handle == shot.window.handle && known.window.file == shot.window.file && known.owner == shot.owner &&
                ((shot.owner != 0 && shot.window.handle != 0) || known.window.title == shot.window.title)) {
                shot.picture = known.picture;
                shot.at = known.at;
                break;
            }
        }
        out.append(shot);
    }
    return out;
}

int NextToPicture(const QList<Shot>& shots, int chosen, int first, int end, qint64 now, qint64 every) {
    const auto due = [&](int i) { return shots[i].at < 0 || now - shots[i].at > every; };
    end = std::min(end, static_cast<int>(shots.size()));
    if (chosen >= first && chosen < end && due(chosen)) {
        return chosen;
    }
    int next = -1;
    for (int i = std::max(0, first); i < end; ++i) {
        if (due(i) && (next < 0 || shots[i].at < shots[next].at)) {
            next = i;
        }
    }
    return next;
}

namespace {
/// The system's pixels to Qt's: by the scale of the screen the window's middle is on.
QRect InQt(const QPoint& corner, const QSize& size) {
    const QPoint middle(corner.x() + size.width() / 2, corner.y() + size.height() / 2);
    for (const QScreen* screen : QGuiApplication::screens()) {
        const double scale = screen->devicePixelRatio();
        const QRect area = screen->geometry();
        const QRect native(area.x(), area.y(), static_cast<int>(area.width() * scale), static_cast<int>(area.height() * scale));
        if (native.contains(middle)) {
            return QRect(area.x() + static_cast<int>((corner.x() - area.x()) / scale), area.y() + static_cast<int>((corner.y() - area.y()) / scale),
                         static_cast<int>(size.width() / scale), static_cast<int>(size.height() / scale));
        }
    }
    return QRect(corner, size);
}
} // namespace

QRect Place(const Entry& window) {
    if (!window.file.isEmpty()) {
        const QStringList parts = qEnvironmentVariable("READER_HOME_FAKE_WINDOW_PLACE").split(QLatin1Char(','));
        return parts.size() == 4 ? QRect(parts[0].toInt(), parts[1].toInt(), parts[2].toInt(), parts[3].toInt()) : QRect();
    }
#ifdef _WIN32
    const HWND handle = reinterpret_cast<HWND>(window.handle);
    RECT inside{};
    POINT corner{0, 0};
    if (!IsWindow(handle) || IsIconic(handle) || !GetClientRect(handle, &inside) || !ClientToScreen(handle, &corner)) {
        return {};
    }
    return InQt(QPoint(corner.x, corner.y), QSize(inside.right, inside.bottom));
#else
    // An X display's window (a game under Wine or Proton, x11_windows.h).
    const QRect place = X11::Place(static_cast<quint32>(window.handle));
    return place.isEmpty() ? QRect() : InQt(place.topLeft(), place.size());
#endif
}

void Raise(const Entry& window) {
    if (window.handle == 0) {
        return;
    }
#ifdef _WIN32
    const HWND handle = reinterpret_cast<HWND>(window.handle);
    if (IsIconic(handle)) {
        ShowWindowAsync(handle, SW_RESTORE); // does not wait for the game
    }
    SetForegroundWindow(handle);
#else
    X11::Raise(static_cast<quint32>(window.handle));
#endif
}

} // namespace Home::Windows
