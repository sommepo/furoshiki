// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QPointer>
#include <QRectF>
#include <QString>
#include "crt_page.h"
#include "popup_style.h"
#include "reader/desktop/dictionary.h"
#include "side_page.h"

namespace ReaderUi {
class PopupWeb;
}

namespace Home {

/**
 * The popup's editor (Settings, Popup, Popup editor): the popup as it is drawn over a game, on a
 * game's screenshot whose words can be pointed at, and beside it the style, its font and its
 * colours. For all consoles, one console or the game playing, kept in the program's layers
 * (popup_style.h) at each change.
 */
class PopupEditor : public SidePage {
public:
    using Target = CrtPage::Target;
    using Source = CrtPage::Source;

    PopupEditor(QWidget* parent, PlaySettings& play, QString folder);

    /// Over the whole window, at the settings `at` names. False without a style yet.
    bool Open(const QList<Target>& targets, int at);
    /// The preview's picture is another now: asked for again.
    void SourceChanged();
    /// For page scripts: the pointer at a place, in the window's own units (1280 by 720), and what
    /// the page shows, in a line.
    void PointAt(const QPointF& sheet);
    [[nodiscard]] QString Said() const;

    // Trying the popup with the controller: its buttons do on the picture's words and in the popup
    // what they do in Lookup mode, until south ends it.
    static constexpr uint32_t LeftTrigger = 1U << 30, RightTrigger = 1U << 31;
    [[nodiscard]] bool Trying() const {
        return trying;
    }
    /// What the controller holds now: SDL's buttons as bits and the triggers above; the sticks -1 to 1.
    void TakePad(uint32_t down, float left_y, float right_x, float right_y);
    /// A key while the page is up (SidePage::Key); while trying, the arrows go from word to word.
    bool Key(int key);

    std::function<QJsonObject()> pad_keys;             ///< The controller's letters, for the popup's marks
    std::function<QString(bool inside, bool opened)> try_words;     ///< How the try-out is left, for the line under the picture
    std::function<Source(const Target& target)> source_of;
    std::function<void(const Target& target)> another; ///< Another screenshot for the preview
    std::function<bool()> nsfw;               ///< Whether it may be one not rated safe
    std::function<void(bool on)> set_nsfw;
    std::function<void()> changed;            ///< A value was kept

protected:
    [[nodiscard]] int Count() const override;
    [[nodiscard]] Line LineOf(int row) const override;
    void Move(int step) override;
    void Take() override;
    void Slide(int row, double along) override;
    void TakeColour(int row, int colour) override;
    void PaintPreview(QPainter& p) override;
    void PointPreview(const QPointF& at) override;
    void PaintPanel(QPainter& p) override;
    void Resized() override;
    void Left() override;
    /// A click on the picture gives it the controller and the keyboard, one on the panel gives them back.
    void mousePressEvent(QMouseEvent* event) override;

private:
    enum class Row { Scope, Try, Style, Customise, Font, Size, Ground, Text, Highlight, Opacity, Reset, Shared, Another, Nsfw };
    /// A word found in the picture.
    struct Word {
        QRectF box; ///< In fractions of the picture
        QList<ReaderApp::LookupResult> results;
    };
    struct Colour {
        QString name, value; ///< The value as the design keeps it; empty: the style's own
        QColor colour;
    };

    [[nodiscard]] PopupStyle::Layer Layer() const;
    [[nodiscard]] QString ValueOf(const QString& reader_key) const; ///< One of the reader's popup settings there
    void Refresh();          ///< The layer's values read again, the rows made again, the popup drawn
    void Store();
    void FillRows();
    void SetCustom(const QString& key, const QString& value);
    void SetNumber(Row row, int value);
    [[nodiscard]] const QList<Colour>& ColoursOf(Row row) const;
    [[nodiscard]] int ColourNow(Row row) const;

    void ReadSource();
    void ReadWords();        ///< The picture's text by OCR, then its words in the dictionaries
    void FindWords(const QString& text, const QList<QRectF>& boxes);
    void Choose(int word);
    void SetTrying(bool on);
    void StepWord(int across, int down); ///< To the next word of the picture that way
    [[nodiscard]] QRectF PictureArea() const;
    [[nodiscard]] QRectF WordArea() const; ///< The word shown, in the window's pixels
    void PlacePopup();
    void MakePage();         ///< The popup's page, with nothing sent to it
    void ShowPopup();        ///< The word's entries, in the style as it is set
    void PageSaid(const QJsonObject& message);

    PlaySettings& play;
    QString folder;
    QList<Target> targets;
    int target{};
    bool open{};
    QList<Row> rows;

    // What the layer has.
    PopupStyle::Choices choices;
    PopupStyle::InUse in_use;
    QList<Colour> grounds, texts, highlights;
    QList<QPair<QString, QString>> fonts; ///< id, name; the first is the style's own
    int size{100}, opacity{80};

    Source source;
    QImage scaled;
    qint64 read_key{};       ///< The picture whose words were read
    int reading{};           ///< The read whose answer counts
    QList<Word> words;
    int word{-1};
    QString note;            ///< Why there are no words to point at

    bool trying{};
    bool inside{};           ///< The popup has the d-pad and the right stick, not the words
    uint32_t pad_held{};
    float stick_x{}, stick_y{};
    uint32_t repeat_bit{};   ///< The direction held, which goes on by itself
    qint64 repeat_at{};
    bool part_before{}, part_after{}; ///< The bumpers are the open parts' (the page's "parts")
    bool opened{};                    ///< Something of the entry was opened by hand (the page's "opened")

    QPointer<ReaderUi::PopupWeb> web;
    bool web_missing{};
    bool web_ended{};        ///< Its process ended once since the editor was opened
    bool below{};            ///< The popup stands under the word
    int room{200};           ///< How high it can be there
    int wanted{200};         ///< How high its page would have it
    QString backdrop;        ///< The page's own ground: the picture behind the popup
    QString sent_style, sent_css; ///< What the page is drawn with now
    bool sheets_sent{};      ///< It has the dictionaries' own stylesheets
};

} // namespace Home
