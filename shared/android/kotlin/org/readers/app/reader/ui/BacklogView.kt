// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.Context
import android.graphics.drawable.GradientDrawable
import android.os.Handler
import android.os.Looper
import android.text.Editable
import android.text.TextWatcher
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.google.android.material.color.MaterialColors
import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.concurrent.Executors
import org.readers.app.R
import org.readers.app.reader.PresentedLine
import org.readers.app.reader.ReaderSession
import org.readers.app.reader.ReaderSettings
import org.readers.app.reader.dict.DictionaryStore
import org.readers.app.reader.dict.LineWord
import org.readers.app.reader.mining.LineReplay
import org.readers.app.reader.screen.Area
import org.readers.app.reader.stats.LineAccounting
import org.readers.app.reader.stats.ReadingRules
import org.readers.app.reader.store.BacklogEntry
import org.readers.app.reader.store.ReaderDatabase

/**
 * Every line read in a game, oldest at the top, searchable. Words can be looked up and made into
 * cards here as in the game; a card from an older line gets that line's kept screenshot and
 * audio when they are still held. The backlog screen's content ([ReaderBacklogActivity]), and the
 * backlog an app's companion shows in its own window over another app's game, where a screen of
 * its own would take the keys from the game (and GameNative pauses then).
 */
class BacklogView(
    context: Context,
    private val game: String,
    /** The search field: none where typing would take the keys from the game for good. */
    searchable: Boolean = true,
    /** The lines' size beside the game's text size: larger on a screen of its own, read from a distance. */
    private val textScale: Float = 1.15f,
    /** What the search field starts with. */
    search: String = "",
    /** Follow new lines as they arrive in play (live backlog on a second display). */
    private val live: Boolean = false,
    /** Shows why a card could not be made with a way to open Anki setup; true when it did ([LookupLayer]). */
    offerAnkiSetup: ((String) -> Boolean)? = null,
    /** Where the popup is drawn, over more than the lines; null: over the lines. */
    private val popupOver: FrameLayout? = null,
    /** The lines and nothing else, the newest larger: a second display given over to the text. */
    private val stream: Stream? = null,
    openDictionaries: () -> Unit,
) : LinearLayout(context) {
    /**
     * How the lines are drawn and looked up where they are the whole display ([LowerDesk]): as the line
     * alone is there, whose popup they use.
     */
    class Stream(
        val look: ReaderFaces.Look,
        val lookups: LookupLayer,
        /** The newest line's size beside the game's text size; [textScale] is that of the lines before it. */
        val newestScale: Float,
        /** A word at an offset of a line was tapped, its row at these bounds of the view. */
        val onWord: (view: ReaderTextView, line: PresentedLine, offset: Int, bounds: android.graphics.Rect) -> Unit,
    )

    private val main = Handler(Looper.getMainLooper())
    private val worker = Executors.newSingleThreadExecutor()
    private val db: ReaderDatabase = ReaderSession.database(context)
    private val settings = ReaderSettings(context)
    private val listView: RecyclerView
    private val empty: TextView
    private val adapter = LineAdapter()
    private val time = DateTimeFormatter.ofPattern("yyyy/MM/dd HH:mm")
    private var query = search.trim()
    private var loading = false
    private var reachedStart = false
    private var gone = false
    private val liveListener = object : ReaderSession.Listener {
        override fun onLine(presented: PresentedLine) {
            if (gone || query.isNotEmpty() || presented.backlogId <= 0L) return
            if (ReaderSession.gameKey.isNotEmpty() && ReaderSession.gameKey != game) return
            val lm = listView.layoutManager as LinearLayoutManager
            val nearBottom = adapter.itemCount == 0 || lm.findLastVisibleItemPosition() >= adapter.itemCount - 2
            val entry = BacklogEntry(
                id = presented.backlogId,
                game = game,
                line = presented.line,
                characters = presented.accounting.characters,
                reread = presented.accounting.reread,
                counted = presented.accounting.counted && presented.accounting.characters > 0,
            )
            if (adapter.append(entry)) {
                empty.visibility = View.GONE
                if (nearBottom) listView.scrollToPosition(adapter.itemCount - 1)
            }
        }
    }

    /** The popup over the lines. */
    val lookups: LookupLayer

    /** The row above the lines: the search field and Clear duplicates. */
    private val topBar: LinearLayout

    /** Puts [view] (a screen's back arrow) at the start of the row above the lines. */
    fun addLeading(view: View) {
        topBar.addView(view, 0, LayoutParams(WRAP, WRAP).apply { marginEnd = dp(4f) })
    }

    /** Keeps the top row clear of round buttons drawn over both of its corners. */
    fun keepCornersClear() {
        topBar.setPadding(dp(CORNER_BUTTON), topBar.paddingTop, dp(CORNER_BUTTON), topBar.paddingBottom)
    }

    /** A line came: it is the newest now, and is shown unless a finger is moving the lines. */
    fun arrived(presented: PresentedLine) {
        val entry = BacklogEntry(presented.backlogId, game, presented.line, presented.accounting.characters,
            presented.accounting.reread, presented.accounting.counted && presented.accounting.characters > 0)
        if (adapter.append(entry) && listView.scrollState != RecyclerView.SCROLL_STATE_DRAGGING) toNewest()
    }

    /** Scrolls to the newest line. */
    fun toNewest() {
        listView.stopScroll()
        if (adapter.itemCount > 0) listView.scrollToPosition(adapter.itemCount - 1)
    }

    /** The lines are scrolled away from the newest. */
    val scrolledBack: Boolean get() = listView.canScrollVertically(1)

    /** Marks [range] in [line] where that is shown: a word looked up on the other display. */
    fun mark(line: PresentedLine, range: IntRange?) = eachLine { holder, entry ->
        holder.text.setHighlight(range?.takeIf { entry.id == line.backlogId })
    }

    private var cursorLine = 0L
    private var cursorRange: IntRange? = null

    /** Lookup mode's cursor is on [range] of [line], wherever that is shown now or later; null: it is on none. */
    fun cursor(line: PresentedLine?, range: IntRange?) {
        cursorLine = line?.backlogId ?: 0L
        cursorRange = range
        eachLine { holder, entry -> holder.text.cursorRange = range?.takeIf { entry.id == cursorLine } }
    }

    /** The view that shows [line], or null while it is scrolled away or not laid out. */
    fun viewOf(line: PresentedLine): ReaderTextView? {
        var found: ReaderTextView? = null
        eachLine { holder, entry -> if (entry.id == line.backlogId) found = holder.text }
        return found
    }

    /** The text of a line is at this place of the view. */
    fun textAt(x: Float, y: Float): Boolean {
        val top = (listView.parent as View).top
        val row = listView.findChildViewUnder(x, y - top) ?: return false
        val text = (listView.getChildViewHolder(row) as LineHolder).text
        val inRow = y - top - row.top
        return inRow >= text.top && inRow < text.bottom
    }

    /** The settings for the text changed. */
    @android.annotation.SuppressLint("NotifyDataSetChanged")
    fun restyle() = adapter.notifyDataSetChanged()

    private fun eachLine(act: (LineHolder, BacklogEntry) -> Unit) {
        for (at in 0 until listView.childCount) {
            val holder = listView.getChildViewHolder(listView.getChildAt(at)) as LineHolder
            adapter.entryAt(holder.bindingAdapterPosition)?.let { act(holder, it) }
        }
    }

    init {
        orientation = VERTICAL
        ReaderTextView.markStyle = settings.wordMark
        ReaderTextView.markColour = settings.wordMarkColour
        topBar = LinearLayout(context).apply {
            orientation = HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(12f), dp(6f), dp(12f), dp(6f))
        }
        if (searchable) {
            val field = EditText(context).apply {
                setHint(R.string.reader_backlog_search)
                isSingleLine = true
                typeface = ReaderFaces.text(context)
                setText(query)
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f)
                setPadding(dp(8f), dp(6f), dp(8f), dp(6f))
                minimumHeight = dp(44f)
                imeOptions = android.view.inputmethod.EditorInfo.IME_ACTION_SEARCH or android.view.inputmethod.EditorInfo.IME_FLAG_NO_EXTRACT_UI
                // A second display's window has the keyboard only while something in it is typed in.
                SheetPlace.of(context)?.let { place ->
                    setOnFocusChangeListener { _, has -> place.typing(has) }
                    setOnEditorActionListener { view, _, _ -> view.clearFocus(); true }
                }
                addTextChangedListener(object : TextWatcher {
                    override fun afterTextChanged(s: Editable) {
                        query = s.toString().trim()
                        reload()
                    }

                    override fun beforeTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) = Unit
                    override fun onTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) = Unit
                })
            }
            topBar.addView(field, LayoutParams(0, WRAP, 1f))
        } else {
            topBar.addView(View(context), LayoutParams(0, 1, 1f))
        }
        // A button in the reader's own look: small spaced capitals between hairlines.
        val clearBtn = android.widget.Button(context, null, 0).apply {
            text = context.getString(R.string.reader_backlog_clear_duplicates)
            typeface = ReaderFaces.mono(context)
            isAllCaps = true
            letterSpacing = .1f
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f)
            setTextColor(MaterialColors.getColor(this, com.google.android.material.R.attr.colorOnSurface))
            gravity = Gravity.CENTER
            minHeight = dp(40f)
            setPadding(dp(12f), dp(6f), dp(12f), dp(6f))
            val stroke = MaterialColors.getColor(this, com.google.android.material.R.attr.colorOutline)
            background = GradientDrawable().apply { setStroke(maxOf(1, dp(.5f)), stroke) }
            isClickable = true
            isFocusable = true
            setOnClickListener { clearDuplicates() }
        }
        topBar.addView(clearBtn, LayoutParams(WRAP, WRAP).apply { marginStart = dp(8f) })
        if (stream == null) addView(topBar, LayoutParams(MATCH, WRAP))
        // Lines scroll away under an edge that is there to see.
        else addView(View(context).apply { setBackgroundColor(stream.look.rule) }, LayoutParams(MATCH, maxOf(1, dp(.5f))))
        val frame = FrameLayout(context)
        listView = RecyclerView(context).apply {
            // Few lines are at the foot too, where the next one comes.
            layoutManager = LinearLayoutManager(context).apply { stackFromEnd = stream != null }
            if (stream != null && !Motion.on(context)) itemAnimator = null
            // The chosen line has its own mark: without this Android tints the whole list on the first key.
            defaultFocusHighlightEnabled = false
            adapter = this@BacklogView.adapter
            addOnScrollListener(object : RecyclerView.OnScrollListener() {
                override fun onScrolled(recyclerView: RecyclerView, dx: Int, dy: Int) {
                    val first = (layoutManager as LinearLayoutManager).findFirstVisibleItemPosition()
                    if (first in 0..4) loadOlder()
                    // The popup stands beside a word that is on its way elsewhere.
                    if (stream != null && scrollState == RecyclerView.SCROLL_STATE_DRAGGING) lookups.close()
                }
            })
        }
        frame.addView(listView, FrameLayout.LayoutParams(MATCH, MATCH))
        empty = text(context.getString(R.string.reader_backlog_empty), 15f, com.google.android.material.R.attr.colorOnSurface).apply {
            setPadding(dp(16f), dp(24f), dp(16f), 0)
            visibility = View.GONE
        }
        frame.addView(empty)
        lookups = stream?.lookups ?: LookupLayer(context, offerAnkiSetup) { openDictionaries() }.also {
            it.ownDisplay = popupOver != null
            it.takesPad = popupOver == null // beside a game in play, the controller is the game's
            if (game != ReaderSession.gameKey) it.game = { game }
            it.passThroughAt = { x, y -> LookupLayer.areaOf(listView, it).contains(x, y) }
            (popupOver ?: frame).addView(it)
        }
        addView(frame, LayoutParams(MATCH, 0, 1f))
        if (live) ReaderSession.addListener(liveListener)
        reload()
    }

    /** Scrolls the lines by [dy] pixels (a controller's d-pad or stick, the pointer at an edge). */
    fun scrollLines(dy: Int, smooth: Boolean = true) {
        if (smooth) listView.smoothScrollBy(0, dy) else listView.scrollBy(0, dy)
    }

    /** Puts the focus on the lines, so that the first press of a controller after a touch counts too. */
    fun focusLines() {
        listView.isFocusableInTouchMode = true
        listView.descendantFocusability = FOCUS_BEFORE_DESCENDANTS
        listView.requestFocus()
    }

    /** Moves the controller-selected row by [delta] and scrolls it into view. An open popup closes. */
    fun moveSelection(delta: Int) {
        if (adapter.itemCount == 0) return
        lookups.close()
        dropWords()
        val next = (adapter.selected + delta).coerceIn(0, adapter.itemCount - 1)
        adapter.setSelected(next)
        listView.scrollToPosition(next)
    }

    /** Toggles whether the currently selected line is counted for reading stats. */
    fun toggleSelectedCounted() {
        val pos = adapter.selected
        if (pos in 0 until adapter.itemCount) {
            toggleCounted(pos)
        }
    }

    /** Looks up the word a controller is at in the selected line, or the line's first. */
    fun lookupSelected() = stepWord(0)

    // The words of the selected line, for a controller's Left and Right.
    @Volatile private var wordsOf = -1L // the entry they are of
    private var words: List<LineWord>? = null // null while they are being found
    private var wordAt = -1
    private var stepsWaiting = 0

    private fun dropWords() {
        wordsOf = -1L
        words = null
        wordAt = -1
        stepsWaiting = 0
    }

    /**
     * Looks up the next word of the selected line ([by] 1), the one before (-1) or the one it is at
     * (0). From a line just selected, forward begins at its first word and back at its last.
     * GameBacklogOverlay does the same on a computer.
     */
    fun stepWord(by: Int) {
        val entry = adapter.entryAt(adapter.selected) ?: return
        if (wordsOf == entry.id) {
            if (words == null) stepsWaiting += by else showWord(by)
            return
        }
        dropWords()
        wordsOf = entry.id
        stepsWaiting = by
        worker.execute {
            val found = runCatching {
                DictionaryStore.get(context).lookup.lineWords(entry.line, game = entry.game.ifEmpty { game }) { !gone && wordsOf == entry.id }
            }.getOrDefault(emptyList())
            main.post {
                if (gone || wordsOf != entry.id || words != null) return@post
                words = found
                showWord(stepsWaiting)
            }
        }
    }

    private fun showWord(by: Int) {
        val line = words.orEmpty()
        if (line.isEmpty()) return
        wordAt = when {
            wordAt >= 0 -> wordAt + by
            by < 0 -> line.size + by
            else -> maxOf(by - 1, 0)
        }.coerceIn(0, line.lastIndex)
        val word = line[wordAt]
        val entry = adapter.entryAt(adapter.selected) ?: return
        val holder = listView.findViewHolderForAdapterPosition(adapter.selected) as? LineHolder
        if (holder == null) {
            // Scrolled away with the stick: brought back first.
            listView.scrollToPosition(adapter.selected)
            listView.post {
                val shown = listView.findViewHolderForAdapterPosition(adapter.selected) as? LineHolder
                if (!gone && wordsOf == entry.id && shown != null) lookUp(shown, entry, word)
            }
            return
        }
        lookUp(holder, entry, word)
    }

    private fun lookUp(holder: LineHolder, entry: BacklogEntry, word: LineWord) {
        val bounds = holder.text.boundsOf(word.first)
        // A line longer than the list, or half out of it: the word's row comes into view.
        val top = holder.itemView.top + holder.text.top + bounds.top
        val bottom = top + bounds.height()
        if (top < 0) listView.scrollBy(0, top) else if (bottom > listView.height) listView.scrollBy(0, bottom - listView.height)
        val area = LookupLayer.areaOf(holder.text, lookups)
        val row = Area(area.left, area.top + bounds.top, area.right, area.top + bounds.bottom)
        lookups.lookup(holder.text, presentedOf(entry), word.first, LookupLayer.Anchor(row, area.left + bounds.left),
            maxLength = word.last - word.first + 1)
    }

    /** Lines of this run still know their audio position and may have a screenshot. */
    private fun presentedOf(entry: BacklogEntry) = ReaderSession.recentLine(entry.id)
        ?: PresentedLine(entry.line, LineAccounting(entry.characters, entry.reread, entry.counted, null), entry.id, entry.game)

    /** Plays the selected line's audio again, or stops it when it is playing. */
    fun replaySelected() {
        val entry = adapter.entryAt(adapter.selected) ?: return
        replay(entry)
    }

    private val sound = LineReplay(context)

    private fun replay(entry: BacklogEntry) = sound.toggle(entry.id, entry.line.audioPosition)

    /** Until when a second press deletes the repeated lines counted at the first, and how many. */
    private var clearUntil = 0L
    private var clearCount = 0
    private var clearAsk: ReaderSheet? = null
    private var clearCounting = false

    /**
     * Removes this game's repeated lines (a line whose speaker and text are the line's just
     * before it), after asking: the first press counts them and asks, a second press within a
     * few seconds (or the question's button) deletes them. Both off the main thread.
     */
    fun clearDuplicates() {
        if (game.isEmpty()) return
        lookups.close()
        if (clearCount > 0 && android.os.SystemClock.uptimeMillis() < clearUntil) {
            deleteDuplicates()
            return
        }
        if (clearCounting || clearAsk?.isShowing == true) return
        clearCounting = true
        worker.execute {
            val count = runCatching { db.duplicateLineCount(game) }.getOrDefault(0)
            main.post {
                clearCounting = false
                if (gone) return@post
                if (count <= 0) {
                    clearCount = 0
                    Toast.makeText(context, R.string.reader_backlog_duplicates_none, Toast.LENGTH_SHORT).show()
                    return@post
                }
                clearCount = count
                clearUntil = android.os.SystemClock.uptimeMillis() + CLEAR_AGAIN_MS
                clearAsk = SheetBuilder(context)
                    .setMessage(if (count == 1) "Delete 1 repeated line?" else "Delete $count repeated lines?")
                    .setPositiveButton("Delete") { _, _ -> deleteDuplicates() }
                    .setNegativeButton(android.R.string.cancel) { _, _ -> clearCount = 0 }
                    .setOnCancelListener { clearCount = 0 }
                    .create().apply {
                        // The same key again, while the question is up, deletes.
                        setOnKeyListener { _, keyCode, event ->
                            val same = keyCode == android.view.KeyEvent.KEYCODE_BUTTON_SELECT ||
                                keyCode == android.view.KeyEvent.KEYCODE_DEL
                            if (same && event.action == android.view.KeyEvent.ACTION_DOWN && event.repeatCount == 0) {
                                if (android.os.SystemClock.uptimeMillis() < clearUntil) deleteDuplicates()
                            }
                            same
                        }
                        show()
                    }
            }
        }
    }

    private fun deleteDuplicates() {
        clearAsk?.takeIf { it.isShowing }?.dismiss()
        clearAsk = null
        if (clearCount <= 0) return
        clearCount = 0
        clearUntil = 0L
        worker.execute {
            // Through the session, so that a running game's figures follow.
            val removed = runCatching { ReaderSession.clearDuplicateLines(context, game) }.getOrDefault(0)
            main.post {
                if (gone) return@post
                reload()
                val msg = when {
                    removed <= 0 -> context.getString(R.string.reader_backlog_duplicates_none)
                    removed == 1 -> context.getString(R.string.reader_backlog_duplicates_removed_one)
                    else -> context.getString(R.string.reader_backlog_duplicates_removed, removed)
                }
                Toast.makeText(context, msg, Toast.LENGTH_SHORT).show()
            }
        }
    }

    private fun toggleCounted(position: Int) {
        val entry = adapter.entryAt(position) ?: return
        val next = !entry.counted
        worker.execute {
            // Through the session, so that a running game's tracker neither adds the line back
            // nor keeps it in the session's figures.
            val changed = runCatching { ReaderSession.setLineCounted(context, entry.id, next) }.getOrDefault(false)
            main.post {
                if (gone) return@post
                if (changed) {
                    val chars = if (next) ReadingRules.countCharacters(entry.line.text) else 0
                    adapter.updateCounted(entry.id, next, chars)
                    Toast.makeText(
                        context,
                        if (next) R.string.reader_backlog_marked_counted else R.string.reader_backlog_marked_uncounted,
                        Toast.LENGTH_SHORT
                    ).show()
                }
            }
        }
    }

    /** Lets its worker go: the view is not shown again. */
    fun release() {
        gone = true
        clearAsk?.takeIf { it.isShowing }?.dismiss()
        sound.release()
        if (live) ReaderSession.removeListener(liveListener)
        popupOver?.removeView(lookups)
        worker.shutdown()
    }

    /** Loads the newest page (or the search result) and scrolls to the latest line. */
    fun reload() {
        val wanted = query
        loading = true
        worker.execute {
            val page = if (wanted.isEmpty()) db.recentLines(game, PAGE) else db.searchLines(game, wanted, SEARCH_LIMIT)
            main.post {
                if (gone || wanted != query) return@post
                loading = false
                reachedStart = wanted.isNotEmpty() || page.size < PAGE
                if (stream != null) {
                    // What came while the page was read is newer than all of it.
                    adapter.replace(adapter.without(page).let { page.asReversed() + it })
                    toNewest()
                    return@post
                }
                lookups.close()
                adapter.replace(page.asReversed())
                empty.visibility = if (page.isEmpty()) View.VISIBLE else View.GONE
                if (page.isNotEmpty()) listView.scrollToPosition(adapter.itemCount - 1)
            }
        }
    }

    private fun loadOlder() {
        if (loading || reachedStart || query.isNotEmpty()) return
        val oldest = adapter.oldestId() ?: return
        loading = true
        worker.execute {
            val page = db.recentLines(game, PAGE, beforeId = oldest)
            main.post {
                if (gone) return@post
                loading = false
                reachedStart = page.size < PAGE
                adapter.prepend(page.asReversed())
            }
        }
    }

    private fun dp(value: Float): Int =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, resources.displayMetrics).toInt()

    private fun text(value: CharSequence, sizeSp: Float, colour: Int) = TextView(context).apply {
        text = value
        typeface = ReaderFaces.text(context)
        setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeSp)
        setTextColor(MaterialColors.getColor(this, colour))
        setLineSpacing(0f, 1.15f)
    }

    private inner class LineAdapter : RecyclerView.Adapter<LineHolder>() {
        private val items = ArrayList<BacklogEntry>()
        var selected: Int = -1
            private set

        fun setSelected(pos: Int) {
            if (pos == selected) return
            val prev = selected
            selected = pos
            if (prev in items.indices) notifyItemChanged(prev)
            if (selected in items.indices) notifyItemChanged(selected)
        }

        fun entryAt(pos: Int): BacklogEntry? = items.getOrNull(pos)

        /** The entries that are not in [page]. */
        fun without(page: List<BacklogEntry>): List<BacklogEntry> {
            val known = page.mapTo(HashSet()) { it.id }
            return items.filter { it.id !in known }
        }

        /** Where the newest begins: the last line, with the answers to it that follow. */
        private fun newest(): Int = items.indexOfLast { !it.line.isChoice }.let { if (it < 0) items.lastIndex else it }

        fun updateCounted(id: Long, counted: Boolean, chars: Int) {
            val idx = items.indexOfFirst { it.id == id }
            if (idx >= 0) {
                items[idx] = items[idx].copy(counted = counted, characters = chars)
                notifyItemChanged(idx)
            }
        }

        fun replace(entries: List<BacklogEntry>) {
            items.clear()
            items.addAll(entries)
            selected = if (items.isEmpty()) -1 else items.lastIndex
            notifyDataSetChanged()
        }

        fun prepend(entries: List<BacklogEntry>) {
            if (entries.isEmpty()) return
            items.addAll(0, entries)
            if (selected >= 0) selected += entries.size
            notifyItemRangeInserted(0, entries.size)
        }

        fun append(entry: BacklogEntry): Boolean {
            if (items.lastOrNull()?.id == entry.id && entry.id > 0) return false
            val before = newest()
            items.add(entry)
            selected = items.lastIndex
            notifyItemInserted(items.lastIndex)
            // The one that was the newest is a line like the others now.
            if (stream != null && before >= 0 && newest() != before) notifyItemRangeChanged(before, items.lastIndex - before)
            return true
        }

        fun oldestId(): Long? = items.firstOrNull()?.id

        override fun getItemCount() = items.size

        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): LineHolder {
            val row = LinearLayout(parent.context).apply {
                orientation = VERTICAL
                setPadding(dp(16f), dp(4f), dp(16f), dp(10f))
                layoutParams = RecyclerView.LayoutParams(MATCH, WRAP)
            }
            val headerRow = LinearLayout(parent.context).apply {
                orientation = HORIZONTAL
                gravity = Gravity.CENTER_VERTICAL
            }
            val caption = text("", if (textScale > 1f) 15f else 13f, com.google.android.material.R.attr.colorOnSurfaceVariant)
            val badge = TextView(parent.context).apply {
                typeface = ReaderFaces.text(context)
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f)
                gravity = Gravity.CENTER
                minHeight = dp(HIT)
                minWidth = dp(HIT)
                setPadding(dp(8f), dp(2f), dp(8f), dp(2f))
            }
            val play = TextView(parent.context).apply {
                text = "▶"
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
                gravity = Gravity.CENTER
                minHeight = dp(HIT)
                minWidth = dp(HIT + 8f)
                setPadding(dp(8f), dp(2f), dp(8f), dp(2f))
                contentDescription = context.getString(R.string.reader_backlog_replay)
            }
            headerRow.addView(caption, LayoutParams(0, WRAP, 1f))
            headerRow.addView(play, LayoutParams(WRAP, WRAP).apply { marginStart = dp(8f) })
            headerRow.addView(badge, LayoutParams(WRAP, WRAP).apply { marginStart = dp(8f) })
            val line = ReaderTextView(parent.context).apply {
                typeface = ReaderFaces.text(context)
                setTextSize(TypedValue.COMPLEX_UNIT_SP, settings.fontSizeSp * textScale)
                setLineSpacing(0f, 1.2f)
                wordHighlightColor = ReaderStyle.HIGHLIGHT
            }
            if (stream != null) {
                // Placed as the line alone is on that display, so that the newest is where it was.
                caption.typeface = android.graphics.Typeface.DEFAULT
                caption.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
                caption.letterSpacing = .06f
                caption.setLineSpacing(0f, 1f)
                caption.includeFontPadding = false
                caption.maxLines = 1
                headerRow.removeView(play)
                headerRow.removeView(badge)
                line.typeface = android.graphics.Typeface.DEFAULT
                line.setLineSpacing(0f, 1.1f)
                line.onEmptyTap = { lookups.close() }
                // The frame round a word is a little outside the text.
                row.clipChildren = false
                row.clipToPadding = false
            }
            row.addView(headerRow, LayoutParams(MATCH, WRAP))
            row.addView(line, LayoutParams(MATCH, WRAP).apply { topMargin = if (stream != null) 0 else dp(4f) })
            return LineHolder(row, caption, play, badge, line)
        }

        override fun onBindViewHolder(holder: LineHolder, position: Int) {
            val entry = items[position]
            val line = entry.line
            holder.text.onLongPress = {
                ReaderSession.copyToClipboard(line.text)
                Toast.makeText(context, R.string.reader_line_copied, Toast.LENGTH_SHORT).show()
            }
            if (stream != null) return bindStream(stream, holder, entry, position)
            val stamp = time.format(Instant.ofEpochMilli(line.timestamp).atZone(ZoneId.systemDefault()))
            holder.caption.text = if (line.speaker.isEmpty()) stamp else "${line.speaker} · $stamp"
            val isSelected = position == selected
            if (isSelected) {
                val primary = MaterialColors.getColor(holder.itemView, com.google.android.material.R.attr.colorPrimary)
                holder.itemView.setBackgroundColor((primary and 0x00FFFFFF) or 0x22000000)
            } else {
                holder.itemView.background = null
            }
            // Only a line left out of the statistics has a badge. On a counted one, the usual case, the
            // same switch is a plain word.
            val ink = MaterialColors.getColor(holder.badge, com.google.android.material.R.attr.colorOnSurface)
            val muted = MaterialColors.getColor(holder.badge, com.google.android.material.R.attr.colorOnSurfaceVariant)
            holder.badge.text = context.getString(
                if (entry.counted) R.string.reader_backlog_counted else R.string.reader_backlog_uncounted
            )
            holder.badge.setTextColor(if (entry.counted) muted else ink)
            holder.badge.background = if (entry.counted) null else GradientDrawable().apply {
                setColor(0)
                setStroke(dp(1f), (ink and 0x00FFFFFF) or 0x66000000)
            }
            holder.play.setTextColor(muted)
            holder.play.setOnClickListener {
                val pos = holder.bindingAdapterPosition
                if (pos != RecyclerView.NO_POSITION) {
                    setSelected(pos)
                    entryAt(pos)?.let { replay(it) }
                }
            }
            holder.badge.setOnClickListener {
                val pos = holder.bindingAdapterPosition
                if (pos != RecyclerView.NO_POSITION) {
                    setSelected(pos)
                    toggleCounted(pos)
                }
            }
            holder.text.setTextColor(
                MaterialColors.getColor(
                    holder.text,
                    if (entry.reread && settings.rereadColour) {
                        com.google.android.material.R.attr.colorError
                    } else {
                        com.google.android.material.R.attr.colorOnSurface
                    }
                )
            )
            holder.text.setLine(line.text, line.ruby, settings.showFurigana)
            val presented = presentedOf(entry)
            holder.text.onCharacterTap = { offset, bounds ->
                val pos = holder.bindingAdapterPosition
                if (pos != RecyclerView.NO_POSITION) setSelected(pos)
                // Right next to the tapped word, above or below its row.
                val area = LookupLayer.areaOf(holder.text, lookups)
                val row = Area(area.left, area.top + bounds.top, area.right, area.top + bounds.bottom)
                lookups.lookup(holder.text, presented, offset, LookupLayer.Anchor(row, area.left + bounds.left))
            }
        }

        private fun bindStream(stream: Stream, holder: LineHolder, entry: BacklogEntry, position: Int) {
            val line = entry.line
            val look = stream.look
            val newest = position >= newest()
            // Answers stand close under the line they are for.
            holder.itemView.setPadding(dp(18f), if (line.isChoice) 0 else dp(10f), dp(22f), dp(10f))
            holder.caption.text = line.speaker
            (holder.caption.parent as View).visibility = if (line.speaker.isEmpty()) View.GONE else View.VISIBLE
            holder.caption.setTextColor(if (newest) look.accent else look.muted)
            holder.text.setTextColor(
                when {
                    line.isChoice -> if (newest) look.accent else look.muted
                    entry.reread && settings.rereadColour -> look.muted
                    else -> look.ink
                }
            )
            val scale = if (newest) stream.newestScale else textScale
            holder.text.setTextSize(TypedValue.COMPLEX_UNIT_SP, settings.fontSizeSp * if (line.isChoice) .85f else scale)
            holder.text.setLine(line.text, line.ruby, settings.showFurigana)
            holder.text.cursorRange = cursorRange?.takeIf { entry.id == cursorLine }
            val presented = presentedOf(entry)
            holder.text.onCharacterTap = { offset, bounds -> stream.onWord(holder.text, presented, offset, bounds) }
        }
    }

    private class LineHolder(row: View, val caption: TextView, val play: TextView, val badge: TextView, val text: ReaderTextView) : RecyclerView.ViewHolder(row)

    private companion object {
        const val MATCH = ViewGroup.LayoutParams.MATCH_PARENT
        const val WRAP = ViewGroup.LayoutParams.WRAP_CONTENT
        const val PAGE = 200

        /** The room, in dp, that a round button with its margins takes in a corner of the display. */
        const val CORNER_BUTTON = 48f

        /** A row's keys are at least this large, in dp, for a finger. */
        const val HIT = 40f

        const val SEARCH_LIMIT = 500
        /** How long after the question a second press of the same key deletes. */
        const val CLEAR_AGAIN_MS = 4_000L
    }
}
