// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.os.Handler
import android.os.Looper
import java.io.File
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.ExecutorService
import org.readers.app.reader.cursor.HoverCursor
import org.readers.app.reader.dict.DictionaryStore
import org.readers.app.reader.dict.NamesDictionaries
import org.readers.app.reader.mining.MediaCapture
import org.readers.app.reader.model.ScreenLayout
import org.readers.app.reader.model.TextLine
import org.readers.app.reader.screen.ScreenText
import org.readers.app.reader.screen.ScreenTexts
import org.readers.app.reader.stats.ActivityTracker
import org.readers.app.reader.stats.LineAccounting
import org.readers.app.reader.stats.ReadingCounters
import org.readers.app.reader.stats.ReadingRules
import org.readers.app.reader.store.ReaderDatabase
import org.readers.app.reader.ReaderLog as Log
import org.readers.app.reader.ui.PadNames
import org.readers.app.reader.ui.PopupKeys
import org.readers.app.reader.ui.CrtSettings

/** A line after it was counted and stored in the backlog. */
data class PresentedLine(
    val line: TextLine,
    val accounting: LineAccounting,
    val backlogId: Long,
    /** The game's ID for a line out of the backlog; empty for one of the game being read. */
    val game: String = ""
) {
    companion object {
        /**
         * The [backlogId] of a menu's text, which is not in the backlog: below -1, and another for
         * each window, so that a word looked up in one entry is not marked in the others too.
         */
        fun menuId(window: String): Long = -2L - (window.hashCode().toLong() and 0xffffffffL)
    }
}

/** Whether a text profile is active for the running game. */
data class ProfileStatus(
    val titleId: String,
    val loaded: Boolean,
    val hooks: Int,
    val error: String
)

/**
 * The reading session of the running game: receives text from the core, counts it, keeps the
 * backlog and feeds everything that shows or forwards text.
 *
 * Listeners are called on the main thread. Database and counting work happens on one worker
 * thread, in arrival order.
 */
object ReaderSession {
    interface Listener {
        fun onLine(presented: PresentedLine) {}
        fun onProfileStatus(status: ProfileStatus) {}
        fun onActivityChanged() {}

        /** The figures of this session were saved, every quarter of a minute: nothing else changed. */
        fun onFiguresSaved() {}
        fun onCommand(command: Command) {}

        /** What [onScreen] returns changed: text appeared on screen, moved or went away. */
        fun onScreenTextChanged() {}

        /** [sessionActivity] changed. */
        fun onSessionActivity(counters: ReadingCounters?) {}
    }

    /** Actions that can be bound to controller buttons. */
    enum class Command { TOGGLE_PANEL, SENTENCE_CARD, BACKLOG, WORD_CARD, CLOSE_POPUP, CARD_UNDONE }

    /** Sends [command] to whichever overlay holds the reader panel. Any thread. */
    fun dispatch(command: Command) {
        main.post { listeners.forEach { it.onCommand(command) } }
    }

    private const val DUPLICATE_WINDOW_MS = 1500L

    /**
     * How long a button is held for the game, and how long a step of picking an answer takes
     * (the press, the game moving its cursor, the profile reporting where it is now): the
     * console's ([Console]).
     */
    private val PRESS_MS get() = Console.BUTTON_PRESS_MS
    private val PICK_STEP_MS get() = Console.PICK_STEP_MS
    private const val MAX_PICK_PRESSES = 48
    private const val HEARTBEAT_MS = 1000L
    /**
     * The statistics go to the save sync service soon after a game starts (what earlier runs
     * counted), every few minutes while it runs, and when it stops: as in every reader app.
     */
    private const val STATS_FIRST_MS = 10_000L
    private const val STATS_EVERY_MS = 5 * 60_000L
    private const val FLUSH_INTERVAL_MS = 15_000L

    private val main = Handler(Looper.getMainLooper())
    private val listeners = CopyOnWriteArrayList<Listener>()
    private var worker: ExecutorService? = null

    private var appContext: Context? = null
    private var settings: ReaderSettings? = null
    private var database: ReaderDatabase? = null
    // The running session's, set and read on its worker thread. A session that ends clears it on
    // its own worker, which may be busy until after the next session's worker has set the new
    // one: so each session holds its own ([ownTracker]) and clears only that.
    @Volatile
    private var tracker: ActivityTracker? = null

    /** This session's tracker once its worker has made it. Main thread; the cell's content, its worker's. */
    private var ownTracker: java.util.concurrent.atomic.AtomicReference<ActivityTracker?>? = null

    @Volatile
    private var titleId: String = ""
    private var title: String = ""

    /** True while OCR is active for the running game (used to arm pointer and reading mode). */
    @Volatile
    var ocrActive = false

    /** True while the game is paused for reading (keeps pointer and reading mode responsive). */
    @Volatile
    var pausedForReading = false

    @Volatile
    private var reading = false
    private var lastFlush = 0L // worker thread only
    private var lastLine: TextLine? = null // worker thread only
    private var lastPresented: PresentedLine? = null // worker thread only

    /** Which lines are on screen and where. Main thread. */
    internal val screen = ScreenTexts()

    /** The lines whose text the game is showing, with where each character is. Main thread. */
    val onScreen: Collection<ScreenText> get() = screen.onScreen

    /** Where [presented] is on screen, or null when its text is not shown (any more). */
    fun placementOf(presented: PresentedLine): ScreenText? = screen.placementOf(presented)

    /** Screenshots and audio for mining. Null while no game is running. */
    var media: MediaCapture? = null
        private set

    /** The line most recently presented. Main thread. */
    var current: PresentedLine? = null
        private set

    /**
     * What the reading session being added to holds so far: characters, time and the rest.
     * Null until a line was counted in this run. Main thread.
     */
    var sessionActivity: ReadingCounters? = null
        private set
    /** Totals for the current reading day (4am rollover) across all games, including unsaved activity. */
    var todayActivity: ReadingCounters? = null
        private set
    private var publishedActivity: ReadingCounters? = null // worker thread only
    private var publishedToday: ReadingCounters? = null // worker thread only

    /** Recent narrative lines, oldest first, to find where a line's audio ends. Main thread. */
    private val recent = ArrayDeque<PresentedLine>()
    private const val RECENT_LIMIT = 300

    /**
     * Audio history position where the line after [backlogId] began, or null when that line is
     * the newest one (its audio runs until now).
     */
    fun audioEndFor(backlogId: Long): Long? {
        val index = recent.indexOfFirst { it.backlogId == backlogId }
        if (index < 0) return null
        val start = recent[index].line.audioPosition
        for (j in index + 1 until recent.size) {
            val next = recent[j].line.audioPosition
            if (next >= 0 && (start < 0 || next > start)) return next
        }
        return null
    }

    /**
     * Audio history position of the line before [backlogId] (strictly earlier), or null.
     * Bounds pre-start voice lookback so it does not cross into an earlier line.
     */
    fun audioFloorFor(backlogId: Long): Long? {
        val index = recent.indexOfFirst { it.backlogId == backlogId }
        if (index <= 0) return null
        val start = recent[index].line.audioPosition
        for (j in index - 1 downTo 0) {
            val prev = recent[j].line.audioPosition
            if (prev >= 0 && (start < 0 || prev < start)) return prev
        }
        return null
    }

    /** A line of this run by its backlog id, with its audio position, or null. */
    fun recentLine(backlogId: Long): PresentedLine? = recent.firstOrNull { it.backlogId == backlogId }

    /** The latest choice list, shown beside the current line. Main thread. */
    var currentChoices: PresentedLine? = null
        private set

    var profileStatus: ProfileStatus = ProfileStatus("", false, 0, "")
        private set

    val isActive: Boolean get() = titleId.isNotEmpty()
    val gameKey: String get() = titleId
    val gameTitle: String get() = title

    fun database(context: Context): ReaderDatabase = synchronized(this) {
        database ?: ReaderDatabase(context.applicationContext).also { database = it }
    }

    fun addListener(listener: Listener) {
        listeners.addIfAbsent(listener)
    }

    fun removeListener(listener: Listener) {
        listeners.remove(listener)
    }

    /** Starts a session for the game being launched. Main thread. */
    fun start(context: Context, gameId: String, title: String) {
        stop()
        try {
            ReaderNative.attach()
        } catch (_: UnsatisfiedLinkError) {
            // No emulator behind this (off-device tests).
        }
        val app = context.applicationContext
        val prefs = ReaderSettings(app)
        val key = gameId.trim().uppercase()
        val db = database(app)
        appContext = app
        settings = prefs
        // A title taken from a file's name, tidied once here: the cards' source, the statistics
        // and the backlog all have it from this.
        @Suppress("NAME_SHADOWING")
        val title = TitleText.clean(title)
        this.title = title
        this.titleId = key
        current = null
        currentChoices = null
        sessionActivity = null
        todayActivity = null
        recent.clear()
        clearScreenTexts()
        profileStatus = ProfileStatus(key, false, 0, "")

        val executor = SafeWorker("ReaderWorker")
        worker = executor
        val own = java.util.concurrent.atomic.AtomicReference<ActivityTracker?>()
        ownTracker = own
        executor.execute {
            db.setGameTitle(key, title)
            tracker = ActivityTracker(db, key, idleTimeoutMs = prefs.idleTimeoutMs).apply {
                paused = prefs.statsPaused
            }.also { own.set(it) }
            lastLine = null
            lastPresented = null
            publishedActivity = null
            publishedToday = null
            lastFlush = System.currentTimeMillis()
            publishActivity()
        }
        // Install or update the game's names dictionary (docs/titles.md) from the profiles folder
        // or bundled assets. Scoped names dictionaries are active only while their game runs.
        executor.execute {
            try {
                val folders = NamesDictionaries.folders(app, app.getExternalFilesDir(null)?.let { File(it, ReaderNative.PROFILE_USER_DIR) })
                NamesDictionaries.forGame(key, NamesDictionaries.find(folders))?.let { pack ->
                    if (NamesDictionaries.ensure(DictionaryStore.get(app).database, pack)) {
                        Log.info("[Reader] Names of $key installed (${pack.revision})")
                    }
                }
            } catch (e: Exception) {
                Log.warning("[Reader] Names of $key not installed: ${e.message}")
            }
        }

        media = MediaCapture(app, prefs)
        HoverCursor.configure(prefs.cursorButton, prefs.cursorSpeed, prefs.cursorToggle)
        setStatsButton(prefs)
        org.readers.app.reader.cursor.ReadMode.configure(
            prefs.readButton.takeIf { it != prefs.cursorButton } ?: -1,
            prefs.readMark,
            prefs.readHints,
            prefs.readSkipRank,
            prefs.readStepSkipRank,
            prefs.readInputShown,
        )
        ReaderNative.setAudioCapture(prefs.captureAudio, prefs.audioHistorySeconds)
        CrtSettings.load(app)
        applyTextHookSettings()
        main.removeCallbacks(heartbeat)
        main.postDelayed(heartbeat, HEARTBEAT_MS)
    }

    /**
     * The core reports the running title. When the game was launched without a known title id
     * (opened from a file), the session started under a placeholder: restart it under the real
     * id, as long as nothing was read yet. Any thread.
     */
    internal fun adoptTitleId(key: String) {
        if (key == titleId || key.isEmpty()) return
        main.post {
            val context = appContext ?: return@post
            if (!isActive || current != null) return@post
            val keepReading = reading
            val keepFrames = media?.frameSource
            val keepClean = media?.cleanFrameSource
            start(context, key, title)
            media?.frameSource = keepFrames
            media?.cleanFrameSource = keepClean
            setReading(keepReading)
        }
    }

    /** Ends the session and saves pending activity. Main thread. */
    fun stop() {
        if (!isActive) return
        main.removeCallbacks(heartbeat)
        val executor = worker
        worker = null
        // Clear only this session's tracker; a newly started session may already have installed
        // its own tracker before this worker task executes.
        val own = ownTracker
        ownTracker = null
        executor?.execute {
            val ending = own?.getAndSet(null)
            ending?.flush()
            // Time the game was played with no new text is not reading.
            ending?.currentSessionId?.let { id ->
                runCatching { database?.recalculateReadingTime(ending.idleTimeoutMs, only = id) }
                    .onFailure { android.util.Log.w("Reader", "reading time not recalculated", it) }
            }
            if (tracker === ending) tracker = null
        }
        executor?.shutdown()
        stopping = executor
        HoverCursor.cancel()
        try {
            ReaderInput.statsButton = -1
            ReaderInput.nextChoiceButton = -1
        } catch (_: UnsatisfiedLinkError) {
            // No emulator behind this (off-device tests).
        }
        media?.release()
        media = null
        ReaderNative.setAudioCapture(false, 0)
        titleId = ""
        reading = false
        current = null
        currentChoices = null
        clearScreenTexts()
        if (sessionActivity != null) {
            sessionActivity = null
        todayActivity = null
            listeners.forEach { it.onSessionActivity(null) }
        }
    }

    /** The worker of the session that stopped last: it ends once the last activity is saved. */
    @Volatile
    private var stopping: java.util.concurrent.ExecutorService? = null

    /** Waits until what the last session counted is written. Not on the main thread. */
    fun awaitStopped(milliseconds: Long) {
        try {
            stopping?.awaitTermination(milliseconds, java.util.concurrent.TimeUnit.MILLISECONDS)
        } catch (_: InterruptedException) {
            Thread.currentThread().interrupt()
        }
    }

    /** Sets whether the game is actively running in the foreground. Main thread. */
    fun setReading(value: Boolean) {
        if (reading == value) return
        reading = value
        if (!value) {
            // A paused game does not receive button-release events.
            HoverCursor.cancel()
            org.readers.app.reader.cursor.ReadMode.stop()
            worker?.execute { tracker?.flush() }
        }
    }

    /** Re-reads preferences that affect a running session. Main thread. */
    fun onSettingsChanged() {
        val app = appContext
        val prefs = if (app != null) ReaderSettings(app).also { settings = it } else (settings ?: return)
        HoverCursor.configure(prefs.cursorButton, prefs.cursorSpeed, prefs.cursorToggle)
        setStatsButton(prefs)
        org.readers.app.reader.cursor.ReadMode.configure(
            prefs.readButton.takeIf { it != prefs.cursorButton } ?: -1,
            prefs.readMark,
            prefs.readHints,
            prefs.readSkipRank,
            prefs.readStepSkipRank,
            prefs.readInputShown,
        )
        ReaderNative.setAudioCapture(prefs.captureAudio, prefs.audioHistorySeconds)
        applyTextHookSettings()
        worker?.execute {
            tracker?.paused = prefs.statsPaused
            tracker?.idleTimeoutMs = prefs.idleTimeoutMs
        }
        main.post { listeners.forEach { it.onActivityChanged() } }
    }

    /**
     * Pauses the reading statistics, or resumes them: the menu's entry and the statistics
     * button do this. Main thread.
     */
    fun toggleStatsPaused() {
        val prefs = settings ?: return
        prefs.statsPaused = !prefs.statsPaused
        onSettingsChanged()
    }

    /** The cursor's button wins when both are set to the same one, then the statistics'. */
    private fun setStatsButton(prefs: ReaderSettings) {
        val button = prefs.statsButton.takeIf { it != prefs.cursorButton } ?: -1
        ReaderInput.statsButton = button
        ReaderInput.nextChoiceButton =
            prefs.nextChoiceButton.takeIf { it != prefs.cursorButton && it != button } ?: -1
        // Map popup controller actions through the active console's button bindings so face-button
        // prompts match the configured layout rather than raw physical key codes.
        val values = prefs.preferences.all
        val console = ReaderSettings.console
        PopupKeys.buttons = ButtonMap.PAD_BUTTONS.mapNotNull { button ->
            ButtonMap.PAD_INPUTS[ButtonMap.padSource(values, button, console)]?.let { it to button }
        }.toMap()
        PadNames.setGame(
            console.takeIf { values[PadNames.KEY_MARKS] == PadNames.MARKS_CONSOLE },
            ButtonMap.PAD_BUTTONS.associateWith { ButtonMap.padSource(values, it, console) }.filter { (button, input) -> button != input },
        )
    }

    /** Records player interaction to reset the reading idle timer. Any thread. */
    fun noteInteraction() {
        val now = System.currentTimeMillis()
        worker?.execute { tracker?.onInteraction(now) }
    }

    /** Holds (true) or lets go of (false) one button of the console, by its number: the
     *  buttons a game played by touch still needs (ui/TouchButtons). Main thread. */
    fun holdButton(code: Int, down: Boolean) {
        try {
            ReaderNative.pressButton(code, down)
        } catch (_: UnsatisfiedLinkError) {
            // No emulator behind this (off-device tests).
        }
        if (down) noteInteraction()
    }

    /** Presses and releases the configured advance button in the game. Main thread. */
    fun pressAdvance() {
        press(settings?.advanceButton ?: Console.BUTTON_YES)
        noteInteraction()
    }

    /** The game's controller: an input pressed or released. Tests put a game of their own here. */
    internal var padInput: (input: Int, down: Boolean) -> Unit = { input, down ->
        try {
            ReaderNative.pressButton(input, down)
        } catch (_: UnsatisfiedLinkError) {
            // No emulator behind this (off-device tests).
        }
    }

    /** Where the game's cursor is on a choice's answers (ReaderNative.answerCursor). Tests, too. */
    internal var answerCursor: () -> IntArray? = {
        try {
            ReaderNative.answerCursor()
        } catch (_: UnsatisfiedLinkError) {
            null
        }
    }

    /** Presses and releases one button of the console ([Console.BUTTON_YES]...). */
    private fun press(input: Int) {
        padInput(input, true)
        main.postDelayed({ padInput(input, false) }, PRESS_MS)
    }

    private var picking: Runnable? = null

    /**
     * Picks answer [answer] (from 0) of the choice on screen as a player would with the
     * controller: moves the game's cursor there with the d-pad, one press at a time while the
     * profile reports where it is (reader.cursor), then presses the console's yes ([Console.BUTTON_YES]). False, and nothing pressed,
     * when the profile does not say where the cursor is. Yes and not the advance button confirms:
     * the latter may be one that skips text. Main thread.
     */
    fun pickAnswer(answer: Int): Boolean {
        if (answerCursor() == null) return false
        picking?.let { main.removeCallbacks(it) }
        var presses = 0
        var last = Int.MIN_VALUE
        var stuck = 0
        val step = object : Runnable {
            override fun run() {
                val cursor = answerCursor()
                if (cursor == null || presses >= MAX_PICK_PRESSES) {
                    picking = null
                    return
                }
                val at = cursor[0]
                val sideways = cursor[1] == 1
                if (at == answer) {
                    picking = null
                    press(Console.BUTTON_YES)
                    return
                }
                // A press that leaves the cursor where it was, twice: something else has the input
                // (a game's lesson or message over the choice wants yes first). Yes once, then on.
                stuck = if (at == last) stuck + 1 else 0
                last = at
                if (stuck >= 2) {
                    stuck = 0
                    last = Int.MIN_VALUE
                    press(Console.BUTTON_YES)
                    presses++
                    main.postDelayed(this, PICK_STEP_MS)
                    return
                }
                press(
                    when {
                        at < answer -> if (sideways) Console.BUTTON_RIGHT else Console.BUTTON_DOWN
                        else -> if (sideways) Console.BUTTON_LEFT else Console.BUTTON_UP
                    }
                )
                presses++
                main.postDelayed(this, PICK_STEP_MS)
            }
        }
        picking = step
        step.run()
        noteInteraction()
        return true
    }

    /** Forgets the tracker's open session after sessions were deleted or cleared. */
    fun onActivityCleared() {
        worker?.execute {
            tracker?.reset()
            publishActivity()
        }
        main.post { listeners.forEach { it.onActivityChanged() } }
    }

    /**
     * Counts a backlog line, or takes it out of what was counted, by hand
     * ([ReaderDatabase.toggleLineCounted]), with what the running game's tracker has not saved yet
     * saved first and its figures and counted lines read again after, so that the session's
     * numbers match and nothing is added back later. True if the line's state changed. Waits for
     * the session's worker: not on the main thread.
     */
    fun setLineCounted(context: Context, id: Long, counted: Boolean): Boolean {
        val db = database(context)
        return onWorkerAndWait({ db.toggleLineCounted(id, counted) }) {
            val line = if (counted) null else db.lineById(id)
            val changed = db.toggleLineCounted(id, counted)
            if (changed) {
                // A line taken out can be counted again when the game shows it again.
                tracker?.reload(listOfNotNull(line?.line?.text))
                publishActivity()
            }
            changed
        }.also { changed -> if (changed) main.post { listeners.forEach { it.onActivityChanged() } } }
    }

    /**
     * Removes the lines of [game] that repeat the line just before them
     * ([ReaderDatabase.clearDuplicateLines]) the same way: how many were removed. Not on the main
     * thread.
     */
    fun clearDuplicateLines(context: Context, game: String): Int {
        val db = database(context)
        return onWorkerAndWait({ db.clearDuplicateLines(game) }) {
            val removed = db.clearDuplicateLines(game)
            if (removed > 0) {
                tracker?.reload()
                publishActivity()
            }
            removed
        }.also { removed -> if (removed > 0) main.post { listeners.forEach { it.onActivityChanged() } } }
    }

    /**
     * Recalculates the time read in every session but the one a game is open in
     * ([ReaderDatabase.recalculateReadingTime]). Not on the main thread.
     */
    fun recalculateReadingTime(context: Context): ReaderDatabase.Recalculated {
        val db = database(context)
        val idle = ReaderSettings(context).idleTimeoutMs
        return onWorkerAndWait({ db.recalculateReadingTime(idle) }) { db.recalculateReadingTime(idle, skip = tracker?.currentSessionId) }
            .also { main.post { listeners.forEach { it.onActivityChanged() } } }
    }

    /** Puts every session's time back as it was counted: how many had been changed. Not on the main thread. */
    fun restoreReadingTime(context: Context): Int {
        val db = database(context)
        return onWorkerAndWait({ db.restoreReadingTime() }) {
            db.restoreReadingTime().also {
                tracker?.reload()
                publishActivity()
            }
        }.also { main.post { listeners.forEach { it.onActivityChanged() } } }
    }

    /**
     * A change to the kept statistics ([ReaderDatabase.deleteReading], [ReaderDatabase.restoreReading])
     * with the running game's unsaved figures saved first and read again after. Not on the main thread.
     */
    fun <T> changeReading(context: Context, change: (ReaderDatabase) -> T): T {
        val db = database(context)
        return onWorkerAndWait({ change(db) }) {
            change(db).also {
                tracker?.reset()
                publishActivity()
            }
        }.also { main.post { listeners.forEach { it.onActivityChanged() } } }
    }

    /**
     * Runs [task] on the session's worker, with its tracker's unsaved figures saved first, and
     * waits for it; [alone] where no game runs here (or its session is ending), with the database
     * only. What either throws is thrown here.
     */
    private fun <T> onWorkerAndWait(alone: () -> T, task: () -> T): T {
        val executor = worker ?: return alone()
        val future = try {
            executor.submit(java.util.concurrent.Callable {
                tracker?.flush()
                task()
            })
        } catch (_: java.util.concurrent.RejectedExecutionException) {
            return alone()
        }
        return try {
            future.get()
        } catch (e: java.util.concurrent.ExecutionException) {
            throw e.cause ?: e
        }
    }

    /** Saves pending activity now, then runs [then] on the main thread. */
    fun flush(then: (() -> Unit)? = null) {
        val executor = worker
        if (executor == null) {
            then?.let { main.post(it) }
            return
        }
        executor.execute {
            tracker?.flush()
            then?.let { main.post(it) }
        }
    }

    // ---- Called from the emulation thread ----

    internal fun onNativeEvent(json: String) {
        val now = System.currentTimeMillis()
        val line = TextLine.fromJson(json, now) ?: return
        val executor = worker ?: return
        try {
            executor.execute { handleLine(line, now) }
        } catch (_: java.util.concurrent.RejectedExecutionException) {
            // The session ended while the event was on its way.
        }
    }

    internal fun onNativeLayout(json: String) {
        val layout = ScreenLayout.fromJson(json) ?: return
        main.post { applyLayout(layout) }
    }

    internal fun onNativeLog(level: Int, message: String) {
        if (level >= 2) {
            main.post {
                profileStatus = profileStatus.copy(error = message)
                listeners.forEach { it.onProfileStatus(profileStatus) }
            }
        }
    }

    internal fun onNativeProfileStatus(loaded: Boolean, hooks: Int, message: String) {
        main.post {
            profileStatus = ProfileStatus(titleId, loaded, hooks, message)
            listeners.forEach { it.onProfileStatus(profileStatus) }
        }
    }

    // ---- Worker thread ----

    private fun handleLine(line: TextLine, now: Long) {
        if (line.isMenu) {
            // Not read: only placed on the screen, for a tap to pick an entry.
            val presented = PresentedLine(line, LineAccounting(0, reread = true, counted = false, sessionId = null),
                PresentedLine.menuId(line.window))
            main.post { if (isActive && line.window.isNotEmpty()) adoptWindowLine(presented) }
            return
        }
        val db = database ?: return
        val activity = tracker ?: return
        val previous = lastLine
        if (previous != null && previous.sourceId == line.sourceId &&
            previous.channel == line.channel && previous.text == line.text &&
            now - previous.timestamp < DUPLICATE_WINDOW_MS
        ) {
            // The game laid the same text out again. Not a new line to read, but layouts from
            // now on are reported for this event.
            val shown = lastPresented
            if (line.window.isNotEmpty() && shown != null) {
                val again = PresentedLine(line, shown.accounting, shown.backlogId)
                main.post { adoptWindowLine(again) }
            }
            return
        }
        lastLine = line
        val accounting = activity.onLine(line, now)
        publishActivity()
        val id = try {
            db.insertLine(titleId, line, accounting)
        } catch (e: Exception) {
            Log.error("[Reader] Could not store line: ${e.message}")
            -1L
        }
        if (now - lastFlush > FLUSH_INTERVAL_MS) {
            activity.flush()
            lastFlush = now
        }
        val presented = PresentedLine(line, accounting, id)
        lastPresented = presented
        main.post { present(presented) }
    }

    /** Passes the session and reading-day counters on when either changed. */
    private fun publishActivity() {
        val counters = tracker?.session
        val db = database
        val today = if (db != null) {
            runCatching {
                val day = ReadingRules.readingDay(System.currentTimeMillis())
                val total = db.dayTotals(day) + (tracker?.pendingFor(day) ?: ReadingCounters())
                if (!total.isEmpty || counters != null) total else null
            }.getOrDefault(counters)
        } else counters
        if (counters == publishedActivity && today == publishedToday) return
        publishedActivity = counters
        publishedToday = today
        val key = titleId
        main.post {
            if (titleId != key || !isActive) return@post
            sessionActivity = counters
            todayActivity = today
            listeners.forEach { it.onSessionActivity(counters) }
        }
    }

    // ---- Main thread ----

    private fun present(presented: PresentedLine) {
        if (!isActive) return
        val line = presented.line
        if (line.isChoice) {
            currentChoices = presented
        } else {
            // The frame on screen still shows the previous line: keep it for that line.
            current?.let {
                media?.captureForLine(it.backlogId, immediately = true)
                // Its audio ends where this line's begins: kept for the backlog to play again.
                media?.keepClip(it.backlogId, it.line.audioPosition, line.audioPosition, audioFloorFor(it.backlogId))
            }
            current = presented
            currentChoices = null
            recent.addLast(presented)
            while (recent.size > RECENT_LIMIT) recent.removeFirst()
            media?.captureForLine(presented.backlogId, immediately = false)
        }
        if (settings?.clipboardAuto == true && !line.isChoice) copyToClipboard(line.text)
        listeners.forEach { it.onLine(presented) }
        if (line.window.isNotEmpty()) adoptWindowLine(presented)
    }


    /** [presented] is now the text of its window. */
    private fun adoptWindowLine(presented: PresentedLine) {
        if (isActive && screen.adoptLine(presented)) notifyScreenText()
    }

    private fun applyLayout(layout: ScreenLayout) {
        if (isActive && screen.applyLayout(layout)) notifyScreenText()
    }

    private fun clearScreenTexts() {
        if (screen.clear()) notifyScreenText()
    }

    private fun notifyScreenText() = listeners.forEach { it.onScreenTextChanged() }

    fun copyToClipboard(text: String) {
        val context = appContext ?: return
        try {
            val clipboard = context.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
            clipboard.setPrimaryClip(ClipData.newPlainText(Console.APP_NAME, text))
        } catch (e: Exception) {
            Log.warning("[Reader] Clipboard refused the text: ${e.message}")
        }
    }

    private fun applyTextHookSettings() {
    }


    private val heartbeat = object : Runnable {
        override fun run() {
            val now = System.currentTimeMillis()
            val isReading = reading
            current?.let { media?.keepAudioOf(it.backlogId, it.line.audioPosition) }
            worker?.execute {
                tracker?.onHeartbeat(now, isReading)
                publishActivity()
                if (now - lastFlush > FLUSH_INTERVAL_MS) {
                    tracker?.flush()
                    lastFlush = now
                    main.post { listeners.forEach { it.onFiguresSaved() } }
                }
            }
            main.postDelayed(this, HEARTBEAT_MS)
        }
    }
}
