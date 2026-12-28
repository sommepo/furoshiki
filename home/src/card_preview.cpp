// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "card_preview.h"

#include <algorithm>
#include <QAbstractTextDocumentLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMouseEvent>
#include <QPainter>
#include <QTextDocument>
#include <QWheelEvent>
#include "reader/qt/popup_web.h"
#include "reader/qt/reader_session.h"

namespace Home {

namespace {
/// The stand-ins for a picture and a sound as Qt's HTML can show them: it draws no shapes by CSS.
QString Plain(QString page) {
    page.replace(QStringLiteral("<span class=\"furoshiki-picture\"></span>"),
                 QStringLiteral("<table align=\"center\" width=\"240\"><tr><td bgcolor=\"#c4c8ce\" height=\"135\"></td></tr></table>"));
    page.replace(QStringLiteral("<span class=\"furoshiki-sound\"></span>"), QStringLiteral("<span style=\"color:#888;font-size:28px\">\u25b6</span>"));
    return page;
}

/// Qt's HTML without its files: nothing that a note type names is read from the disk.
class ClosedDocument : public QTextDocument {
public:
    using QTextDocument::QTextDocument;

protected:
    QVariant loadResource(int, const QUrl&) override {
        return {};
    }
};
} // namespace

CardPreview::CardPreview(QWidget* parent) : QWidget(parent) {
    setFocusPolicy(Qt::NoFocus);
    for (QTextDocument*& document : plain) {
        document = new ClosedDocument(this);
    }
    web = ReaderUi::PopupWeb::Create(this, ReaderUi::ReaderSession::DataDirectory() + QStringLiteral("/webview2"));
    if (web != nullptr) {
        connect(web, &ReaderUi::PopupWeb::Message, this, [this](const QJsonObject& message) {
            const QString type = message.value(QStringLiteral("type")).toString();
            if ((type == QStringLiteral("failed") || type == QStringLiteral("gone")) && web != nullptr) {
                web->hide();
                web->deleteLater();
                web = nullptr;
                update();
            }
        });
        web->show();
    }
}

CardPreview::~CardPreview() = default;

QRect CardPreview::Side(int index) const {
    if (pages[1].isEmpty()) {
        return index == 0 ? rect() : QRect();
    }
    const int wide = (width() - Gap) / 2;
    return QRect(index == 0 ? 0 : width() - wide, 0, wide, height());
}

void CardPreview::SetPages(const QString& front, const QString& back) {
    pages = {front, back};
    scrolled = {};
    for (int i = 0; i < 2; ++i) {
        plain[i]->setHtml(Plain(pages[i]));
        plain[i]->setTextWidth(Side(i).width());
    }
    Send();
    update();
}

void CardPreview::Send() {
    if (web == nullptr) {
        return;
    }
    QJsonArray shown{pages[0]};
    if (!pages[1].isEmpty()) {
        shown.append(pages[1]);
    }
    const QString both = QString::fromUtf8(QJsonDocument(shown).toJson(QJsonDocument::Compact));
    // allow-same-origin without allow-scripts: no script runs in the frame, and this page can scroll it.
    web->Call(QStringLiteral("(pages => { const body = document.body; body.style.cssText = 'margin:0;display:flex;gap:%1px;height:100vh'; "
                             "body.textContent = ''; for (const page of pages) { const frame = document.createElement('iframe'); "
                             "frame.setAttribute('sandbox', 'allow-same-origin'); frame.srcdoc = page; "
                             "frame.style.cssText = 'flex:1;min-width:0;height:100%;border:0;background:#fff'; body.append(frame); } })(%2)")
                  .arg(QString::number(Gap), both));
}

void CardPreview::ScrollBy(int pixels) {
    if (web != nullptr) {
        web->Call(QStringLiteral("for (const frame of document.querySelectorAll('iframe')) frame.contentWindow.scrollBy(0, %1)").arg(pixels));
        return;
    }
    for (int i = 0; i < 2; ++i) {
        scrolled[i] = std::clamp(scrolled[i] + pixels, 0, std::max(0, static_cast<int>(plain[i]->size().height()) - height()));
    }
    update();
}

void CardPreview::resizeEvent(QResizeEvent*) {
    if (web != nullptr) {
        web->setGeometry(rect());
    }
    for (int i = 0; i < 2; ++i) {
        plain[i]->setTextWidth(Side(i).width());
    }
}

void CardPreview::paintEvent(QPaintEvent*) {
    if (web != nullptr) {
        return;
    }
    QPainter p(this);
    for (int i = 0; i < 2; ++i) {
        const QRect side = Side(i);
        if (side.isEmpty() || pages[i].isEmpty()) {
            continue;
        }
        p.save();
        p.setClipRect(side);
        p.fillRect(side, Qt::white);
        p.translate(side.left(), -scrolled[i]);
        QAbstractTextDocumentLayout::PaintContext context;
        context.palette.setColor(QPalette::Text, Qt::black);
        context.clip = QRectF(0, scrolled[i], side.width(), side.height());
        plain[i]->documentLayout()->draw(&p, context);
        p.restore();
    }
}

void CardPreview::wheelEvent(QWheelEvent* event) {
    ScrollBy(-event->angleDelta().y() / 2);
    event->accept();
}

void CardPreview::mousePressEvent(QMouseEvent* event) {
    event->accept();
}

} // namespace Home
