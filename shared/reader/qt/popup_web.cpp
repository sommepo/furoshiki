// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <utility>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include "reader/qt/popup_web.h"

namespace ReaderUi {

#if defined(READER_WEB_ENGINE)
PopupWeb* MakeWebEngine(QWidget* parent);
#endif
#if defined(READER_WEB_VIEW2) && defined(_WIN32)
PopupWeb* MakeWebView2(QWidget* parent, const QString& data_folder);
#endif

PopupWeb* PopupWeb::Create(QWidget* parent, const QString& data_folder) {
    Q_UNUSED(parent);
    Q_UNUSED(data_folder);
#if defined(READER_WEB_ENGINE)
    return MakeWebEngine(parent);
#elif defined(READER_WEB_VIEW2) && defined(_WIN32)
    return MakeWebView2(parent, data_folder);
#else
    return nullptr;
#endif
}

void PopupWeb::Call(const QString& script) {
    if (ready) {
        Run(script);
    } else {
        waiting.append(script);
    }
}

void PopupWeb::SetUserStyle(const QString& css) {
    struct Font {
        const char* family;
        const char* file;
    };
    static constexpr Font Own[] = {{"Zen Kaku Gothic New", ":/fonts/ZenKakuGothicNew-Medium.ttf"},
                                   {"DotGothic16", ":/fonts/DotGothic16-Regular.ttf"},
                                   {"Zen Old Mincho", ":/fonts/ZenOldMincho-Regular.ttf"},
                                   {"M PLUS Rounded 1c", ":/fonts/MPLUSRounded1c-Regular.ttf"}};
    const auto text = [](const QString& said) {
        return QString::fromUtf8(QJsonDocument(QJsonArray{said}).toJson(QJsonDocument::Compact)).mid(1).chopped(1);
    };
    for (const Font& font : Own) {
        const QString family = QString::fromLatin1(font.family);
        if (!css.contains(family) || fonts.contains(family)) {
            continue;
        }
        QFile file(QString::fromLatin1(font.file));
        if (!file.open(QIODevice::ReadOnly)) {
            continue; // a build without it: the stylesheet's next font is drawn
        }
        fonts.append(family);
        // In parts: an engine may refuse a script of some megabytes. A multiple of four characters each.
        const QByteArray data = file.readAll().toBase64();
        constexpr qsizetype Part = 512 * 1024;
        for (qsizetype from = 0; from < data.size(); from += Part) {
            Call(QStringLiteral("Reader.font(%1, \"%2\", %3)")
                     .arg(text(family), QString::fromLatin1(data.mid(from, Part)),
                          from + Part >= data.size() ? QStringLiteral("true") : QStringLiteral("false")));
        }
    }
    Call(QStringLiteral("Reader.setStyle(\"user\", %1)").arg(text(css)));
}

void PopupWeb::Ended(const QString& how) {
    if (std::exchange(ended, true)) {
        return;
    }
    qWarning("popup: the page's process ended (%s)", qUtf8Printable(how));
    // Not from inside the engine's own callback, which the answer would end.
    QMetaObject::invokeMethod(
        this, [this] { emit Message(QJsonObject{{QStringLiteral("type"), QStringLiteral("gone")}}); }, Qt::QueuedConnection);
}

void PopupWeb::Received(const QString& text) {
    const QJsonObject message = QJsonDocument::fromJson(text.toUtf8()).object();
    if (message.value(QStringLiteral("type")).toString() == QStringLiteral("ready") && !ready) {
        ready = true;
        const QStringList calls = std::exchange(waiting, {});
        for (const QString& call : calls) {
            Run(call);
        }
    } else if (message.value(QStringLiteral("type")).toString() == QStringLiteral("ready")) {
        fonts.clear(); // the page was loaded again
    }
    emit Message(message);
}

} // namespace ReaderUi
