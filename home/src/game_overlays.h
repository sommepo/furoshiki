// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QLineEdit>
#include <QList>
#include <QMap>
#include <QPixmap>
#include <QPointer>
#include <QRectF>
#include <QString>
#include <QTextLayout>
#include <QTimer>
#include <QWidget>
#include "backlog/new_words.h"
#include "choice_picker.h"
#include "choices_overlay.h"
#include "reader/desktop/reader_database.h"
#include "reader/desktop/screen_text.h"
#include "reader/qt/lookup_flow.h"
#include "reader/qt/reader_session.h"
#ifndef READER_NO_EXPLAIN
#include "reader/desktop/explain.h"
#endif

namespace Home {

/**
 * Native in-game Backlog overlay over the paused game: matches the in-game menu's blurred
 * backdrop and shelf theme palette, displays speaker names and timestamps in large readable
 * Japanese type, and is fully navigable with a controller (no pointer required), keyboard, or mouse.
 */
/// The families the backlog's Japanese lines are drawn in for a Backlog font choice
/// (ReaderSettings::BacklogFont), the system's Japanese fonts behind them; and that font.
[[nodiscard]] QStringList BacklogFamilies(const QString& choice);
[[nodiscard]] QFont BacklogFont(const QString& choice, int pixels);

/// What is said once a line was counted, or taken out of the statistics, by hand; `changed` is what
/// ReaderSession::SetLineCountedLater gives.
[[nodiscard]] QString LineCountedSaid(std::optional<bool> changed, bool counted);

class GameBacklogOverlay : public QWidget {
public:
    ~GameBacklogOverlay() override;
    static GameBacklogOverlay* Open(QWidget* over, const ChoicePicker::Colours& colours,
                                    std::function<void(const ReaderApp::PresentedLine&)> on_explain);
    /// The backlog of a game that need not be playing, over the library: `game` by its ID, with
    /// the search open for `text`, or all of it where that is empty.
    static GameBacklogOverlay* OpenAt(QWidget* over, const ChoicePicker::Colours& colours, const QString& game, const QString& text,
                                      std::function<void(const ReaderApp::PresentedLine&)> on_explain);
    /// Told when this run was saved from here: its reading log (true) or all its voices (false).
    std::function<void(bool log)> run_saved;
    /// The same list as a part of another window (the companion's Backlog tab): no card, header,
    /// foot or backdrop, the newest line followed as lines come, never closed by a click or a key.
    /// Its words (a card made from its popup) go to `notify`.
    /// A row of tools over it: count or uncount the chosen line, count every line shown that is
    /// not, clear repeated lines. New lines are followed unless the pointer is on the list or its
    /// popup is open; then once it leaves. Lines that are not counted are marked in `uncounted`.
    static GameBacklogOverlay* Embed(QWidget* parent, const ChoicePicker::Colours& colours,
                                     std::function<void(const QString&)> notify, const QColor& uncounted = QColor());

    bool Key(int key);
    /// What MORE offers: starred lines alone, those with a new word alone, the game's choices, and the
    /// backlog saved as a file.
    void OpenMore();
    /// Every choice of the game with the answers given (choices_overlay.h), over the backlog.
    void OpenChoices();
    /// Going back to a choice of the running game; without it the choices are only shown.
    void SetChoices(std::function<ChoicesHost()> host) {
        choices_host = std::move(host);
    }
    /// Closed whatever is open over it: a state was loaded, and the game goes on.
    void CloseAll();
    /// Saves the game's backlog, or its starred lines, in Downloads as text or as a table.
    void Export(bool starred, bool table);
    /// This run's lines as a reading log (reading_log.h). Asks for its colours first where none were
    /// chosen yet, and keeps the answer.
    void SaveReadingLog();
    /// What an export ends with: where the file is, or why there is none.
    void Exported(const QString& path, const QString& none);
    /// Saves the voices of the lines shown, of those read in this run, in Downloads: one sound file
    /// and their text timed to it.
    void SaveAsAudio();
    void Notify(const QString& text);
    /// The game's own picture behind the card, blurred (ChoicePicker::GameBackdrop); until it
    /// comes, and where there is none, a plain dark ground.
    void SetGamePicture(const QImage& frame, const QRectF& where);
    /// Whether a dictionary popup is open over the backlog.
    [[nodiscard]] bool PopupOpen() const;
    /// East pressed or let go over the open popup: a tap opens "more", a hold an inflected word's parts.
    void PadMore(bool down);
    /// A lookup of `text` in the newest line that has it, as a click on its first character
    /// (page scripts); false when no line has it.
    bool LookUpText(const QString& text);
    /// Shows line `id` of `game` (the one playing or another) in the middle of the list, chosen,
    /// with what was said around it.
    void GoTo(const QString& game, qint64 id);
    /// The search field opened with `text` in it: every kept line of the game that has it.
    void Search(const QString& text);
    /// Its lookups: the popup over its lines.
    [[nodiscard]] ReaderUi::LookupFlow* Lookups() const {
        return lookups.get();
    }

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    GameBacklogOverlay(QWidget* over, const ChoicePicker::Colours& colours,
                       std::function<void(const ReaderApp::PresentedLine&)> on_explain);
    /// Reads the lines again: the newest at the foot (keep_id -1), else that line in view with
    /// those around it. With a search, the lines that have its words.
    /// `glide`: the list moves there rather than jumping.
    void LoadLines(qint64 keep_id = -1, bool glide = false);
    /// The next lines before the first shown, or after the last, once the view is near them.
    void LoadMore();
    void Prepend(const QList<ReaderApp::BacklogEntry>& older);
    void Append(const QList<ReaderApp::BacklogEntry>& newer);
    /// Each row's place and height for the overlay's width.
    void LayoutRows();
    void PlaceSearch();
    /// The chosen line in the middle of the list.
    void CentreChosen();
    /// The search ended: the whole backlog again, at the line chosen among what was found.
    void CloseSearch();
    /// Selects or deselects a line for a card of several; Extend selects every line from the one
    /// selected last to `index`.
    void ToggleMark(int index);
    void Extend(int index);
    /// One card of the selected lines, else of the chosen line.
    void AddCard();
    /// The frames run again (the open fade, a scroll, a notice); they stop once nothing moves.
    void Animate();
    /// Takes back the question that Clear duplicates asked; true when one was asked.
    bool CancelClear();
    [[nodiscard]] QRectF Card() const;
    [[nodiscard]] QRectF ListRect() const;
    [[nodiscard]] double MetaColWidth() const;
    [[nodiscard]] double TextWidth() const;
    void LayoutText(QTextLayout& layout, int index, double text_width) const;
    [[nodiscard]] double RowHeight(int index, double text_width) const;
    [[nodiscard]] int CharOffsetAt(int index, const QPointF& pt, double row_y, double text_x, double text_w) const;
    /// Where the characters `first` to `last` (both included) of an entry are drawn: one
    /// rectangle per line they are on. SpanRect is the first of them.
    [[nodiscard]] QList<QRectF> SpanRects(int index, int first, int last, double row_y, double text_x, double text_w) const;
    [[nodiscard]] QRectF SpanRect(int index, int first, int last, double row_y, double text_x, double text_w) const;
    void BuildWordsForChosen();
    /// Looks up the word at `offset` of row `index`; `scroll`: the row is scrolled into view
    /// (keys and clicks), not for a pointer resting on it. `longest` above 0: no further than that
    /// many characters, for a word stepped to with the keys (BuildWordsForChosen).
    void LookupAt(int index, int offset, bool scroll = true, int longest = -1);
    void ToggleCounted(int index);
    void ToggleStarred(int index);
    /// Plays the chosen line's audio again, or stops it when it is that line's.
    void Replay();
    /// The first press asks, with how many lines would go; a second within a few seconds deletes.
    /// Both counted and deleted off the GUI thread.
    void ClearDuplicates();
    /// Counts every line shown that is not counted; the first press asks, as ClearDuplicates.
    void CountAll();
    /// Embedded: the newest line chosen and scrolled to, or, while the list is being read, kept
    /// for when the pointer leaves (`line_came`: the lines are read again meanwhile).
    void Follow(bool line_came);
    [[nodiscard]] double ToolsHeight() const;
    void EnsureVisible(int index);
    /// Only the lines with a word new to the player of this run, or of the game's last session where it
    /// was not played since the program started, from the first of them on. They come in as they are
    /// found (NewWordLines::Find).
    void ShowNewWords();
    void FindNewWords();
    /// Where the lines that ShowNewWords looks through begin; -1: there are none.
    [[nodiscard]] qint64 FirstOfSession() const;
    /// All lines again after the starred ones or those with a new word, at the line in hand.
    void ShowAllLines();
    /// The new word before (-1) or after (1) the word in hand, on whichever line, looked up.
    void StepNewWord(int by);
    void GoToNewWord(const NewWords::Place& place, bool look_up);
    /// Where the word in hand is: that of the popup, else the one stepped to, else an end of the line.
    [[nodiscard]] NewWords::Cursor CursorNow(int by) const;
    /// The new word in hand; nothing on another word or none.
    [[nodiscard]] std::optional<NewWords::Place> NewWordInHand() const;
    /// The word `key` was dealt with: it leaves the list, and the cursor goes on to the next one.
    void DropNewWord(const std::string& key, NewWords::Cursor from, bool look_up);
    void IgnoreNewWord();
    void Leave();
    [[nodiscard]] static ReaderApp::PresentedLine PresentedOf(const ReaderApp::BacklogEntry& entry);
    [[nodiscard]] ReaderApp::PresentedLine PresentedFor(int index) const;
    [[nodiscard]] ReaderApp::PresentedLine SelectedPresented() const;

    ChoicePicker::Colours colours;
    QFont jp_font, speaker_font, meta_font;
    QString font_choice; ///< The setting jp_font was made for (ReaderSettings::BacklogFont)
    /// jp_font as the backlog font setting has it; true when it changed.
    bool UseFontChoice();
    QList<ReaderApp::BacklogEntry> entries; // oldest first, newest at bottom
    bool older_left{};              ///< Lines before the first shown are kept too
    bool newer_left{};              ///< Lines after the last shown are kept too
    QLineEdit* search{};            ///< Shown while searching
    QTimer search_soon;             ///< The search made once typing pauses
    bool searching{};
    bool starred_only{};            ///< Only the lines with a star are shown
    bool new_only{};                ///< Only the lines with a new word are shown
    /// new_only: the new words of each line shown, in the order of `entries`.
    std::vector<NewWords::Line> new_words;
    enum class Finding { UnderWay, NoDeck, Done };
    Finding finding{Finding::Done};
    std::optional<NewWords::Cursor> back_at; ///< Where the player was as the words were asked for again
    int deck_tries{};               ///< How often the copy of the deck was asked for in vain
    bool any_dealt_with{};          ///< A word left the list since it was opened
    std::shared_ptr<std::atomic<bool>> stop_finding;
    QPointer<ChoicePicker> more;    ///< OpenMore's list while it is up
    QPointer<ChoicesOverlay> choices; ///< OpenChoices' page while it is up
    std::function<ChoicesHost()> choices_host;
    bool exporting{};
    bool joining_voices{};          ///< SaveAsAudio is at work
    QString found_for;              ///< What the lines shown were searched for
    QMap<qint64, ReaderApp::BacklogEntry> marked; ///< Lines selected for one card, oldest first
    qint64 marked_last{-1};         ///< The line selected last, where Extend starts
    QString of_game; ///< OpenAt's game; empty: the one playing
    [[nodiscard]] QString GameKey() const;
    QString game_title;
    int chosen{};
    int hover{-1};
    double scroll_y{};
    double scroll_target{};
    double total_height{};
    QList<double> row_tops;
    QList<double> row_heights;
    QSize laid_out_for; ///< The size the rows were laid out for
    QString notice;
    qint64 notice_until{};
    qint64 clear_until{}; ///< Until when a second press of Clear duplicates deletes; 0: not asked
    bool clear_busy{};    ///< Counting or deleting
    struct BtnHit {
        QRectF rect;
        int key{};
    };
    struct CountHit {
        QRectF rect;
        int row{};
    };
    QList<BtnHit> btn_hits;
    QList<CountHit> count_hits;
    QList<CountHit> star_hits; ///< The stars
    QList<CountHit> mark_hits; ///< The boxes that select a line
    std::unique_ptr<ReaderUi::LookupFlow> lookups;
    qint64 mark_id{-1};
    int mark_first{-1};
    int mark_last{-1};
    int words_row{-1};
    QList<ReaderApp::WordWalk::Span> words;
    int word_at{-1};
    /// The line whose audio is playing, or -1.
    qint64 playing_id{-1};
    std::function<void(const ReaderApp::PresentedLine&)> on_explain;
    QPixmap behind;
    QElapsedTimer clock;
    QTimer frames;
    bool leaving{};
    qint64 left_at{};
    bool embedded{};
    QColor uncounted_ink; ///< Embedded: the mark of a line not counted (none: not marked)
    std::function<void(const QString&)> notify_out; ///< Embedded: where its words go
    QTimer reload; ///< Embedded: the lines read again shortly after a new one
    bool follow_pending{}; ///< Embedded: a new line came while the list was being read
    QTimer follow_check;   ///< Embedded: whether the list is still being read, asked again
    qint64 count_all_until{}; ///< Until when a second press of Count all counts; 0: not asked
    /// What the blurred picture under the popup was painted from (LookupFlow::RefreshBehind): the
    /// picture is made again once this differs.
    struct Drawn {
        double scroll{};
        qint64 mark{-1};
        int first{-1}, last{-1}, chosen{-1}, hover{-1};
        qsizetype lines{}, marked{};
        QSize size;
        bool operator==(const Drawn&) const = default;
    };
    [[nodiscard]] Drawn DrawnNow() const;
    Drawn behind_popup;
    QTimer popup_behind; ///< The picture made again, at most this often while the list moves
    bool by_pointer{};   ///< The open popup came up under a resting pointer, not by a press or a key
    QPointF pointer_at{-1000, -1000}; ///< Where the pointer was last
    std::optional<QPointF> tapped_out; ///< Where a press closed the popup: no hover lookup until the pointer leaves there
    QTimer hover_later; ///< A hover lookup held back after the pointer jumped (a finger's tap starts so)
    /// The popup's own word is at this place of the list.
    [[nodiscard]] bool OnPopupsWord(const QPointF& at) const;
    /// The word at `at` looked up as the pointer rests on it.
    void HoverLookup(const QPointF& at);
    /// The row at a place of the list and the character there; -1 for none.
    [[nodiscard]] std::pair<int, int> RowAndCharacterAt(const QPointF& at) const;
    qint64 wheel_at{-100000};  ///< When the list was last scrolled (clock), for the pause after it
};

#ifndef READER_NO_EXPLAIN
/**
 * Native in-game Explain Line overlay over the paused game: displays the source line, speaker,
 * English translation, per-segment grammar breakdown, and notes in Furoshiki's native style,
 * scrollable and actionable with a controller without a pointer.
 */
class GameExplainOverlay : public QWidget {
public:
    static GameExplainOverlay* Open(QWidget* over, const ChoicePicker::Colours& colours,
                                    const ReaderApp::PresentedLine& presented,
                                    std::function<void(const ReaderApp::PresentedLine&)> on_card);

    bool Key(int key);
    void Notify(const QString& text);
    /// The game's own picture behind the card, as the backlog's.
    void SetGamePicture(const QImage& frame, const QRectF& where);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    GameExplainOverlay(QWidget* over, const ChoicePicker::Colours& colours,
                       const ReaderApp::PresentedLine& presented,
                       std::function<void(const ReaderApp::PresentedLine&)> on_card);
    void Fetch(bool force);
    /// The frames run again (the open fade, a scroll, a notice); they stop once nothing moves.
    void Animate();
    [[nodiscard]] QRectF Card() const;
    [[nodiscard]] QRectF BodyRect() const;
    void Leave();

    ChoicePicker::Colours colours;
    QFont jp_font, body_font, meta_font, seg_font;
    ReaderApp::PresentedLine presented;
    ReaderApp::Explain::Answer answer;
    bool asking{false};
    bool has_answer{false};
    double scroll_y{};
    double scroll_target{};
    double content_height{};
    QString notice;
    qint64 notice_until{};
    struct BtnHit {
        QRectF rect;
        int key{};
    };
    QList<BtnHit> btn_hits;
    std::function<void(const ReaderApp::PresentedLine&)> on_card;
    QPixmap behind;
    QElapsedTimer clock;
    QTimer frames;
    bool leaving{};
    qint64 left_at{};
};
#endif

} // namespace Home
