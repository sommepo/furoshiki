// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.Activity
import android.content.Intent
import android.os.Bundle
import android.os.Process
import android.util.Log
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.FrameLayout
import android.widget.Toast
import io.github.sommepo.furoshiki.reader.ui.Motion
import io.github.sommepo.furoshiki.reader.ButtonMap
import io.github.sommepo.furoshiki.reader.Console
import io.github.sommepo.furoshiki.reader.NativeLogic
import io.github.sommepo.furoshiki.reader.NextChoice
import io.github.sommepo.furoshiki.reader.ReaderGlue
import io.github.sommepo.furoshiki.reader.Routes
import io.github.sommepo.furoshiki.reader.ReaderSession
import io.github.sommepo.furoshiki.reader.ReaderSettings
import io.github.sommepo.furoshiki.reader.mining.Miner
import io.github.sommepo.furoshiki.reader.replaceText
import java.io.File
import org.json.JSONArray
import org.json.JSONObject
import kotlin.concurrent.thread
import kotlin.math.abs
import io.github.sommepo.furoshiki.reader.ui.SheetBuilder

/**
 * One game, played through one core, in this process alone: it ends with the game. The reader
 * lies over the picture as in the reader apps ([ReaderGlue]).
 */
class GameActivity : Activity(), SurfaceHolder.Callback {
    private lateinit var surface: SurfaceView
    private var path = ""

    /** The game as the library lists it: its first disc, where [path] is the disc it starts with. */
    private var shelfPath = ""
    private var gameId = ""
    private var coreReady = false
    private var surfaceReady = false
    private var started = false
    private var resumedNow = false

    /** Android had ended the game in the background and makes this page again, with the intent of its first start. */
    private var madeAgain = false

    /** Asks for the controller a few times, as the second display's windows come and go. */
    private var takeKeysSoon: () -> Unit = {}
    private var inMenu = false
    private var leaving = false

    // The controller as the game sees it.
    private var buttons = 0L
    private val sticks = IntArray(4)
    private val triggers = IntArray(2)

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        // What the game process says, kept in a file for Share log (LogReport).
        LogReport.startGameLog(this)
        // On a device with two displays the game never turns with the sensor: the second display
        // cannot, and a game held like a book (Wish Room) turns its own picture (nds.rotation).
        if (ReaderSettings.hasSecondDisplay(this)) {
            requestedOrientation = android.content.pm.ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE
        }
        if (turnedAway()) return
        live = this
        madeAgain = state != null
        path = intent.getStringExtra(EXTRA_PATH).orEmpty()
        menusBelow = state == null && intent.getBooleanExtra(EXTRA_BELOW, false)
        shelfPath = path
        gameId = intent.getStringExtra(EXTRA_GAME).orEmpty()
        val key = intent.getStringExtra(EXTRA_CONSOLE).orEmpty()
        // Restore a remembered disc unless this set must boot from its install disc.
        discPaths = runCatching { ScanService.discsOf(JSONArray(Places.gamesFile(this, key).readText()), path) }
            .getOrDefault(listOf(path)).filter { File(it).isFile }.ifEmpty { listOf(path) }
        if (discPaths.size > 1) {
            path = ResumeNotes.startDisc(discPaths, ResumeNotes.keptDisc(this, path), gameId)
            discPaths = listOf(path) + discPaths.filter { it != path }
        }
        HomeScreen.setPlaying(this, shelfPath, key, gameId)
        Places.refreshCores(this)
        Console.use(key)
        CrtLayers.console = key
        CrtLayers.game = gameId
        PopupLayers.load(this, key, gameId)
        // The controller's buttons as this console has them (the mapping screen's layer, ButtonMap).
        ReaderSettings.console = key
        migratePadMap(this)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        surface = SurfaceView(this)
        val frame = FrameLayout(this)
        frame.addView(surface, ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
        // The menu's button, faint in the top right corner: with the on-screen buttons, since a
        // device played by touch has no Select and Start to hold (the old apps' cog).
        val density = resources.displayMetrics.density
        // The on-screen buttons in the page's theme (its ground, a hairline of its ink, the accent
        // under a finger, its small capitals' face), and the menu's button drawn as one of them.
        val shelf = ShelfLook.of(this)
        // What is active is white in Kon, as in its popup; another theme's own accent.
        val touchTop = if (shelf.key == "kon") 0xFFFFFFFF.toInt() else shelf.accent
        val touchLook = io.github.sommepo.furoshiki.reader.ui.TouchKeyFace.Look(
            fill = (shelf.ground and 0x00FFFFFF) or (0x99 shl 24),
            edge = (shelf.ink and 0x00FFFFFF) or (0x55 shl 24),
            ink = shelf.ink, accent = touchTop, onAccent = shelf.ground,
            face = ShelfLook.text(this, bold = true), oneInk = false,
            top = touchTop, cut = true, restAlpha = 1f,
        )
        io.github.sommepo.furoshiki.reader.ui.TouchButtons.lookOf = { touchLook }
        val menuButton = io.github.sommepo.furoshiki.reader.ui.TouchKeyView(
            this, io.github.sommepo.furoshiki.reader.ui.TouchKeyFace("\u2261", io.github.sommepo.furoshiki.reader.ui.TouchKeyFace.BOX, shelf.ink, touchLook, density, 0f)
        ).apply {
            contentDescription = getString(R.string.game_menu_title)
            visibility = android.view.View.GONE
            setOnClickListener { showMenu() }
        }
        val side = (38 * density).toInt()
        frame.addView(menuButton, FrameLayout.LayoutParams(side, side, android.view.Gravity.TOP or android.view.Gravity.END).apply {
            topMargin = (10 * density).toInt()
            marginEnd = (10 * density).toInt()
        })
        this.menuButton = menuButton
        // The guide's next step over the game (GuideCard), when it is asked for.
        guide = GuideCard(this, gameId).also {
            it.addTo(frame)
            it.onTap = { if (it.own != null) showGuideMenu() else showGuideSteps() }
        }
        shownDensity = resources.configuration.densityDpi
        shownFont = resources.configuration.fontScale
        addDrawer(frame)
        setContentView(frame)
        frame.setOnApplyWindowInsetsListener { view, insets ->
            view.post { layCorner() }
            insets
        }
        hideBars()
        surface.holder.addCallback(this)
        // The buttons once given in "Shortcut buttons" are the controller screen's shortcuts now.
        ActionKeys.migrate(this)
        // The services this device's home server names (Explain's), where none is known yet.
        if (!Explain.offered(this)) thread(name = "Services") { runCatching { Services.ask(applicationContext) } }
        ReaderGlue.lowerKeys = { context -> lowerKeys(context) }
        ReaderGlue.lowerCorner = { context -> lowerCorner(context) }
        // A touch on the second display took the controller there (to Android's launcher under
        // the keys): the game's task to the front again, a moment after, so its display has them.
        // Asked as the finger lands and again as it lifts, so that the controller works through a
        // long stroke on the trackpad too.
        fun keysElsewhere() = !leaving && resumedNow && !hasWindowFocus() && !ReaderGlue.screenBelow && !ReaderGlue.controllerCarried
        // Newer Androids give the focus straight back to that display: the reader's window there passes the keys on.
        val carryKeys = Runnable { if (keysElsewhere()) ReaderGlue.controllerCarried = true }
        val takeKeys = Runnable {
            if (keysElsewhere()) {
                runCatching { getSystemService(android.app.ActivityManager::class.java).moveTaskToFront(taskId, 0) }
                window.decorView.removeCallbacks(carryKeys)
                window.decorView.postDelayed(carryKeys, KEYS_CARRIED_AFTER_MS)
            }
        }
        ReaderGlue.refocus = {
            window.decorView.removeCallbacks(takeKeys)
            window.decorView.postDelayed(takeKeys, 250)
        }
        takeKeysSoon = { for (ms in KEYS_AFTER_MS) window.decorView.postDelayed(takeKeys, ms) }
        ReaderGlue.onBelow = { open ->
            // The game stays in front on its display: applyPause holds it still meanwhile.
            if (open && menuReturn != null) menuReturnLeft = true
            applyPause()
            if (!open && !leaving) {
                reopenMenu()
                takeKeysSoon()
            }
        }
        ReaderGlue.attach(this, surface)
        ReaderGlue.setCurtain(shownTitle(key), getString(R.string.game_loading))
        ReaderGlue.setAppControls { x, y ->
            (menuButton.visibility == android.view.View.VISIBLE &&
                x >= menuButton.left - 8 * density && x <= menuButton.right + 8 * density &&
                y >= menuButton.top - 8 * density && y <= menuButton.bottom + 8 * density) ||
                (guide?.shown == true && guide!!.view.let { x >= it.left && x <= it.right && y >= it.top && y <= it.bottom }) ||
                within(drawerHandle, x, y, 10 * density) || within(drawer, x, y, 0f)
        }
        ocr = io.github.sommepo.furoshiki.ocr.OcrSource(this, io.github.sommepo.furoshiki.ocr.SurfaceFrames(surface) { ReaderGlue.lowerSurface }, gameId) { resumedNow && !inMenu && !leaving && started }
        ocr?.onNoEngine = { askForEngine() }
        ocr?.onTextWithoutArea = { askWhereText() }
        ReaderSession.ocrActive = ocr != null
        io.github.sommepo.furoshiki.reader.cursor.ReadMode.onMenuChord = { showMenu() }
        io.github.sommepo.furoshiki.reader.cursor.ReadMode.leftStickIsKeys = { stickMapped() }
        io.github.sommepo.furoshiki.reader.cursor.ReadMode.onGuideChord = { shoulder ->
            if (guide?.takesChord(shoulder) == true) {
                if (shoulder == 1) guide?.toggle() else guide?.done()
                true
            } else false
        }
        ReaderGlue.stoppedByItself = {
            if (!leaving) fail(GameNative.lastError()?.removePrefix("core: ")?.let { getString(R.string.game_stopped, it) } ?: getString(R.string.game_ended))
        }
        thread(name = "GameStart") {
            val error = prepare(key)
            runOnUiThread {
                if (isFinishing || isDestroyed || leaving) return@runOnUiThread
                if (error != null) {
                    fail(error)
                } else {
                    coreReady = true
                    startWhenReady()
                }
            }
        }
    }

    /** The game's name as the shelf has it, else its title record's, else its file's. */
    private fun shownTitle(console: String): String =
        HomeScreen.titleOf(this, shelfPath, console, "")
            .ifEmpty { Covers.titleIn(this, gameId) }
            .ifEmpty { HomeScreen.fileTitle(shelfPath) }

    /** The core's files in place and the core started: off the main thread. */
    private fun prepare(key: String): String? {
        val file = Places.coreFor(key, path) ?: return getString(R.string.game_no_emulator)
        val corePath = Places.corePath(this, file)
        if (!File(corePath).isFile) return getString(R.string.game_no_core)
        val system = Places.system(this, key)
        // The page asks before it starts a game (HomeActivity.startGame); this is for a start that
        // did not come through it. Said in a box that stays, with the folder and the kind of file.
        Bios.problem(this, key)?.let { problem ->
            needsBios = true
            return problem
        }
        // A chosen save folder that is gone or cannot be written to: the game would show no saves
        // and keep none. Said in the same box.
        if (!Places.savesUsable(this, key)) {
            needsBios = true
            return getString(R.string.game_save_folder_unusable, Bios.shown(Places.chosenSaves(this, key).orEmpty()))
        }
        if (key == "psp") Places.repairPsp(Places.console(this, key, "saves"))
        // A core's own files. The Dreamcast has none: Flycast plays without a BIOS, on its stand-in.
        CoreAssets.forConsole(this, key)
        // This game's add-ons (Games/Addons): their scripts and settings, before the game's script is read.
        runCatching {
            val found = Addons.find(Places.gameFolders(this))
            if (found.isNotEmpty() && gameId.isNotEmpty()) {
                val scripts = File(getExternalFilesDir(null), io.github.sommepo.furoshiki.reader.ReaderNative.PROFILE_USER_DIR)
                val used = Addons(File(filesDir, "addons.json"), scripts, Places.playSettings(this)).apply(found, key, gameId)
                if (used.isNotEmpty()) Log.i("Furoshiki", "add-ons: " + used.joinToString())
            }
        }.onFailure { Log.w("Furoshiki", "add-ons: ${it.message}") }
        // An installed core (Settings › Cores) is marked while it starts: a crash leaves the mark,
        // and its page then offers to roll it back.
        val cores = CoreStore.folder(this)
        val installed = corePath.startsWith(cores.path + "/")
        val id = file.removePrefix("libreader_core_").removeSuffix(".so")
        if (installed) CoreStore.markLoading(cores, id, true)
        // Format core initialization errors for display.
        val failed = GameNative.open(
            corePath, Places.console(this, key, "data"), Places.console(this, key, "saves"),
            Places.console(this, key, "states"), system
        )
        if (installed) CoreStore.markLoading(cores, id, false)
        if (key == "psp") Places.takePspRepair()?.let { said ->
            runOnUiThread { if (!isDestroyed) Toast.makeText(this, said, Toast.LENGTH_LONG).show() }
        }
        return failed?.let { getString(R.string.game_start_failed, it.removePrefix("core: ")) }
    }

    private fun startWhenReady() {
        if (started || !coreReady || !surfaceReady) return
        started = true
        if (resumedNow && !inMenu) playsSince = android.os.SystemClock.uptimeMillis()
        sendSurface()
        val settings = Places.playSettings(this)
            .valuesFor(Console.KEY, gameId, Places.coreSettings(this, Console.KEY))
        for ((key, value) in settings) GameNative.applySetting(key, value)
        Miner.place = Places.ankiPlace(this, Console.KEY, gameId)
        // What is text and so on no page: this game's codes and patches, the achievements' login.
        Places.playSettings(this).let { kept ->
            for (key in listOf("cheats.codes", "cheats.patches")) {
                kept.raw(key, Console.KEY, gameId).takeIf { it.isNotEmpty() }?.let { GameNative.applySetting(key, it) }
            }
            for (key in listOf("achievements.user", "achievements.token", "achievements.hardcore")) {
                kept.raw(key).takeIf { it.isNotEmpty() }?.let { GameNative.applySetting(key, it) }
            }
        }
        if (Console.TWO_SCREENS) chooseScreens(settings.map { it.first })
        if (GpuDrivers.takes(this, Console.KEY)) GpuDrivers.start(this, Console.KEY, gameId)
        adoptOldStates()
        GameNative.load(path)?.let { fail(getString(R.string.game_start_failed, it.removePrefix("core: "))) } ?: run {
            // The game's other discs, for the menu's "Change disc".
            for (other in discPaths.drop(1)) GameNative.addDisc(other)
            ocr?.start()
            // The state chosen for the first start is not loaded again: the place kept since then is newer.
            val chosen = if (madeAgain) 0 else intent.getIntExtra(EXTRA_STATE, 0)
            if (chosen > 0) {
                resumeUndecided = true
                loadChosenState(chosen, 0)
            } else loadResume()
        }
    }

    // ---- Resume reading: the game goes on where it was quit ----

    /** Not for the Switch (Eden has no savestates) nor a core that says it has no slots. */
    private fun resumes(): Boolean = started && hasStates()

    /**
     * The core can put a game back from a savestate: not Eden's, and not a PC game engine's
     * (System 4, BGI), whose states do not put the game back.
     */
    private fun hasStates(): Boolean =
        Console.KEY != "switch" && !Places.isPcEngine(Console.KEY) && GameNative.stateSlots() > 0

    /** What was noted as the game was quit: its file, and the newest time of the game's saves. */
    private fun resumeNote(): File = ResumeNotes.file(this, Console.KEY, gameId, path)

    /** Where the core says this game keeps its own saves (GameNative.saveSpots); empty when it names none. */
    private fun saveSpots(): String = runCatching { GameNative.saveSpots(runningId()) }.getOrDefault("")

    /** The ID of what runs: of a game on several discs, that of the disc that is in. */
    private fun runningId(): String =
        if (discPaths.size > 1) io.github.sommepo.furoshiki.reader.ReaderNative.currentGameId.ifEmpty { gameId } else gameId

    /**
     * The newest time a save of this game was written: a save newer than the state forbids the
     * state. Another game's save changes nothing here where the core says which saves are this
     * game's; with a core that does not, it is the newest of the console's.
     */
    private fun newestSave(spots: String = saveSpots()): Long = ResumeNotes.newestSave(this, Console.KEY, spots)

    /**
     * States written before their names had the game's ID are named after the game's file alone.
     * They are this game's only when no other game of the console has a file of that name: then
     * they are renamed, before the core looks for them.
     */
    private fun adoptOldStates() {
        runCatching {
            val id = gameId.ifEmpty { GameNative.identify(path)?.getOrNull(0).orEmpty() }
            if (id.isEmpty()) return
            val name = File(path).name
            val listed = runCatching { JSONArray(Places.gamesFile(this, Console.KEY).readText()) }.getOrDefault(JSONArray())
            for (i in 0 until listed.length()) {
                val other = listed.optJSONObject(i)?.optString("path").orEmpty()
                if (other.isNotEmpty() && other != path && File(other).name == name) return
            }
            val renamed = GameNative.adoptStates(Places.console(this, Console.KEY, "states"), name, id)
            if (renamed > 0) Log.i("Furoshiki", "states: $renamed of $name renamed to carry its ID $id")
        }.onFailure { Log.w("Furoshiki", "states: ${it.message}") }
    }

    /** The serial of the core's last answer about a state in [slot] ([what] 0 saved, 1 loaded), 0 with none. */
    private fun stateSerial(what: Int, slot: Int): Long =
        runCatching { GameNative.stateReply(what, slot)?.substringBefore('\n')?.toLongOrNull() }.getOrNull() ?: 0L

    /**
     * The core's answer about a state asked for after [before] (stateSerial then): true or false
     * with its reason, or null when it has not answered yet.
     */
    private fun stateAnswer(what: Int, slot: Int, before: Long): Pair<Boolean, String>? {
        val parts = runCatching { GameNative.stateReply(what, slot) }.getOrNull()?.split('\n', limit = 3) ?: return null
        if ((parts.getOrNull(0)?.toLongOrNull() ?: 0L) == before) return null
        return (parts.getOrNull(1) == "0") to parts.getOrNull(2).orEmpty()
    }

    /** Whether the core says how a save or a load went (READER_CORE_HAS_STATES). */
    private fun statesAnswered(): Boolean = started && (GameNative.features() and 16) != 0

    /**
     * A slot saved or loaded from the menu, and the player told how it really went: the core's
     * own answer where it gives one, waited for off the main thread.
     */
    private fun askState(save: Boolean, slot: Int) {
        val what = if (save) 0 else 1
        val before = stateSerial(what, slot)
        val asked = if (save) GameNative.saveState(slot) else GameNative.loadState(slot)
        val failed = if (save) "Couldn't save to slot $slot" else "Couldn't load slot $slot"
        val done = if (save) "Saved to slot $slot" else "Loaded slot $slot"
        if (!asked) {
            Toast.makeText(this, failed, Toast.LENGTH_SHORT).show()
            return
        }
        if (!statesAnswered()) {
            Toast.makeText(this, done, Toast.LENGTH_SHORT).show()
            return
        }
        statesAsked.incrementAndGet()
        thread(name = "StateAnswer") {
            val until = android.os.SystemClock.uptimeMillis() + STATE_ANSWER_AT_MOST_MS
            var answer: Pair<Boolean, String>? = null
            while (answer == null && android.os.SystemClock.uptimeMillis() < until && !leaving) {
                Thread.sleep(50)
                answer = stateAnswer(what, slot, before)
            }
            statesAsked.decrementAndGet()
            val said = when {
                answer == null -> if (save) "Slot $slot may not be saved: timed out" else "Slot $slot may not be loaded: timed out"
                answer.first -> done
                answer.second.isEmpty() -> failed
                else -> "$failed: ${answer.second}"
            }
            Log.i("Furoshiki", "saves: $said")
            runOnUiThread { if (!leaving && !isFinishing && !isDestroyed) Toast.makeText(this, said, Toast.LENGTH_SHORT).show() }
        }
    }

    /**
     * The state written as the game is quit, waited for (the core writes it on its own thread, and
     * only while the game runs: it is let run for that long). On the thread that ends the game.
     * With [still] the game is out of sight and stays paused: every core with savestates here also
     * writes one then. A state that fails leaves the one before in its place: each core writes a
     * file of its own first and moves it there once it is whole.
     */
    private fun saveResume(atMostMs: Long = RESUME_SAVE_AT_MOST_MS, still: Boolean = false): Boolean = synchronized(resumeLock) {
        saveResumeNow(atMostMs, still)
    }

    /** One at a time: the game may be quit while its place is still being saved for having been left. */
    private val resumeLock = Any()

    private fun saveResumeNow(atMostMs: Long, still: Boolean): Boolean {
        resumeWhy = ""
        if (!resumes() || resumeDropped) return false
        val before = GameNative.stateSaved(RESUME_SLOT)
        val serial = stateSerial(0, RESUME_SLOT)
        if (!still) GameNative.pause(false)
        if (!GameNative.saveState(RESUME_SLOT)) {
            if (!still) GameNative.pause(true)
            resumeWhy = "not supported right now"
            return false
        }
        val start = android.os.SystemClock.uptimeMillis()
        val until = start + atMostMs
        var written = false
        var answered = false
        while (!written && !answered && android.os.SystemClock.uptimeMillis() < until) {
            Thread.sleep(50)
            // The core's own answer where it gives one: a save that failed is known at once.
            val answer = stateAnswer(0, RESUME_SLOT, serial)
            if (answer != null) {
                answered = true
                written = answer.first
                resumeWhy = if (written) "" else answer.second.ifEmpty { "the state was not written" }
                break
            }
            val now = GameNative.stateSaved(RESUME_SLOT)
            // A core that does not tell when a state was written is given a fixed time.
            written = if (now < 0) android.os.SystemClock.uptimeMillis() > start + 1500 else now > 1 && now != before
        }
        if (!still) GameNative.pause(true)
        if (!written && !answered) resumeWhy = "timed out"
        Log.i("Furoshiki", "resume: the state was ${if (written) "saved" else "not saved ($resumeWhy)"}")
        return written
    }

    /** Why the last saveResume kept nothing. */
    @Volatile
    private var resumeWhy = ""

    /** The resume state is written already (quitKeepingPlace): leave only notes it. */
    @Volatile
    private var resumeKept = false
    private var savingToQuit = false

    /**
     * "Save and quit": the state is saved first, and the game is closed only once it is written.
     * When it is not, the game stays open and the player chooses to try again, quit without, or
     * go on playing. The state and note of the time before stay as they were.
     */
    private fun quitKeepingPlace() {
        if (leaving || savingToQuit) return
        savingToQuit = true
        thread(name = "ResumeSave") {
            val saved = runCatching { saveResume(RESUME_ASKED_AT_MOST_MS) }.getOrDefault(false)
            runOnUiThread {
                savingToQuit = false
                if (leaving || isFinishing || isDestroyed) return@runOnUiThread
                if (saved) {
                    resumeKept = true
                    leave()
                    return@runOnUiThread
                }
                val ask = ShelfMenu(menuContext).title("Couldn't save the state")
                ask.message(if (resumeWhy.isEmpty()) "The game is still running." else "The game is still running ($resumeWhy).")
                ask.row("Try again") { quitKeepingPlace() }
                    .row(getString(R.string.game_quit_no_save)) {
                        resumeDropped = true
                        resumeNote().delete()
                        leave()
                    }
                    .row(getString(android.R.string.cancel)) {}
                    .overGame(at = 0)
            }
        }
    }

    // ---- Left without being quit ----

    /** The place kept from before was taken, or has been replaced by one of this time's. */
    @Volatile
    private var placeIsOurs = false

    /** The place kept from before is being looked for, asked about or loaded. */
    @Volatile
    private var resumeUndecided = false

    /** The note of a place that was asked about and not answered before the game went out of sight. */
    private var askAgain: JSONObject? = null

    /** Slots being saved or loaded that the player asked for (askState). */
    private val statesAsked = java.util.concurrent.atomic.AtomicInteger()

    /** How long the game has run, and since when it runs now (0: it stands still). */
    private var playedMs = 0L
    private var playsSince = 0L

    /** Counts the times the game went out of sight and came back: a save that belongs to an earlier one is not begun. */
    @Volatile
    private var leftCount = 0

    /** Home, another app in front, the screen off: Android may end the game from here on, so its place is saved. */
    private fun keepPlaceSoon() {
        if (leaving || !resumes()) return
        val count = ++leftCount
        window.decorView.postDelayed({ keepPlace(count, 0) }, LEFT_SAVE_AFTER_MS)
    }

    private fun keepPlace(count: Int, tries: Int) {
        if (count != leftCount || isFinishing || isDestroyed || !resumes()) return
        val decided = ResumeNotes.left(
            away = !resumedNow && !ReaderGlue.behindOwnScreen && !menuReturnLeft,
            ending = leaving || savingToQuit || resumeDropped,
            undecided = resumeUndecided,
            busy = statesAsked.get() > 0,
            // A core may not tell when a state was written: then the note says that there is one.
            older = !placeIsOurs && (GameNative.stateSaved(RESUME_SLOT) > 0 || resumeNote().isFile),
            playedMs = playedMs,
        )
        if (decided == ResumeNotes.Left.WAIT && tries < LEFT_SAVE_TRIES) {
            window.decorView.postDelayed({ keepPlace(count, tries + 1) }, 1000)
        }
        if (decided != ResumeNotes.Left.SAVE) return
        thread(name = "ResumeLeft") {
            runCatching {
                val spots = saveSpots()
                val before = newestSave(spots)
                val id = runningId()
                if (count != leftCount || !saveResume(still = true)) return@runCatching
                placeIsOurs = true
                // A core that writes a save down only as the game is paused has done so by then.
                Thread.sleep(LEFT_SAVES_WRITTEN_MS)
                val after = newestSave(spots)
                synchronized(resumeLock) {
                    // Quit meanwhile: that wrote its own note, or took it away.
                    if (!leaving && !resumeDropped) noteResume(spots, id, ResumeNotes.savesAsLeft(before, after, still = count == leftCount && !resumedNow))
                    if (resumeDropped) resumeNote().delete()
                }
            }.onFailure { Log.w("Furoshiki", "resume: ${it.message}") }
        }
    }

    /**
     * After the core has stopped and written its saves, or as the game is left ([keepPlace]);
     * [spots] as the core gave them while it ran, [saves] the newest time of what they name.
     */
    private fun noteResume(spots: String, id: String, saves: Long = newestSave(spots)) {
        runCatching {
            resumeNote().replaceText(ResumeNotes.text(discIn ?: path, System.currentTimeMillis(), saves, spots, id))
        }.onFailure { Log.w("Furoshiki", "resume: ${it.message}") }
    }

    /** Shortly after the game has started: its state of the last quit, when nothing forbids it. */
    private fun loadResume() {
        if (!resumes()) return
        val note = runCatching { JSONObject(resumeNote().readText()) }.getOrNull() ?: return
        // The one rule (ResumeNotes.decide); whether the state is there is looked at next
        // (offerResume), as a core may find it only once the game has booted.
        val spots = saveSpots()
        val decided = ResumeNotes.decide(
            true, note.optString("path"), note.optLong("saves_ms"), path, true, newestSave(spots),
            note.optLong("saved_ms"), ResumeNotes.measured(note, spots),
        )
        if (decided != ResumeNotes.Resume.OFFER) {
            Log.i("Furoshiki", "resume: not offered, ${if (note.optString("path") != path) "the note is another file's" else "the saves changed since"}")
            return
        }
        resumeUndecided = true
        offerResume(note, 0)
    }

    /**
     * Asks whether to take the state, once the core finds it. A core may name a game's states by
     * what it reads from the game once that has booted (the PS2's: its serial and checksum), so
     * "no state" is asked again for a while before it is believed.
     */
    private fun offerResume(note: JSONObject, tries: Int) {
        if (leaving || !started || isFinishing || isDestroyed) return
        if (GameNative.stateSaved(RESUME_SLOT) == 0L) {
            if (tries < RESUME_FIND_TRIES) {
                window.decorView.postDelayed({ offerResume(note, tries + 1) }, RESUME_FIND_EVERY_MS)
            } else {
                Log.i("Furoshiki", "resume: not loaded, no state")
                resumeUndecided = false
            }
            return
        }
        val saved = note.optLong("saved_ms")
        window.decorView.postDelayed({
            if (leaving || !started || isFinishing || isDestroyed) return@postDelayed
            // One menu at a time: asked once the open one is shut.
            if (inMenu || savingToQuit) {
                window.decorView.postDelayed({ offerResume(note, tries) }, RESUME_FIND_EVERY_MS)
                return@postDelayed
            }
            // Prompt before loading the resume state; if declined, keep it until the next exit.
            val ask = menu(R.string.game_resume_ask)
            if (saved > 0) {
                // In the device's language: the process's default locale is Japanese (FuroshikiApp),
                // and DateUtils follows that one.
                val at = java.util.Date(saved)
                val day = java.text.DateFormat.getDateInstance(java.text.DateFormat.MEDIUM,
                    java.util.Locale.getDefault(java.util.Locale.Category.FORMAT)).format(at)
                val time = android.text.format.DateFormat.getTimeFormat(this).format(at)
                ask.message(getString(R.string.game_resume_saved, "$day, $time"))
            }
            ask.row(getString(R.string.game_resume_yes)) { takeResume() }
                .row(getString(R.string.game_menu_start_over)) { Log.i("Furoshiki", "resume: the saved state was not taken") }
                .overGame(at = 0) { picked ->
                    // Shut without an answer as the game went out of sight (the second display's
                    // window goes with it): asked again when the game is back.
                    if (!picked && !resumedNow) askAgain = note else resumeUndecided = false
                }
        }, RESUME_LOAD_AFTER_MS)
    }

    /**
     * A state chosen on the Saves screen (SavesActivity): loaded once the core finds it, as the
     * resume state is (offerResume), without asking.
     */
    private fun loadChosenState(slot: Int, tries: Int) {
        if (leaving || !started || isFinishing || isDestroyed) return
        if (GameNative.stateSaved(slot) == 0L) {
            if (tries < RESUME_FIND_TRIES) {
                window.decorView.postDelayed({ loadChosenState(slot, tries + 1) }, RESUME_FIND_EVERY_MS)
            } else {
                resumeUndecided = false
                Log.i("Furoshiki", "saves: state $slot not found")
                Toast.makeText(this, if (slot == RESUME_SLOT) "Couldn't load the resume state" else "Couldn't load slot $slot", Toast.LENGTH_SHORT).show()
            }
            return
        }
        // The file the Saves screen listed must be the one the core has in that slot for the game
        // that is running: another revision of the game (a PS2 disc's other checksum) or another
        // game of the same file name has its own, and loading it here could hang the game.
        val listed = intent.getLongExtra(EXTRA_STATE_SAVED, 0L)
        val here = GameNative.stateSaved(slot)
        if (listed > 0 && here > 1 && kotlin.math.abs(here - listed) > 2000) {
            resumeUndecided = false
            Log.i("Furoshiki", "saves: state $slot is not this game's slot (listed $listed, the core's $here)")
            Toast.makeText(this, "Couldn't load that state: it belongs to a different game revision", Toast.LENGTH_LONG).show()
            return
        }
        window.decorView.postDelayed({
            if (leaving || !started || isFinishing || isDestroyed) return@postDelayed
            if (slot == RESUME_SLOT) resumeNote().delete()
            resumeUndecided = false
            if (slot == RESUME_SLOT) loadResumeState() else askState(false, slot)
        }, RESUME_LOAD_AFTER_MS)
    }

    private fun takeResume() {
        if (leaving || !started) return
        // The note goes before the state is asked for: a state that stops the core is then
        // not asked for again at the next start. The next quit writes a new one.
        resumeNote().delete()
        loadResumeState()
    }

    /**
     * Asks the core for the resume state and says how it went: "Resumed" only once the core has
     * loaded it, where the core answers; a core that does not is taken at its word.
     */
    private fun loadResumeState() {
        val before = stateSerial(1, RESUME_SLOT)
        val asked = GameNative.loadState(RESUME_SLOT)
        Log.i("Furoshiki", "resume: the state was ${if (asked) "asked for" else "refused"}")
        resumeUndecided = asked
        if (!asked) {
            Toast.makeText(this, "Couldn't load the resume state", Toast.LENGTH_SHORT).show()
            return
        }
        if (!statesAnswered()) {
            placeIsOurs = true
            resumeUndecided = false
            Toast.makeText(this, R.string.game_resumed, Toast.LENGTH_SHORT).show()
            return
        }
        thread(name = "ResumeAnswer") {
            val until = android.os.SystemClock.uptimeMillis() + STATE_ANSWER_AT_MOST_MS
            var answer: Pair<Boolean, String>? = null
            while (answer == null && android.os.SystemClock.uptimeMillis() < until && !leaving) {
                Thread.sleep(50)
                answer = stateAnswer(1, RESUME_SLOT, before)
            }
            placeIsOurs = answer?.first == true
            resumeUndecided = false
            Log.i("Furoshiki", "resume: the state was ${when { answer == null -> "not answered for"; answer.first -> "loaded"; else -> "not loaded: ${answer.second}" }}")
            runOnUiThread {
                if (leaving || isFinishing || isDestroyed) return@runOnUiThread
                when {
                    answer == null -> Toast.makeText(this, "The resume state may not be loaded: timed out", Toast.LENGTH_SHORT).show()
                    answer.first -> Toast.makeText(this, R.string.game_resumed, Toast.LENGTH_SHORT).show()
                    else -> Toast.makeText(this, "Couldn't load the resume state" + if (answer.second.isEmpty()) "" else ": ${answer.second}", Toast.LENGTH_LONG).show()
                }
            }
        }
    }

    /** The menu's row: the note and so the state are let go, and the game is started anew. */
    private fun startOver() {
        resumeDropped = true
        resumeNote().delete()
        HomeScreen.setNext(this, shelfPath, Console.KEY, gameId)
        leave()
    }

    @Volatile
    private var resumeDropped = false

    /** The game's discs: the one started first, then the others in their order (ScanService.discsOf). */
    private var discPaths: List<String> = emptyList()

    /** The disc in the drive as it was last looked at ([keepDisc]); null for a game on one disc. */
    @Volatile
    private var discIn: String? = null

    /** The disc in now, kept for the next time the game starts. */
    private fun keepDisc() {
        // A PC-98 always starts from the first floppy disk; the others go in its second drive.
        if (!started || discPaths.size < 2 || Console.KEY == "pc98") return
        val now = GameNative.discCurrent()
        val disc = discPaths.getOrNull(now) ?: return
        discIn = disc
        ResumeNotes.keepDisc(this, disc)
    }

    /**
     * Configures default 3DS screen layout: stacked (`top_bottom`) for portrait or dual-display
     * setups (where each display shows one screen), and `large_screen` on a single wide display.
     * Resolution stays at 1× unless overridden in settings to avoid audio stutter.
     */
    private fun chooseScreens(set: List<String>) {
        val twoDisplays = ReaderSettings(this).secondScreen && ReaderSettings.hasSecondDisplay(this)
        val wide = surface.width > surface.height
        // Dual-display mode requires stacked screens; on a single display, respect any explicit setting.
        if (twoDisplays || "3ds.layout" !in set) {
            GameNative.applySetting("3ds.layout", if (wide && !twoDisplays) "large_screen" else "top_bottom")
        }
    }

    private fun sendSurface() {
        val holder = surface.holder
        GameNative.setSurface(holder.surface, surface.width, surface.height, resources.displayMetrics.density)
    }

    /** Set by [prepare] when the console's BIOS is missing: [fail] then says so until it is dismissed. */
    @Volatile
    private var needsBios = false

    private fun fail(message: String) {
        Log.e("Furoshiki", message)
        if (needsBios && !isFinishing && !isDestroyed) {
            needsBios = false
            // What to put where is more than a toast's few seconds can be read in.
            val shown = runCatching {
                dialog().setMessage(message)
                    .setPositiveButton(android.R.string.ok) { _, _ -> leave() }
                    .setOnCancelListener { leave() }
                    .show()
            }
            if (shown.isSuccess) return
        }
        Toast.makeText(this, getString(R.string.game_failed, message), Toast.LENGTH_LONG).show()
        leave()
    }

    override fun surfaceCreated(holder: SurfaceHolder) = Unit

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        surfaceReady = true
        if (coreReady) sendSurface()
        startWhenReady()
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        surfaceReady = false
        if (coreReady) GameNative.setSurface(null, 0, 0, 1f)
    }

    override fun onResume() {
        super.onResume()
        resumedNow = true
        leftCount++
        AudioFocus.take(this, game = true)
        hideBars()
        DisplayMove.toFirst(this, still = { !leaving })
        ReaderGlue.onResume()
        // Started or come back to by a touch on the second display: the keys are still that display's.
        if (ReaderSettings.hasSecondDisplay(this)) takeKeysSoon()
        // The page may have given the game another deck or tags meanwhile.
        if (started) Miner.place = Places.ankiPlace(this, Console.KEY, gameId)
        // The buttons read again: the page may have changed them while the game stood behind it.
        nintendoFace = FaceButtons.nintendo(this)
        FaceButtons.forgetHandSwap(this)
        FaceButtons.install(this)
        keySettings = ReaderSettings(this)
        chordList = null
        loadPad()
        steam.start()
        if (started) {
            ReaderSession.onSettingsChanged()
            // The CRT filter, changed on its page while the game stood behind it.
            io.github.sommepo.furoshiki.reader.ui.CrtSettings.load(this)
            PopupLayers.load(this, CrtLayers.console, CrtLayers.game)
        }
        ocr?.reload()
        // The menu's button with the on-screen buttons, as they are set now.
        showMenuButton(ReaderGlue.wantsTouchButtons())
        // Back from a screen a Game menu row opened: the menu again, the game held still under it.
        reopenMenu()
        applyPause()
        askAgain?.let {
            askAgain = null
            offerResume(it, 0)
        }
        putDrawerAway(false)
        // Settings' Toolbar switch, changed while the game was behind them.
        val toolbar = LowerKeys.wanted(this)
        if (!ReaderSettings.hasSecondDisplay(this) && toolbar != (drawer != null)) setToolbarShown(toolbar)
        // So the text panel's edge: the toolbar keeps to the other one.
        else if (drawer != null && drawerAtFoot != (ReaderSettings(this).panelPosition == ReaderSettings.POSITION_TOP)) rebuildDrawer()
    }

    override fun onPause() {
        resumedNow = false
        // A screen over the game (the backlog is see-through round its panel): the keys under it go.
        putDrawerAway(true)
        noteMenuLeft()
        AudioFocus.give(this)
        ReaderGlue.onPause()
        applyPause()
        releasePad()
        steamInput.releaseAll()
        steam.stop()
        // A combo held as the game went behind another screen: its release will not come here.
        downKeys.clear()
        triggersPast.clear()
        chordKept.clear()
        chordWaiting.clear()
        readerWaiting.clear()
        pcFaceClick.release()
        stickHeld = emptySet()
        stickAtReader.clear()
        if (pointerChord != null) {
            pointerChord = null
            io.github.sommepo.furoshiki.reader.cursor.HoverCursor.onHotkey(false)
        }
        keepDisc()
        // Cards made in the game go to the Anki app, which syncs only when opened: asked to now, as
        // the game is left (never while it plays: the sync request would pause it a moment).
        io.github.sommepo.furoshiki.reader.anki.AnkiDroidClient.requestSyncIfUnsynced(this)
        super.onPause()
    }

    override fun onStop() {
        keepPlaceSoon()
        super.onStop()
    }

    /** The game stands still behind a menu, while the app is not in front, and while it is held for reading. */
    private fun applyPause() {
        val behind = inMenu || ReaderGlue.screenBelow
        if (!resumedNow || behind) pcFaceClick.release()
        val stands = !resumedNow || behind || held
        if (coreReady) GameNative.pause(stands)
        val now = android.os.SystemClock.uptimeMillis()
        if (playsSince > 0) playedMs += now - playsSince
        playsSince = if (stands || !started) 0L else now
        // Keep the secondary display active while paused behind the in-game menu.
        ReaderGlue.held = held || behind
        ReaderGlue.menuOpen = behind
    }

    /** Held still by the second display's key, with the reader going on: for looking words up at leisure. */
    private var held = false

    /** The Steam Controller, read by Furoshiki itself (steam/): its right pad is the pointer here. */
    private val steamInput by lazy { io.github.sommepo.furoshiki.steam.SteamInput(this, inGame = true) { runAction(it) } }
    private val steam by lazy {
        io.github.sommepo.furoshiki.steam.SteamUsb(this, steamInput) {
            // Base sweep spans roughly two-thirds of the game screen width, scaled by trackpad speed
            // from Settings › Controls.
            io.github.sommepo.furoshiki.steam.SteamSettings.tuning(
                this,
                io.github.sommepo.furoshiki.steam.SteamPad.Tuning(
                    swipePixels = maxOf(600.0, io.github.sommepo.furoshiki.reader.cursor.HoverCursor.width * 0.66)
                ),
            )
        }
    }

    /**
     * The keys along the foot of the second display (LowerKeys): what a computer's controller has
     * on its back buttons. Null when they are switched off (the game's menu).
     */
    private fun lowerKeys(context: android.content.Context): android.view.View? {
        if (!LowerKeys.wanted(this)) return null
        return LowerKeys.view(context, keyList(below = true))
    }

    /**
     * Overlay controls for the secondary display on dual-screen consoles (DS, 3DS). Because the
     * lower game screen fills the display, the toolbar stays hidden behind a top-right corner
     * icon and expands along the top edge when tapped, leaving all other taps for the game.
     */
    private fun lowerCorner(context: android.content.Context): android.view.View {
        val density = context.resources.displayMetrics.density
        val layer = FrameLayout(context)
        val icon = android.widget.ImageView(context).apply {
            setImageResource(R.drawable.ic_reader_open_book)
            imageTintList = android.content.res.ColorStateList.valueOf(cornerInk(false))
            val pad = (9 * density).toInt()
            setPadding(pad, pad, pad, pad)
            alpha = .6f
            background = cornerRound(false)
            contentDescription = getString(R.string.drawer_show)
        }
        lateinit var keys: android.view.View
        var lineIconShown: android.view.View? = null
        fun show(open: Boolean) {
            val away = -(keys.height.takeIf { it > 0 }?.toFloat() ?: (60 * density))
            if (open) Motion.slideIn(keys, away, fade = false)
            else Motion.slideOut(keys, away, fade = false) { keys.visibility = android.view.View.GONE }
            icon.visibility = if (open) android.view.View.GONE else android.view.View.VISIBLE
            lineIconShown?.visibility = icon.visibility
        }
        keys = LowerKeys.view(context, keyList(below = true) + LowerKeys.Key(getString(R.string.drawer_hide)) { show(false) })
        keys.visibility = android.view.View.GONE
        icon.setOnClickListener { show(true) }
        // Place the toolbar and corner icon along the top edge so they do not cover the reader line at the bottom.
        layer.addView(keys, FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.WRAP_CONTENT, android.view.Gravity.TOP))
        val side = (36 * density).toInt()
        layer.addView(icon, FrameLayout.LayoutParams(side, side, android.view.Gravity.TOP or android.view.Gravity.END).apply {
            val margin = (4 * density).toInt()
            setMargins(margin, margin, margin, margin)
        })
        // Separate top-left corner icon on dual-screen consoles to toggle the reader line overlay on the lower screen.
        val settings = ReaderSettings(this)
        val lineIcon = android.widget.TextView(context).apply {
            text = "文"
            textSize = 15f
            gravity = android.view.Gravity.CENTER
            contentDescription = getString(R.string.lower_key_line)
        }
        fun paintLine() {
            val on = settings.panelEnabled && !settings.panelAutoHide
            lineIcon.alpha = if (on) .95f else .6f
            lineIcon.setTextColor(cornerInk(on))
            lineIcon.background = cornerRound(on)
        }
        paintLine()
        lineIcon.setOnClickListener {
            togglePinnedPanel(settings)
            paintLine()
        }
        lineIconShown = lineIcon
        layer.addView(lineIcon, FrameLayout.LayoutParams(side, side, android.view.Gravity.TOP or android.view.Gravity.START).apply {
            val margin = (4 * density).toInt()
            setMargins(margin, margin, margin, margin)
        })
        return layer
    }

    /** An icon over a corner of the game, in the theme's colours: filled with its ink while [on]. */
    private fun cornerInk(on: Boolean): Int = ShelfLook.of(this).let { if (on) it.ground else it.ink }

    private fun cornerRound(on: Boolean) = android.graphics.drawable.GradientDrawable().apply {
        val look = ShelfLook.of(this@GameActivity)
        shape = android.graphics.drawable.GradientDrawable.OVAL
        setColor(if (on) look.ink else (look.ground and 0x00FFFFFF) or (0xC0 shl 24))
    }

    /**
     * The BACKLOG key: on dual-screen devices, toggles the live backlog directly on the bottom
     * screen as an alternative to the trackpad pointer and line options; on single-screen devices,
     * opens or closes the full-screen backlog activity.
     */
    private fun backlogKey() {
        if (ReaderGlue.hasSecondScreen) {
            ReaderGlue.setLowerBacklog(!ReaderGlue.lowerBacklogShown)
            return
        }
        val open = io.github.sommepo.furoshiki.reader.ui.ReaderBacklogActivity.current
        if (open == null) {
            ReaderSession.dispatch(ReaderSession.Command.BACKLOG)
        } else {
            open.finish()
        }
    }

    /**
     * Pins the text panel, or unpins it. The pin only matters while the panel is switched on, so
     * pinning a panel that is switched off switches it on as well; it would otherwise stay hidden.
     */
    private fun togglePinnedPanel(settings: ReaderSettings) {
        val pinned = settings.panelEnabled && !settings.panelAutoHide
        settings.preferences.edit().apply {
            if (!pinned) putBoolean(ReaderSettings.KEY_PANEL_ENABLED, true)
            putBoolean(ReaderSettings.KEY_PANEL_AUTO_HIDE, pinned)
        }.apply()
    }

    /** The line is shown: one switch on a second display of the reader's own, the panel's pin elsewhere. */
    private fun lineShown(settings: ReaderSettings): Boolean =
        if (lowerLineApplies()) settings.lowerLine else settings.panelEnabled && !settings.panelAutoHide

    private fun lowerLineApplies() = ReaderGlue.hasSecondScreen && !Console.TWO_SCREENS

    private fun lineKey(settings: ReaderSettings) {
        val covered = ReaderGlue.lowerBacklogShown
        // The backlog lies over the line: the key puts it away and shows the line.
        if (covered) ReaderGlue.setLowerBacklog(false)
        when {
            covered && lineShown(settings) -> Unit
            lowerLineApplies() -> settings.lowerLine = !settings.lowerLine
            else -> togglePinnedPanel(settings)
        }
    }

    /**
     * The keys, as the second display has them along its foot ([below]) and one display in its
     * drawer. What a key opens opens on the display it was pressed on.
     */
    private fun keyList(below: Boolean = false): List<LowerKeys.Key> {
        val settings = ReaderSettings(this)
        fun press(action: String) {
            if (!inMenu) menusBelow = below
            act(action)
        }
        // On a second display of the reader's own the handle over the line folds it, and the figures pause the stats.
        val free = below && !Console.TWO_SCREENS
        return listOfNotNull(
            LowerKeys.Key(getString(R.string.lower_key_pause), { held }, getString(R.string.lower_key_resume)) { press("pause") },
            LowerKeys.Key(getString(R.string.lower_key_line), { !ReaderGlue.lowerBacklogShown && lineShown(settings) }) { lineKey(settings) }.takeIf { !free },
            // Two displays: the live backlog on the lower one; one display: the backlog's screen.
            LowerKeys.Key(
                getString(R.string.lower_key_log),
                {
                    if (ReaderGlue.hasSecondScreen) ReaderGlue.lowerBacklogShown
                    else io.github.sommepo.furoshiki.reader.ui.ReaderBacklogActivity.current != null
                },
            ) { press("log") },
            LowerKeys.Key(getString(R.string.lower_key_stats), { settings.statsPaused }, getString(R.string.lower_key_stats_on)) { press("stats") }.takeIf { !free },
            LowerKeys.Key(getString(R.string.lower_key_read), shown = { ocr?.active == true }) { press("ocr_now") },
            LowerKeys.Key(getString(R.string.lower_key_area), shown = { ocrInUse() }) { press("ocr_setup") },
            LowerKeys.Key(getString(R.string.lower_key_explain)) { press("explain") }.takeIf { Explain.offered(this) },
            LowerKeys.Key(getString(R.string.lower_key_guide), { guide?.shown == true }) { press("guide") }.takeIf { guide?.offered() == true },
            LowerKeys.Key(getString(R.string.lower_key_menu), says = getString(R.string.game_menu_title)) { press("menu") },
        )
    }

    // ---- One display (a phone, a Fold, a tablet): the same keys in a drawer over the game ----

    private var drawerHandle: android.view.View? = null
    private var drawer: android.view.View? = null
    private var drawerFrame: FrameLayout? = null

    /** The drawer is along the foot of the game, not its top: where the text panel has the top. */
    private var drawerAtFoot = false

    /**
     * Where there is no second display the keys lie over the game's top edge, out of sight until
     * the small arrow in the corner is tapped; HIDE puts them away again. The top, as most games
     * have their text and choices at the foot, where the text panel is too; with the text panel
     * set to the top, the foot. Not built where the keys are switched off (the game's menu).
     */
    private fun addDrawer(frame: FrameLayout) {
        drawerFrame = frame
        val second = ReaderSettings.hasSecondDisplay(this)
        if (second || !LowerKeys.wanted(this)) return
        val density = resources.displayMetrics.density
        drawerAtFoot = ReaderSettings(this).panelPosition == ReaderSettings.POSITION_TOP
        val edge = if (drawerAtFoot) android.view.Gravity.BOTTOM else android.view.Gravity.TOP
        val handle = android.widget.ImageView(this).apply {
            setImageResource(R.drawable.ic_reader_down)
            imageTintList = android.content.res.ColorStateList.valueOf(cornerInk(false))
            rotation = if (drawerAtFoot) 180f else 0f
            contentDescription = getString(R.string.drawer_show)
            // The round mark is 36 across, and a finger has 44.
            val round = android.graphics.drawable.GradientDrawable().apply {
                shape = android.graphics.drawable.GradientDrawable.OVAL
                val look = ShelfLook.of(this@GameActivity)
                setColor((look.ground and 0x00FFFFFF) or (0xC0 shl 24))
                setStroke(density.toInt().coerceAtLeast(1), (look.ink and 0x00FFFFFF) or (0x66 shl 24))
            }
            background = android.graphics.drawable.InsetDrawable(round, (4 * density).toInt())
            val pad = (10 * density).toInt()
            setPadding(pad, pad, pad, pad)
        }
        val keys = LowerKeys.view(this, keyList() + LowerKeys.Key(getString(R.string.drawer_hide)) { showDrawer(false) })
        keys.visibility = android.view.View.GONE
        keys.addOnLayoutChangeListener { _, _, top, _, bottom, _, oldTop, _, oldBottom ->
            if (bottom - top != oldBottom - oldTop) keys.post { layCorner() }
        }
        handle.setOnClickListener { showDrawer(true) }
        frame.addView(keys, FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.WRAP_CONTENT, edge))
        val side = (HANDLE_DP * density).toInt()
        frame.addView(handle, FrameLayout.LayoutParams(side, side, edge or android.view.Gravity.END))
        drawer = keys
        drawerHandle = handle
        layCorner()
    }

    private fun removeDrawer() {
        drawer?.let { it.animate().cancel(); drawerFrame?.removeView(it) }
        drawerHandle?.let { drawerFrame?.removeView(it) }
        drawer = null
        drawerHandle = null
        drawerBefore = null
        layCorner()
    }

    /** The drawer made again, open or shut as it was: the words' size or the text panel's edge has changed. */
    private fun rebuildDrawer() {
        val frame = drawerFrame ?: return
        if (drawer == null) return
        val before = drawerBefore
        val open = (before?.first ?: drawer?.visibility) == android.view.View.VISIBLE
        removeDrawer()
        addDrawer(frame)
        if (open) showDrawer(true)
        if (before != null) putDrawerAway(true)
    }

    /**
     * The game's top right corner: the menu's button, the drawer's arrow to its left, the session
     * line to the left of both; all of them under the drawer while that is open, and clear of a
     * camera's hole where one is in the way.
     */
    private fun layCorner() {
        val density = resources.displayMetrics.density
        fun dp(value: Int) = (value * density).toInt()
        val menu = menuButton
        val menuShown = menu?.visibility == android.view.View.VISIBLE
        val hole = cutout(dp(64))
        fun place(view: android.view.View, top: Int, end: Int, bottom: Int = 0) {
            val at = view.layoutParams as? FrameLayout.LayoutParams ?: return
            if (at.topMargin == top && at.rightMargin == end && at.bottomMargin == bottom) return
            at.setMargins(0, top, end, bottom)
            view.layoutParams = at
        }
        menu?.let { place(it, hole.top + dp(10), hole.right + dp(10)) }
        val besideMenu = menuShown && !drawerAtFoot
        drawerHandle?.let {
            if (drawerAtFoot) place(it, 0, dp(4), dp(4))
            // Level with the menu's button, whose middle is 29 down.
            else place(it, hole.top + dp(if (besideMenu) 7 else 4), hole.right + dp(if (besideMenu) 50 else 4))
        }
        val keys = drawer
        val open = keys?.visibility == android.view.View.VISIBLE && !drawerAtFoot
        // Under the open drawer it would show through.
        menu?.alpha = if (open) 0f else 1f
        if (keys != null && !drawerAtFoot) {
            if (keys.paddingTop != hole.top || keys.paddingLeft != hole.left || keys.paddingRight != hole.right) {
                keys.setPadding(hole.left, hole.top, hole.right, keys.paddingBottom)
            }
        }
        guide?.view?.translationY = if (open) keys!!.height.toFloat() else 0f
        val handleAtTop = drawerHandle != null && !drawerAtFoot
        when {
            open -> ReaderGlue.clearCorner(0, keys!!.height)
            handleAtTop && menuShown -> ReaderGlue.clearCorner(hole.right + dp(50 + HANDLE_DP + 2), hole.top + dp(21))
            handleAtTop -> ReaderGlue.clearCorner(hole.right + dp(4 + HANDLE_DP + 2), hole.top + dp(18))
            menuShown -> ReaderGlue.clearCorner(hole.right + dp(10 + 38 + 6), hole.top + dp(21))
            else -> ReaderGlue.clearCorner(0, 0)
        }
    }

    /** What a camera's hole takes of the sides, where it reaches into the top [depth] pixels; nothing otherwise. */
    private fun cutout(depth: Int): android.graphics.Insets {
        val hole = window.decorView.rootWindowInsets?.displayCutout ?: return android.graphics.Insets.NONE
        val strip = android.graphics.Rect(0, 0, window.decorView.width, depth)
        if (hole.boundingRects.none { android.graphics.Rect.intersects(it, strip) }) return android.graphics.Insets.NONE
        return android.graphics.Insets.of(hole.safeInsetLeft, hole.safeInsetTop, hole.safeInsetRight, 0)
    }

    override fun onConfigurationChanged(newConfig: android.content.res.Configuration) {
        val density = shownDensity
        val font = shownFont
        super.onConfigurationChanged(newConfig)
        shownDensity = newConfig.densityDpi
        shownFont = newConfig.fontScale
        // The device's font or display size changed: what is drawn over the game follows it.
        if (density != 0 && (density != shownDensity || font != shownFont)) {
            rebuildDrawer()
            ReaderGlue.refresh()
        }
        window.decorView.post { layCorner() }
    }

    private var shownDensity = 0
    private var shownFont = 0f

    /**
     * The Game menu's toolbar row: the same switch as Settings' Toolbar, applied to the game at
     * once. With it off the Game menu stays on Back and on Select and Start held together.
     */
    private fun setToolbarShown(on: Boolean) {
        LowerKeys.want(this, on)
        if (!on) removeDrawer() else if (drawer == null) drawerFrame?.let { addDrawer(it) }
    }

    private fun showDrawer(open: Boolean) {
        val keys = drawer ?: return
        val handle = drawerHandle ?: return
        val height = keys.height.takeIf { it > 0 }?.toFloat() ?: (80 * resources.displayMetrics.density)
        val away = if (drawerAtFoot) height else -height
        if (open) {
            Motion.slideIn(keys, away, fade = false)
            handle.visibility = android.view.View.GONE
        } else {
            Motion.slideOut(keys, away, fade = false) { keys.visibility = android.view.View.GONE; layCorner() }
            handle.visibility = android.view.View.VISIBLE
        }
        layCorner()
    }

    /** The drawer and its handle as they were before a screen came over the game; null while they are shown. */
    private var drawerBefore: Pair<Int, Int>? = null

    private fun putDrawerAway(away: Boolean) {
        val keys = drawer ?: return
        val handle = drawerHandle ?: return
        if (away) {
            if (drawerBefore == null) drawerBefore = keys.visibility to handle.visibility
            keys.animate().cancel()
            keys.translationY = 0f
            keys.visibility = android.view.View.GONE
            handle.visibility = android.view.View.GONE
        } else {
            val before = drawerBefore ?: return
            drawerBefore = null
            keys.visibility = before.first
            handle.visibility = before.second
        }
        layCorner()
    }

    private fun within(view: android.view.View?, x: Float, y: Float, slop: Float): Boolean =
        view != null && view.visibility == android.view.View.VISIBLE &&
            x >= view.left - slop && x <= view.right + slop && y >= view.top - slop && y <= view.bottom + slop

    /**
     * One of the things done over a game without its menu ([ActionKeys.ALL]): from a key on the
     * second display, or from the button of the controller given to it.
     */
    private fun act(action: String) {
        if (leaving) return
        when (action) {
            "pause" -> {
                held = !held
                applyPause()
            }
            "stats" -> ReaderSession.toggleStatsPaused()
            "card" -> ReaderSession.dispatch(ReaderSession.Command.SENTENCE_CARD)
            "log" -> backlogKey()
            "panel" -> ReaderSession.dispatch(ReaderSession.Command.TOGGLE_PANEL)
            "explain" -> explain()
            "ocr_now" -> ocr?.readNow()
            "ocr_setup" -> setUpOcr()
            "next_choice" -> if (Console.HAS_NEXT_CHOICE) NextChoice.toggle()
            "fast" -> setFast(!fast)
            "guide" -> guideKey()
            "guide_done" -> guide?.done()
            "quick_menu" -> showReaderMenu()
            "menu" -> showMenu()
        }
    }

    /**
     * Toggles on-screen touch controls and the floating menu button directly from gameplay,
     * sharing the same preference as Settings › Controls.
     */
    private fun toggleTouchButtons() {
        if (ReaderSettings(this).twoScreens) return
        val on = !ReaderGlue.wantsTouchButtons()
        ReaderGlue.setTouchButtons(on)
        showMenuButton(on)
        Toast.makeText(this, if (on) R.string.game_touch_on else R.string.game_touch_off, Toast.LENGTH_SHORT).show()
    }

    private fun setFast(on: Boolean) {
        fast = on
        GameNative.applySetting("emulation.speed", if (fast) "0" else "100")
    }

    /** Explain, of the line being read: the game stands still while its answer is read. */
    private fun explain() {
        if (inMenu || savingToQuit) return
        val line = ReaderSession.current?.line?.text?.trim().orEmpty()
        if (line.isEmpty()) {
            Toast.makeText(this, R.string.explain_no_line, Toast.LENGTH_SHORT).show()
            return
        }
        if (!Explain.offered(this)) {
            Toast.makeText(this, R.string.explain_no_service, Toast.LENGTH_LONG).show()
            return
        }
        val before = runCatching {
            ReaderSession.database(this).recentLines(gameId, 4).map { it.line.text }.filter { it.trim() != line }.reversed()
        }.getOrDefault(emptyList())
        inMenu = true
        applyPause()
        Explain.show(this, line, before, ReaderSession.gameTitle, gameId, ReaderGlue.lowerPlace ?: this) {
            inMenu = false
            applyPause()
        }
    }

    private fun hideBars() = io.github.sommepo.furoshiki.reader.ui.SystemBars.hide(window)

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            ReaderGlue.gameFocused()
            hideBars()
            AudioFocus.take(this, game = true, again = true)
        }
    }

    // ---- The menu over the game: back, or the controller's Select and Start held together ----

    private var menuButton: android.view.View? = null

    /**
     * The menu's button over the game, with the on-screen buttons. The drawer's arrow and the
     * session line in the same corner move to its left, level with it, while it is shown.
     */
    private fun showMenuButton(on: Boolean) {
        menuButton?.visibility = if (on) android.view.View.VISIBLE else android.view.View.GONE
        layCorner()
    }
    private var guide: GuideCard? = null

    /** A menu over the game in the page's look ([ShelfMenu]): the game stands still while it is open. */
    private fun menu(title: Int) = ShelfMenu(menuContext).title(getString(title))

    /**
     * The menus in hand open on the second display: the first was asked for by a touch there, or
     * the game was started by one ([EXTRA_BELOW]) and asks where to go on from, and those that it
     * leads to stay with it. So do all while that display passes the controller on, which a menu over
     * the game would not hear. Otherwise they are over the game.
     */
    private var menusBelow = false
    private val menuContext: android.content.Context get() = (if (menusBelow || ReaderGlue.controllerCarried) ReaderGlue.lowerPlace else null) ?: this

    /** Holds the game still for a menu, and lets it go as the menu shuts, once what was chosen is done. */
    private fun ShelfMenu.overGame(at: Int = 0, shut: (picked: Boolean) -> Unit = {}) {
        inMenu = true
        applyPause()
        menuKeys.clear()
        shelfMenu = onClosed { picked ->
            inMenu = false
            shelfMenu = null
            shut(picked != null)
            // What was chosen, once the menu is gone: a menu it opens holds the game still itself.
            picked?.invoke()
            // The last of them has shut; one whose screen was opened comes back where it was.
            if (!inMenu && menuReturn == null && !savingToQuit) menusBelow = false
            applyPause()
            hideBars()
        }.show(at)
    }

    /** The menu over the game, for the Steam Controller: its keys come to this activity, not to the window in front. */
    private var shelfMenu: ShelfMenu.Open? = null

    /** The Steam Controller's keys the menu saw go down. */
    private val menuKeys = HashSet<Int>()

    /** A key of the Steam Controller for the open menu. The release of one held since before it opened is the game's. */
    private fun steamKeyToMenu(event: KeyEvent): Boolean {
        val menu = shelfMenu ?: return false
        if (event.deviceId != io.github.sommepo.furoshiki.steam.SteamInput.DEVICE_ID) return false
        if (event.action == KeyEvent.ACTION_DOWN) menuKeys.add(event.keyCode)
        else if (!menuKeys.remove(event.keyCode)) return false
        menu.dispatchKeyEvent(event)
        return true
    }

    /**
     * The row of the Game menu and the Quick menu for whose text Lookup mode is on: the game's, or the line on
     * the second display. There where that line and a controller are. True when it was added.
     */
    private fun lookupModeText(list: ShelfMenu, settings: ReaderSettings): Boolean {
        if (!lowerLineApplies() || !ReaderSettings.hasController(this)) return false
        list.keep(getString(R.string.menu_lookup_mode_text), { getString(if (settings.readLower) R.string.menu_lookup_mode_line else R.string.menu_lookup_mode_game) }) {
            settings.readLower = !settings.readLower
            if (settings.readLower) settings.lowerLine = true // it is of no use with the line put away
        }
        return true
    }

    private fun onOff(on: Boolean) = getString(if (on) R.string.menu_on else R.string.menu_off)

    /**
     * Opens the Quick menu (reachable from the Game menu or via shortcut) containing reading tools
     * for the active game: Explain, guide, OCR, text panel, card audio, script actions, statistics,
     * and Anki. Uses [ShelfMenu] styling and pauses emulation while open.
     */
    private fun showReaderMenu() {
        if (inMenu || leaving || savingToQuit) return
        val host = ReaderGlue.readerHost ?: return
        val settings = ReaderSettings(this)
        val list = menu(R.string.game_menu_reader)
        fun row(label: Int, shown: Boolean = true, act: () -> Unit) { if (shown) list.row(getString(label), act = act) }
        fun opens(label: Int, shown: Boolean = true, act: () -> Unit) { if (shown) list.opens(getString(label), act = act) }
        row(R.string.game_menu_back) { showMenu() }
        row(R.string.game_menu_explain, Explain.offered(this)) { explain() }
        if (guide?.own != null) opens(R.string.game_menu_guide_open) { showGuideMenu() }
        else row(if (guide?.shown == true) R.string.game_menu_guide_hide else R.string.game_menu_guide, guide?.offered() == true) { guide?.toggle() }
        opens(R.string.guide_all_steps, guide?.own == null && guide?.offered() == true) { showGuideSteps() }
        row(R.string.game_menu_ocr_now, ocr?.active == true) { ocr?.readNow() }
        row(ocrSetupLabel(), ocr != null && started) { setUpOcr() }
        if (lowerLineApplies()) list.keep(getString(R.string.lower_key_line_free), { onOff(settings.lowerLine) }) { settings.lowerLine = !settings.lowerLine }
        else list.keep(getString(R.string.reader_section_text_panel), { onOff(settings.panelEnabled) }) {
            settings.preferences.edit().putBoolean(ReaderSettings.KEY_PANEL_ENABLED, !settings.panelEnabled).apply()
        }
        lookupModeText(list, settings)
        row(R.string.reader_card_undo, Miner.canUndo) { undoCard() }
        opens(R.string.reader_card_audio_game) { pickCardAudio() }
        row(if (NextChoice.going) R.string.game_menu_next_choice_stop else R.string.game_menu_next_choice, Console.HAS_NEXT_CHOICE) { NextChoice.toggle() }
        opens(R.string.game_menu_routes, Routes.offer() != null) { Routes.show(menuContext) }
        opens(R.string.reader_game_actions, host.gameActions().isNotEmpty()) { pickGameAction() }
        list.row(getString(R.string.reader_statistics)) { host.openStatistics() }
            .opens(getString(R.string.reader_anki_setup)) { host.openAnkiSetup() }
            .row(getString(R.string.reader_reload_profile)) { io.github.sommepo.furoshiki.reader.ReaderNative.reloadProfile() }
            .overGame(at = 1)
    }

    /** The Guide key: the step shown or hidden; the guide's menu while no route was chosen yet. */
    private fun guideKey() {
        val card = guide ?: return
        if (card.own?.begun == false && !card.shown) showGuideMenu() else if (card.offered()) card.toggle()
    }

    /** VN Guide's guide of the game: its step shown or hidden, all steps, the step before, the route, its page. [ofGame]: opened from the Game menu; [asked]: the guide was asked for already. */
    private fun showGuideMenu(ofGame: Boolean = false, asked: Boolean = false) {
        if (inMenu || leaving || savingToQuit) return
        val card = guide ?: return
        val own = card.own ?: return
        if (!asked) own.open()
        val list = menu(R.string.lower_key_guide)
        list.row(getString(if (ofGame) R.string.game_menu_back else R.string.guide_menu_back)) { if (ofGame) showMenu() else showReaderMenu() }
        if (own.routes.isEmpty()) {
            list.message(getString(if (own.failed) R.string.guide_not_downloaded else R.string.guide_asking))
        } else {
            list.message(if (own.edition.isEmpty()) getString(R.string.guide_from) else getString(R.string.guide_from_edition, own.edition))
            list.row(getString(if (card.shown) R.string.game_menu_guide_hide else R.string.game_menu_guide)) {
                // Which route is the player's to say, once.
                if (!own.begun && own.routes.size > 1) pickGuideRoute() else card.toggle()
            }
            list.opens(getString(R.string.guide_all_steps)) { if (!own.begun && own.routes.size > 1) pickGuideRoute(steps = true) else showGuideSteps() }
            if (own.done > 0) list.row(getString(R.string.guide_previous)) {
                if (!card.shown) card.toggle()
                card.back()
            }
            if (own.routes.size > 1) list.opens(getString(R.string.guide_route), own.routeTitle) { pickGuideRoute() }
        }
        list.row(getString(R.string.guide_page)) {
            runCatching { startActivity(android.content.Intent(android.content.Intent.ACTION_VIEW, android.net.Uri.parse(own.page))) }
        }
        list.overGame(at = if (own.routes.isEmpty()) 0 else 1)
        // While the guide is on its way: made again once it is here, or could not be fetched.
        val open = shelfMenu
        card.onChanged = {
            if (own.routes.isNotEmpty() || own.failed) {
                card.onChanged = {}
                if (open?.isShowing == true) {
                    open.dismiss()
                    surface.post { showGuideMenu(ofGame, asked = true) }
                }
            }
        }.takeIf { own.routes.isEmpty() && !own.failed } ?: {}
    }

    /** Every step of the guide: a press checks one or unchecks it, and the list stays. */
    private fun showGuideSteps() {
        if (inMenu || leaving || savingToQuit) return
        val card = guide ?: return
        val own = card.own
        if (own != null) {
            fun steps() = own.steps.mapIndexed { i, step -> ShelfMenu.Check(i.toString(), step.text, step.note, i < own.done) }
            if (own.steps.isEmpty()) {
                menu(R.string.guide_steps).message(getString(if (own.failed) R.string.guide_not_downloaded else R.string.guide_asking)).overGame()
                val open = shelfMenu
                card.onChanged = {
                    card.onChanged = {}
                    if (open?.isShowing == true) {
                        open.dismiss()
                        surface.post { showGuideSteps() }
                    }
                }.takeIf { !own.failed } ?: {}
                return
            }
            lateinit var list: ShelfMenu.Checks
            list = ShelfMenu.Checks(steps()) { own.press(it) }
            card.onChanged = { list.steps = steps(); list.refresh() }
            ShelfMenu(menuContext).title(own.routeTitle).checks(list).overGame(list.start()) { card.onChanged = {} }
            return
        }
        menu(R.string.guide_steps).message(getString(R.string.guide_asking)).overGame()
        val asking = shelfMenu
        card.askWhole { whole ->
            if (asking?.isShowing != true) return@askWhole
            asking.dismiss()
            surface.post { showWholeGuide(card, whole) }
        }
    }

    /** The paired service's guide: each of its steps is kept by itself. */
    private fun showWholeGuide(card: GuideCard, whole: GuideCard.Whole) {
        if (inMenu || leaving || savingToQuit) return
        if (whole.steps.isEmpty()) {
            menu(R.string.guide_steps).message(whole.said.ifEmpty { getString(R.string.guide_section_done) }).overGame()
            return
        }
        lateinit var list: ShelfMenu.Checks
        list = ShelfMenu.Checks(whole.steps) { index ->
            val step = list.steps[index]
            val now = !step.done
            step.done = now
            card.keep(whole.slug, step.id, now) { kept ->
                if (kept) return@keep
                if (step.done == now) step.done = !now
                list.refresh()
                if (!isDestroyed) android.widget.Toast.makeText(this, R.string.guide_step_not_saved, android.widget.Toast.LENGTH_SHORT).show()
            }
        }
        ShelfMenu(menuContext).title(whole.title).checks(list).overGame(list.start(whole.at))
    }

    /** Asks for the route; then shows its step, or all of its [steps]. */
    private fun pickGuideRoute(steps: Boolean = false) {
        if (inMenu || leaving || savingToQuit) return
        val card = guide ?: return
        val own = card.own ?: return
        val list = menu(R.string.guide_route)
        for (route in own.routes) {
            val progress = own.progress(route.id)?.takeIf { it.first > 0 }?.let { "${it.first} / ${it.second}" }
            list.row(route.title, progress ?: if (route.after.isEmpty()) "" else getString(R.string.guide_after, route.after)) {
                own.setRoute(route.id)
                if (steps) showGuideSteps() else if (!card.shown) card.toggle()
            }
        }
        list.overGame(at = own.routes.indexOfFirst { it.id == own.route }.coerceAtLeast(0))
    }

    /** Takes the last card made back out of Anki, and says so. */
    private fun undoCard() {
        Miner(this).undo { undone, failure ->
            if (undone) ReaderSession.dispatch(ReaderSession.Command.CARD_UNDONE)
            val said = when {
                undone -> getString(R.string.reader_card_undone)
                failure == null -> getString(R.string.reader_card_undo_none)
                else -> getString(R.string.reader_card_undo_failed, failure)
            }
            Toast.makeText(this, said, Toast.LENGTH_LONG).show()
        }
    }

    /** What this game's cards do with their line's audio: the setting for every game, or this game's own. */
    private fun pickCardAudio() {
        val settings = ReaderSettings(this)
        val game = ReaderSession.gameKey
        if (game.isEmpty()) return
        val names = resources.getStringArray(R.array.reader_card_audio_entries)
        val values = resources.getStringArray(R.array.reader_card_audio_values)
        fun name(choice: ReaderSettings.CardAudio) = names[values.indexOf(choice.value)]
        val choices = listOf<ReaderSettings.CardAudio?>(null) + ReaderSettings.CardAudio.values()
        val now = settings.cardAudioOf(game)
        val list = menu(R.string.reader_card_audio_game)
        for (choice in choices) {
            val label = if (choice != null) name(choice) else {
                val said = io.github.sommepo.furoshiki.reader.ReaderCatalog.cardAudio(this, game)
                if (said != null) getString(R.string.reader_card_audio_as_game, name(said))
                else getString(R.string.reader_card_audio_as_general, name(settings.cardAudioGeneral))
            }
            list.row(label, if (choice == now) getString(R.string.menu_chosen) else "") { settings.setCardAudioOf(game, choice) }
        }
        list.overGame(choices.indexOf(now).coerceAtLeast(0))
    }

    /** What the running game's script offers to do in the game: a row each, and what it says of one done. */
    private fun pickGameAction() {
        val actions = io.github.sommepo.furoshiki.reader.ReaderNative.actions()
        if (actions.isEmpty()) return
        val list = menu(R.string.reader_game_actions)
        actions.forEachIndexed { which, name ->
            list.row(name) {
                val said = io.github.sommepo.furoshiki.reader.ReaderNative.runAction(which)
                if (!said.isNullOrEmpty()) {
                    ShelfMenu(menuContext).title(name).message(said).row(getString(android.R.string.ok)) {}.overGame()
                }
            }
        }
        list.overGame()
    }

    /**
     * The Game menu, with the row [returnTo] in hand (one of the keys below; the first row when
     * null or not shown). Patches and cheat codes have no row here: codes and patches already kept
     * for the game are still applied as it starts.
     */
    private fun showMenu(returnTo: String? = null) {
        if (inMenu || leaving || savingToQuit) return
        releasePad()
        // Eden has no savestates.
        val states = started && hasStates()
        val features = if (started) GameNative.features() else 0
        val discs = if (started && features and 2 != 0) GameNative.discCount() else 0
        val host = ReaderGlue.readerHost
        val settings = ReaderSettings(this)
        val list = menu(R.string.game_menu_title)
        // The key of each row shown, in order, so that a row can be put in hand when the menu opens.
        val keys = ArrayList<String>()
        fun row(key: String, label: Int, shown: Boolean = true, act: () -> Unit) {
            if (!shown) return
            keys += key
            list.row(getString(label), act = act)
        }
        // A row that opens another list in the menu's place.
        fun opens(key: String, label: Int, shown: Boolean = true, act: () -> Unit) {
            if (!shown) return
            keys += key
            list.opens(getString(label), act = act)
        }
        // A row that opens a settings page in front of the game: coming back from it opens this menu again.
        fun away(key: String, label: Int, shown: Boolean = true, open: () -> Unit) =
            opens(key, label, shown) { leaveMenuFor(key, open) }
        row(MENU_RESUME, R.string.game_menu_resume) {}
        row(MENU_BACKLOG, R.string.reader_backlog, host != null) { host?.openBacklog() }
        row(MENU_UNDO_CARD, R.string.reader_card_undo, Miner.canUndo) { undoCard() }
        row(MENU_READ_TEXT, R.string.game_menu_ocr_now, ocr?.active == true) { ocr?.readNow() }
        row(MENU_TEXT_AREA, ocrSetupLabel(), ocrOffered()) { setUpOcr() }
        if (guide?.own != null) opens(MENU_GUIDE, R.string.game_menu_guide_open) { showGuideMenu(ofGame = true) }
        else opens(MENU_GUIDE, R.string.guide_all_steps, guide?.offered() == true) { showGuideSteps() }
        lastLine()?.let { (id, counted) ->
            row(MENU_COUNT, if (counted) R.string.game_menu_uncount_line else R.string.game_menu_count_line) {
                setLastLineCounted(id, !counted)
            }
        }
        row(MENU_FAST, if (fast) R.string.game_menu_fast_off else R.string.game_menu_fast_on) { setFast(!fast) }
        if (host != null) {
            // With a second display the volume buttons are always the system's.
            if (!settings.twoScreens) {
                keys += MENU_VOLUME
                list.keep(getString(R.string.reader_volume_advance), { onOff(settings.volumeAdvance) }) {
                    settings.volumeAdvance = !settings.volumeAdvance
                }
            }
            if (lookupModeText(list, settings)) keys += MENU_LOOKUP_MODE
        }
        // Dual-display devices never show on-screen controls.
        row(MENU_TOUCH, if (ReaderGlue.wantsTouchButtons()) R.string.game_menu_touch_off else R.string.game_menu_touch_on, !settings.twoScreens) {
            toggleTouchButtons()
        }
        // The toolbar over the game (its arrow and drawer), where there is no second display.
        val toolbar = LowerKeys.wanted(this)
        row(MENU_TOOLBAR, if (toolbar) R.string.game_menu_toolbar_off else R.string.game_menu_toolbar_on, !ReaderSettings.hasSecondDisplay(this)) {
            setToolbarShown(!toolbar)
        }
        // The session's figures in the corner over the game, the same switch as the setting.
        row(MENU_STATS, if (settings.sessionHud) R.string.game_menu_stats_off else R.string.game_menu_stats_on, host != null) {
            settings.sessionHud = !settings.sessionHud
            ReaderSession.onSettingsChanged()
        }
        if (host != null) {
            away(MENU_POPUP, R.string.reader_section_popup) { host.openPopupSettings() }
            away(MENU_ANKI, R.string.game_menu_anki) { host.openAnkiSettings() }
            away(MENU_DICTIONARIES, R.string.reader_dictionaries) { host.openDictionaries() }
        }
        // The home screen's pages over the paused game; Back from them brings the game back.
        away(MENU_GAME_SETTINGS, R.string.game_menu_game_settings, gameId.isNotEmpty()) {
            HomeScreen.openFromGame(this, HomeScreen.OPEN_GAME, Console.KEY, gameId)
        }
        away(MENU_SETTINGS, R.string.game_menu_more_settings) { HomeScreen.openFromGame(this, HomeScreen.OPEN_SETTINGS) }
        // A core with one slot saves and loads at once, without a list of slots.
        val slots = states && GameNative.stateSlots() > 1
        fun state(key: String, label: Int, save: Boolean) =
            if (slots) opens(key, label) { pickState(save) } else row(key, label, states) { pickState(save) }
        state(MENU_SAVE, R.string.game_menu_save, save = true)
        state(MENU_LOAD, R.string.game_menu_load, save = false)
        opens(MENU_DISC, R.string.game_menu_disc, discs > 1) { pickDisc(discs) }
        row(MENU_START_OVER, R.string.game_menu_start_over, states && resumes()) {
            menu(R.string.game_start_over_ask)
                .message(getString(R.string.game_start_over_lost))
                .row(getString(R.string.game_start_over_yes)) { startOver() }
                .row(getString(android.R.string.cancel)) {}
                .overGame(at = 1)
        }
        row(MENU_QUIT, R.string.game_menu_home) { askQuit() }
        list.overGame(at = keys.indexOf(returnTo).coerceAtLeast(0))
    }

    /**
     * The row of the Game menu whose screen the game was left for. The menu opens again with it
     * in hand when the game comes back to the front ([onResume]), but only if the game was paused
     * soon after the row was taken (the screen did open): a later pause, from the screen going
     * off or another app, forgets it.
     */
    private var menuReturn: String? = null
    private var menuReturnAt = 0L
    private var menuReturnLeft = false

    private fun leaveMenuFor(key: String, open: () -> Unit) {
        menuReturn = key
        menuReturnAt = android.os.SystemClock.uptimeMillis()
        menuReturnLeft = false
        open()
    }

    /** Called as the game pauses: the screen a Game menu row opened has come in front, or not. */
    private fun noteMenuLeft() {
        if (menuReturn == null || menuReturnLeft) return
        if (android.os.SystemClock.uptimeMillis() - menuReturnAt <= MENU_RETURN_WINDOW_MS) menuReturnLeft = true
        else menuReturn = null
    }

    /** Called as the game resumes: opens the Game menu again when it comes back from a row's screen. */
    private fun reopenMenu(tries: Int = 0) {
        val key = menuReturn ?: return
        if (!menuReturnLeft) return
        // The second display's window comes back a moment after the game does.
        if (menusBelow && ReaderGlue.lowerPlace == null && tries < MENU_WAITS && ReaderSettings.hasSecondDisplay(this)) {
            window.decorView.postDelayed({ if (resumedNow && !leaving && !inMenu) reopenMenu(tries + 1) }, 100)
            return
        }
        menuReturn = null
        menuReturnLeft = false
        showMenu(returnTo = key)
    }

    /**
     * The newest line the reader has (the one on screen): its backlog id and whether it is counted
     * now. Null when there is none, it was not stored, or it has nothing to count.
     */
    private fun lastLine(): Pair<Long, Boolean>? {
        val line = ReaderSession.current ?: return null
        if (line.backlogId < 0) return null
        // The stored state: the backlog may have changed it since the line came.
        val counted = runCatching { ReaderSession.database(this).lineById(line.backlogId)?.counted }.getOrNull()
            ?: line.accounting.counted
        if (!counted && io.github.sommepo.furoshiki.reader.stats.ReadingRules.countCharacters(line.line.text) <= 0) return null
        return line.backlogId to counted
    }

    /**
     * Counts the line [id], or takes it out of what was counted, as the backlog's Counted badge
     * does ([ReaderSession.setLineCounted]: statistics, `seen` and the running tracker together),
     * off the main thread, with the backlog's short message once done.
     */
    private fun setLastLineCounted(id: Long, counted: Boolean) {
        val app = applicationContext
        thread(name = "count-line") {
            val changed = runCatching { ReaderSession.setLineCounted(app, id, counted) }.getOrDefault(false)
            if (changed) runOnUiThread {
                if (isDestroyed) return@runOnUiThread
                Toast.makeText(
                    this,
                    if (counted) R.string.reader_backlog_marked_counted else R.string.reader_backlog_marked_uncounted,
                    Toast.LENGTH_SHORT,
                ).show()
            }
        }
    }

    /** How many cheat codes this game has, as the menu says it. */
    private fun codesSaid(codes: String): String {
        val count = codes.lines().count { it.isNotBlank() }
        return if (count == 0) getString(R.string.menu_off) else resources.getQuantityString(R.plurals.game_codes_count, count, count)
    }

    /**
     * Quit game asks first: when resume is on, whether to save a resume state; otherwise warns
     * that unsaved in-game progress will be lost. Cancel starts focused.
     */
    private fun askQuit() {
        if (leaving) return
        if (resumes() && !resumeDropped) {
            // Ask whether to save a resume state before exiting.
            menu(R.string.game_quit_ask)
                .row(getString(R.string.game_quit_save)) { quitKeepingPlace() }
                .row(getString(R.string.game_quit_no_save)) {
                    // Discard both the current position and any previous resume state.
                    resumeDropped = true
                    resumeNote().delete()
                    leave()
                }
                .row(getString(android.R.string.cancel)) {}
                .overGame(at = 2)
            return
        }
        menu(R.string.game_quit_ask)
            .message(getString(R.string.game_quit_lost))
            .row(getString(R.string.game_quit_yes)) { leave() }
            .row(getString(android.R.string.cancel)) {}
            .overGame(at = 1)
    }

    /** A plain question or list, on the display that is touched. */
    private fun dialog() = SheetBuilder(android.view.ContextThemeWrapper(ReaderGlue.lowerPlace ?: this, R.style.Theme_Reader))

    /**
     * Whether the game's text area is offered (the menu bar's TEXT AREA, the Game menu's row): the
     * game is read by OCR now, or it has no script, or OCR has been set up for it.
     */
    /**
     * Whether the menu offers the text areas: for every game once it runs, as a game no script
     * reads is read by OCR and a game a script reads may have areas for what the script does not.
     */
    private fun ocrOffered(): Boolean = ocr != null && started && !leaving

    /** Whether OCR reads this game or it has text areas: the second display's key for them. */
    private fun ocrInUse(): Boolean {
        val source = ocr ?: return false
        if (!started || leaving) return false
        return source.active || source.areaSet || !ReaderSession.profileStatus.loaded
    }

    /** The row's words: a game a script reads sets OCR text areas beside it. */
    private fun ocrSetupLabel(): Int =
        if (ReaderSession.profileStatus.loaded) R.string.game_menu_ocr_setup_script else R.string.game_menu_ocr_setup

    /**
     * The game is to be read by OCR and no engine can read it: said over the game, with the device
     * engine's download (ocr/OcrDownload, which goes on in this process while the game plays) or the OCR
     * screen to choose another engine. Returns whether it was said.
     */
    private fun askForEngine(): Boolean {
        if (!started || leaving || inMenu || savingToQuit || isFinishing) return false
        val download = io.github.sommepo.furoshiki.ocr.OcrDownload
        if (download.status.running) {
            watchOcrDownload()
            val name = io.github.sommepo.furoshiki.ocr.OcrModels.nameOf(download.status.vocr)
            android.widget.Toast.makeText(this, getString(R.string.ocr_downloading_now, name), android.widget.Toast.LENGTH_LONG).show()
            return true
        }
        // The device's engine as chosen (meikiocr by default), with its download.
        val models = io.github.sommepo.furoshiki.ocr.OcrModels
        val vocr = models.chosenReader(this, io.github.sommepo.furoshiki.ocr.OcrSettings.read(this).reader) ==
            io.github.sommepo.furoshiki.ocr.OcrSettings.VOCR
        val name = models.nameOf(vocr)
        val files = if (vocr) models.vocrFiles(this) else models.files(this)
        val size = models.megabytes(models.size(files))
        menusBelow = true
        val list = menu(R.string.ocr_engine_needed_title).message(getString(R.string.ocr_engine_needed, name))
        if (files.isNotEmpty()) list.row(getString(R.string.ocr_download_engine, name, size)) {
            watchOcrDownload()
            download.start(this, vocr)
            android.widget.Toast.makeText(this, getString(R.string.ocr_downloading_now, name), android.widget.Toast.LENGTH_LONG).show()
        }
        list.row(getString(R.string.ocr_choose_engine)) {
            val engines = android.content.Intent(this, io.github.sommepo.furoshiki.ocr.OcrActivity::class.java)
                .putExtra(io.github.sommepo.furoshiki.ocr.OcrActivity.EXTRA_TAB, io.github.sommepo.furoshiki.ocr.OcrActivity.ENGINES)
            if (!ReaderGlue.openBelow(engines)) startActivity(engines)
        }
        list.row(getString(R.string.ocr_not_now)) {}
        list.overGame()
        return true
    }

    /**
     * Where the game's text is, asked once for each game no script reads, as its first text stands
     * on the screen. Until an area is set the lower third is read.
     */
    private fun askWhereText() {
        if (!started || leaving || inMenu || savingToQuit || isFinishing || gameId.isBlank()) return
        val kept = getSharedPreferences("ocr-area-asked", MODE_PRIVATE)
        if (kept.getBoolean(gameId, false)) return
        kept.edit().putBoolean(gameId, true).apply()
        menusBelow = true // nobody asked for it: where there is a second display, that one is touched
        menu(R.string.ocr_where_title).message(getString(R.string.ocr_where))
            .row(getString(R.string.ocr_where_choose)) { setUpOcr() }
            .row(getString(R.string.ocr_not_now)) {
                android.widget.Toast.makeText(this, getString(R.string.ocr_where_later), android.widget.Toast.LENGTH_LONG).show()
            }
            .overGame()
    }

    /** Says over the game how the OCR engine's download ended, once. */
    private var ocrDownloadWatch: ((io.github.sommepo.furoshiki.ocr.OcrDownload.Status) -> Unit)? = null

    private fun watchOcrDownload() {
        if (ocrDownloadWatch != null) return
        val watch: (io.github.sommepo.furoshiki.ocr.OcrDownload.Status) -> Unit = { now ->
            if (!now.running) {
                ocrDownloadWatch?.let { io.github.sommepo.furoshiki.ocr.OcrDownload.unlisten(it) }
                ocrDownloadWatch = null
                val name = io.github.sommepo.furoshiki.ocr.OcrModels.nameOf(now.vocr)
                val said = when (now.result) {
                    io.github.sommepo.furoshiki.ocr.OcrDownload.DONE -> getString(R.string.ocr_ready_now, name)
                    io.github.sommepo.furoshiki.ocr.OcrDownload.CANCELLED -> getString(R.string.ocr_download_cancelled)
                    else -> getString(R.string.ocr_download_failed, name, now.result)
                }
                if (!isFinishing && !isDestroyed) android.widget.Toast.makeText(this, said, android.widget.Toast.LENGTH_LONG).show()
            }
        }
        ocrDownloadWatch = watch
        io.github.sommepo.furoshiki.ocr.OcrDownload.listen(watch)
    }

    /** OCR text reader active when no script matches or OCR is enabled (`ocr/OcrSource`). */
    private var ocr: io.github.sommepo.furoshiki.ocr.OcrSource? = null

    /**
     * The game's text areas set up over its picture, held still (ocr/OcrSetup): from the menu,
     * so a controller reaches it as a finger does.
     */
    private fun setUpOcr() {
        val source = ocr ?: return
        if (!started || leaving || inMenu || savingToQuit) return
        val scripted = ReaderSession.profileStatus.loaded
        inMenu = true
        applyPause()
        // The picture as it stands, whole, and where the game's own screens are in it.
        val frames = source.frames
        val layout = frames.layout(lower = Console.TWO_SCREENS, across = true)
            ?: io.github.sommepo.furoshiki.ocr.OcrLayout(surface.width, surface.height, android.graphics.Rect(0, 0, surface.width, surface.height))
        frames.copy(layout.width, layout) { bitmap ->
            if (bitmap == null || leaving || isFinishing || isDestroyed) {
                inMenu = false
                applyPause()
                return@copy
            }
            ocrSetup = io.github.sommepo.furoshiki.ocr.OcrSetup(
                this, bitmap, layout, source.game,
                read = { areas -> source.read(bitmap, layout, areas).joinToString("\n") { it.read.text }.trim() },
                // Beside a script, no area left is no OCR at all (never the lower third).
                onSave = { if (scripted && it.areas.isEmpty()) source.forget() else source.setGame(it) },
                onClosed = {
                    ocrSetup = null
                    inMenu = false
                    applyPause()
                    hideBars()
                },
                scripted = scripted,
                place = ReaderGlue.lowerPlace ?: this,
            ).also { it.show() }
        }
    }

    /** As fast as it goes, until switched back (the menu's row): through what was read before. */
    private var fast = false

    /** A savestate's slot chosen: each with when it was written, where the core tells. */
    private fun pickState(save: Boolean) {
        val slots = GameNative.stateSlots().coerceIn(1, 10)
        if (slots == 1) {
            askState(save, 1)
            return
        }
        val clock = java.text.SimpleDateFormat("yyyy/MM/dd HH:mm", java.util.Locale.ROOT)
        val list = menu(if (save) R.string.game_menu_save else R.string.game_menu_load)
        for (slot in 1..slots) {
            val saved = GameNative.stateSaved(slot)
            val said = when {
                saved > 1 -> clock.format(java.util.Date(saved))
                saved == 0L -> getString(R.string.game_state_empty)
                else -> ""
            }
            list.row(getString(R.string.game_state_slot, slot), said) { askState(save, slot) }
        }
        list.overGame()
    }

    /** The core's patches for this game (widescreen, no interlacing), each switched; kept for the game. */
    private fun pickPatches() {
        val list = runCatching { org.json.JSONArray(String(GameNative.patches(gameId), Charsets.UTF_8)) }.getOrDefault(org.json.JSONArray())
        if (list.length() == 0) {
            android.widget.Toast.makeText(this, R.string.game_patches_none, android.widget.Toast.LENGTH_SHORT).show()
            return
        }
        val kept = Places.playSettings(this)
        val set = kept.raw("cheats.patches", Console.KEY, gameId)
        val names = List(list.length()) { list.getJSONObject(it).getString("name") }
        // Never set for this game: as the core has them by itself.
        val on = BooleanArray(names.size) { at ->
            if (set.isEmpty()) list.getJSONObject(at).optBoolean("on") else names[at] in set.lines()
        }
        val rows = menu(R.string.game_menu_patches)
        names.forEachIndexed { at, name -> rows.keep(name, { onOff(on[at]) }) { on[at] = !on[at] } }
        rows.row(getString(R.string.ocr_setup_save)) {
            // "none" keeps an empty choice apart from never having chosen.
            val chosen = names.filterIndexed { at, _ -> on[at] }.joinToString("\n").ifEmpty { "none" }
            kept.set("cheats.patches", chosen, Console.KEY, gameId)
            GameNative.applySetting("cheats.patches", chosen)
            android.widget.Toast.makeText(this, R.string.game_patches_next, android.widget.Toast.LENGTH_SHORT).show()
        }
        rows.row(getString(android.R.string.cancel)) {}
        rows.overGame()
    }

    /** This game's cheat codes, one to a line, as the console's players write them. */
    private fun typeCodes() {
        val kept = Places.playSettings(this)
        val field = android.widget.EditText(this).apply {
            setText(kept.raw("cheats.codes", Console.KEY, gameId))
            inputType = android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_FLAG_MULTI_LINE or
                android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
            minLines = 5
            typeface = android.graphics.Typeface.MONOSPACE
            hint = getString(R.string.game_codes_hint)
        }
        inMenu = true
        applyPause()
        dialog()
            .setTitle(R.string.game_menu_codes)
            .setView(field)
            .setPositiveButton(android.R.string.ok) { _, _ ->
                val codes = field.text.toString().trim()
                kept.set("cheats.codes", codes, Console.KEY, gameId)
                GameNative.applySetting("cheats.codes", codes)
            }
            .setNegativeButton(android.R.string.cancel, null)
            .setNeutralButton(R.string.game_codes_clear) { _, _ ->
                kept.set("cheats.codes", "", Console.KEY, gameId)
                GameNative.applySetting("cheats.codes", "")
            }
            .setOnDismissListener {
                inMenu = false
                applyPause()
                hideBars()
            }
            .show()
    }

    /** Another disc of the game put in, by its label. */
    private fun pickDisc(count: Int) {
        val now = GameNative.discCurrent()
        val drive = GameNative.discDrive()
        val chosen = if (drive > 0) getString(R.string.game_disc_in_drive, drive) else getString(R.string.menu_chosen)
        val list = menu(R.string.game_menu_disc)
        for (index in 0 until count) {
            val label = String(GameNative.discLabel(index), Charsets.UTF_8).ifEmpty { getString(R.string.game_disc, index + 1) }
            list.row(label, if (index == now) chosen else "") { if (index != now) GameNative.insertDisc(index) }
        }
        list.overGame(now.coerceAtLeast(0))
    }

    @Deprecated("Deprecated in Java")
    override fun onBackPressed() = showMenu()

    // Two-finger tap anywhere over the game opens the Game menu (useful when edge back gestures
    // are obstructed by a telescopic controller). Cancels the first pointer on the second touch so
    // the gesture never reaches the game.
    private var twoFingers = false
    private var twoFingersAt = 0L
    private var twoFingersMoved = false
    private val twoFingersStart = HashMap<Int, android.graphics.PointF>()

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                twoFingers = false
                twoFingersStart.clear()
                twoFingersStart[event.getPointerId(0)] = android.graphics.PointF(event.x, event.y)
            }
            MotionEvent.ACTION_POINTER_DOWN -> {
                val index = event.actionIndex
                twoFingersStart[event.getPointerId(index)] = android.graphics.PointF(event.getX(index), event.getY(index))
                if (!twoFingers && event.pointerCount == 2) {
                    twoFingers = true
                    twoFingersMoved = false
                    twoFingersAt = event.eventTime
                    val cancel = MotionEvent.obtain(event).apply { action = MotionEvent.ACTION_CANCEL }
                    super.dispatchTouchEvent(cancel)
                    cancel.recycle()
                    return true
                }
                if (event.pointerCount > 2) twoFingersMoved = true
            }
        }
        if (!twoFingers) return super.dispatchTouchEvent(event)
        val slop = 24 * resources.displayMetrics.density
        for (i in 0 until event.pointerCount) {
            val start = twoFingersStart[event.getPointerId(i)] ?: continue
            if (abs(event.getX(i) - start.x) > slop || abs(event.getY(i) - start.y) > slop) twoFingersMoved = true
        }
        if (event.actionMasked == MotionEvent.ACTION_UP) {
            twoFingers = false
            if (!twoFingersMoved && event.eventTime - twoFingersAt < 500) showMenu()
        } else if (event.actionMasked == MotionEvent.ACTION_CANCEL) {
            twoFingers = false
        }
        return true
    }

    /**
     * Another game chosen on the shelf while this one is in play (Furoshiki as the home screen,
     * where the page is a task of its own): this one ends, and the page starts the other in a
     * new process.
     */
    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        // The shelf's Quit game, which has asked already: quit as the menu's row does.
        if (intent.getBooleanExtra(EXTRA_QUIT, false)) {
            val decided = !resumeUndecided // before the question is shut
            shelfMenu?.dismiss()
            leave(keep = decided)
            return
        }
        val other = intent.getStringExtra(EXTRA_PATH).orEmpty()
        if (other.isEmpty() || other == shelfPath) return
        HomeScreen.setNext(this, other, intent.getStringExtra(EXTRA_CONSOLE).orEmpty(), intent.getStringExtra(EXTRA_GAME).orEmpty())
        leave(keep = !resumeUndecided)
    }

    /**
     * Whether this start is not to be one: a game is in play in this process already, whose core
     * a second start would throw away with everything since its last save, or saves are being copied.
     * Then this activity goes, and the process stays.
     */
    private fun turnedAway(): Boolean {
        val playing = live?.takeIf { !it.isFinishing && !it.isDestroyed }
        val quit = intent.getBooleanExtra(EXTRA_QUIT, false)
        if (playing == null && !SaveFolders.copying && !quit) return false
        leaving = true // onDestroy leaves the process alone
        finish()
        if (playing == null && quit) {
            // Nothing is in play any more: Android ended it meanwhile.
            HomeScreen.setPlaying(this, null)
            return true
        }
        if (playing == null) {
            Toast.makeText(this, "Saves are being copied. Try again when that's done.", Toast.LENGTH_LONG).show()
            return true
        }
        if (playing.leaving) {
            // On its way out: the page starts this one once the process is gone.
            HomeScreen.setNext(this, intent.getStringExtra(EXTRA_PATH) ?: return true, intent.getStringExtra(EXTRA_CONSOLE).orEmpty(),
                intent.getStringExtra(EXTRA_GAME).orEmpty())
            return true
        }
        playing.onNewIntent(intent) // with its extras: another game to play, or that this one is to be quit
        if (!playing.leaving) runCatching {
            // To the top of its own task, which is another than this one's where the library was
            // opened by another app or is the home screen since the game started.
            playing.startActivity(Intent(playing, GameActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT))
            getSystemService(android.app.ActivityManager::class.java).moveTaskToFront(playing.taskId, 0)
        }.onFailure { Log.w("Furoshiki", "game in play: ${it.message}") }
        return true
    }

    /**
     * The session saved, then this process gone: a core is never unloaded. Without [keep] the
     * place from before stays as it is: it was not decided yet whether to go on from it.
     */
    private fun leave(keep: Boolean = true) {
        if (leaving) return
        leaving = true
        ReaderGlue.leaving = true
        ReaderGlue.setCurtain(shownTitle(Console.KEY), getString(R.string.game_closing))
        keepDisc() // while the core still says which disc is in: it is stopped below, before onPause
        guide?.hide()
        ocr?.stop()
        ReaderSession.ocrActive = false
        io.github.sommepo.furoshiki.reader.cursor.ReadMode.stop()
        io.github.sommepo.furoshiki.reader.cursor.ReadMode.onMenuChord = {}
        io.github.sommepo.furoshiki.reader.cursor.ReadMode.leftStickIsKeys = { false }
        io.github.sommepo.furoshiki.reader.cursor.ReadMode.onGuideChord = { false }
        var gone = false
        // The game ends here whatever its core does: one that never comes back from stopping (a
        // hung emulator thread) left the game "in play" and its process running behind the shelf.
        val go = Runnable {
            if (gone) return@Runnable
            gone = true
            HomeScreen.setPlaying(this, null)
            if (HomeScreen.chosen(this)) {
                // The page is the home screen, in a task of its own: this one goes whole.
                startActivity(HomeScreen.home())
                finishAndRemoveTask()
            } else {
                startActivity(Intent(this, HomeActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT))
                finish()
            }
            SaveFolders.afterCopy { Process.killProcess(Process.myPid()) }
        }
        val kept = resumeKept
        val cardWait = if (Miner.isSending) CARD_AT_MOST_MS else 0L
        // Twice as long for the state: one begun as the game was left may have to end first.
        window.decorView.postDelayed(go, LEAVE_AT_MOST_MS + cardWait + if (resumes() && !resumeDropped && !kept) 2 * RESUME_SAVE_AT_MOST_MS else 0L)
        thread(name = "GameEnd") {
            // Written already where the player asked for it by name (quitKeepingPlace).
            val resume = kept || keep && runCatching { saveResume() }.getOrDefault(false)
            // Where the game's saves are, asked while the core still runs the game.
            val spots = if (resume) saveSpots() else ""
            val id = runningId()
            if (started) GameNative.stop()
            if (resume) noteResume(spots, id)
            // A card still on its way to Anki would be lost with this process.
            Miner.awaitCards(cardWait)
            runOnUiThread { ReaderSession.stop() }
            ReaderSession.awaitStopped(3000)
            runOnUiThread(go)
        }
    }

    /** The task closed from the system's list: the game goes with it, not left running unseen. */
    override fun onDestroy() {
        super.onDestroy()
        if (live === this) live = null
        ocrDownloadWatch?.let { io.github.sommepo.furoshiki.ocr.OcrDownload.unlisten(it) }
        ocrDownloadWatch = null
        if (!leaving && isFinishing) {
            HomeScreen.setPlaying(this, null)
            if (started) GameNative.stop()
            Miner.awaitCards(CARD_AT_CLOSE_MS)
            ReaderSession.stop()
            ReaderSession.awaitStopped(1000)
            SaveFolders.afterCopy { Process.killProcess(Process.myPid()) }
        }
    }

    // ---- The controller ----

    // The game's own buttons (the controller mapping screen's "<Console>'s buttons", ButtonMap's
    // pad_button_<id>): which button of the controller presses each, for this console.

    /** A key of the controller and the places (libretro's, [ButtonMap.PAD_PLACES]) it presses. */
    private var padPlaces: Map<Int, List<Int>> = emptyMap()

    /** The keys that press the console's L2 and R2, for the triggers as the core hears how far they are pulled. */
    private val triggerKeys = intArrayOf(KeyEvent.KEYCODE_BUTTON_L2, KeyEvent.KEYCODE_BUTTON_R2)

    /** The left stick's directions held (ButtonMap.STICK_UP...), and those of them given to the reader as d-pad keys. */
    private var stickHeld: Set<Int> = emptySet()
    private val stickAtReader = HashSet<Int>()

    /** Whether any of the left stick's directions presses a button of the game (the map gives it one). */
    private fun stickMapped() = padPlaces.keys.any { it in ButtonMap.STICK_UP..ButtonMap.STICK_RIGHT }

    /**
     * The left stick's directions, where the map gives them buttons. One that presses a d-pad
     * direction goes to Lookup mode or the popup as that d-pad key while either has the buttons
     * (pressed and let go as the stick is), so a d-pad that comes as the stick walks words too;
     * the rest press the game's buttons ([heldAxes]).
     */
    private fun stickToReader(event: MotionEvent) {
        stickToReader(ButtonMap.stickDirections(event.getAxisValue(MotionEvent.AXIS_X), event.getAxisValue(MotionEvent.AXIS_Y), stickHeld), event.deviceId)
    }

    private fun stickToReader(now: Set<Int>, device: Int) {
        fun key(code: Int, action: Int) {
            val at = android.os.SystemClock.uptimeMillis()
            ReaderGlue.onKey(KeyEvent(at, at, action, code, 0, 0, device, 0, 0, InputDevice.SOURCE_GAMEPAD))
        }
        for (code in stickHeld - now) {
            if (stickAtReader.remove(code)) dpadOf(code)?.let { key(it, KeyEvent.ACTION_UP) }
        }
        val readerHas = io.github.sommepo.furoshiki.reader.ui.PopupKeys.takesPad || io.github.sommepo.furoshiki.reader.cursor.ReadMode.active
        for (code in now - stickHeld) {
            val dpad = dpadOf(code) ?: continue
            if (readerHas) {
                stickAtReader.add(code)
                key(dpad, KeyEvent.ACTION_DOWN)
            }
        }
        stickHeld = now
    }

    /** The d-pad key a stick direction presses, by the map, or null when it presses no d-pad direction. */
    private fun dpadOf(stick: Int): Int? {
        val place = padPlaces[stick]?.firstNotNullOfOrNull { ButtonMap.PAD_PLACES.getOrNull(it) } ?: return null
        return when (place) {
            "up" -> KeyEvent.KEYCODE_DPAD_UP
            "down" -> KeyEvent.KEYCODE_DPAD_DOWN
            "left" -> KeyEvent.KEYCODE_DPAD_LEFT
            "right" -> KeyEvent.KEYCODE_DPAD_RIGHT
            else -> null
        }
    }

    /** Face buttons acting as left mouse clicks for PC engine cores (System 4, BGI, etc.). */
    private val pcFaceClick by lazy {
        PcFaceClick(
            onLeft = { down -> ReaderGlue.setPadMouseClick(down) },
            nowMs = { android.os.SystemClock.uptimeMillis() },
            schedule = { delay, task -> window.decorView.postDelayed(task, delay) },
            cancel = { task -> window.decorView.removeCallbacks(task) },
        )
    }

    /** The controller's buttons held now: by their key events, and by its axes (the d-pad as a hat, the triggers). */
    private val heldKeys = HashSet<Int>()
    private val heldAxes = HashSet<Int>()
    private val pulled = IntArray(2)

    /** Read as the game comes to the front: the page may have changed them behind it. */
    internal fun loadPad() {
        val values = ReaderSettings.fresh(this).all
        padPlaces = ButtonMap.padKeys(values, Console.KEY).mapValues { (_, ids) -> ids.map { ButtonMap.PAD_PLACES.indexOf(it) } }
        triggerKeys[0] = ButtonMap.PAD_INPUTS[ButtonMap.padSource(values, "l2", Console.KEY)] ?: -1
        triggerKeys[1] = ButtonMap.PAD_INPUTS[ButtonMap.padSource(values, "r2", Console.KEY)] ?: -1
        pressPad()
    }

    /**
     * Buttons that went down while Lookup mode had the controller: held as far as Select and Start
     * go, but not the game's until they are let go. The sticks likewise, until both are in the middle.
     */
    private val textKeys = HashSet<Int>()
    private var textSticks = false

    /** Notes for a button going down whether it is the text's ([textKeys]). South advances the game. */
    private fun keepForText(code: Int) {
        val text = io.github.sommepo.furoshiki.reader.cursor.ReadMode.hasController && io.github.sommepo.furoshiki.reader.ui.PopupKeys.faceButtonOf(code) != "south"
        if (text) textKeys.add(code) else textKeys.remove(code)
    }

    /** The console's buttons as the held buttons of the controller press them. */
    private fun pressPad() {
        var bits = 0L
        for (held in arrayOf(heldKeys, heldAxes)) {
            for (key in held) if (key !in textKeys) padPlaces[key]?.forEach { bits = bits or (1L shl Console.padBit(it)) }
        }
        buttons = bits
        // How far L2 and R2 are pulled: the trigger's own pull where a trigger presses it, else all or nothing.
        for (side in 0..1) {
            triggers[side] = when (val key = triggerKeys[side]) {
                KeyEvent.KEYCODE_BUTTON_L2 -> pulled[0]
                KeyEvent.KEYCODE_BUTTON_R2 -> pulled[1]
                else -> if (key !in textKeys && (key in heldKeys || key in heldAxes)) 255 else 0
            }
        }
    }

    /** A button the reader or a shortcut has: an axis of it is not the game's either. */
    private fun isShortcut(code: Int): Boolean {
        val settings = keySettings ?: ReaderSettings(this).also { keySettings = it }
        return code == settings.cursorButton || code == settings.readButton || code == settings.statsButton ||
            code == settings.nextChoiceButton || code == settings.menuButton || settings.buttonAction(code) != null
    }

    /**
     * Whether the reader has this trigger now, so that its pull is not the game's. The pointer's
     * button (L2 unless changed) is the reader's only while the pointer holds it: with the
     * trackpad always there, or with no text to point at, it is the game's (HoverCursor.onButton).
     */
    private fun readerHas(code: Int): Boolean {
        val settings = keySettings ?: ReaderSettings(this).also { keySettings = it }
        if (code == settings.cursorButton) return io.github.sommepo.furoshiki.reader.cursor.HoverCursor.let { !it.always && it.active }
        if (io.github.sommepo.furoshiki.reader.cursor.ReadMode.let { it.active && !it.inPopup && !it.choicesUp() } &&
            (code == KeyEvent.KEYCODE_BUTTON_L2 || code == KeyEvent.KEYCODE_BUTTON_R2)) return true
        return isShortcut(code)
    }

    // ---- What a button was given on the controller mapping screen (ButtonMap) ----

    /** The settings the buttons are read from: made again as the game comes back to the front. */
    private var keySettings: ReaderSettings? = null

    /** Buttons whose press ran an action: their repeats and release are kept from the game too. */
    private val mappedKeys = HashSet<Int>()

    /**
     * A button with an action of its own (the console's layer first): the action runs as it is
     * pressed, and the game hears nothing of it. The pointer's, the statistics' and the next
     * choice's buttons are the reader's (ReaderInput), before this.
     */
    private fun buttonAction(event: KeyEvent): Boolean {
        val code = event.keyCode
        if (event.action == KeyEvent.ACTION_UP) return mappedKeys.remove(code)
        if (event.action != KeyEvent.ACTION_DOWN) return false
        if (code in mappedKeys) return true
        val settings = keySettings ?: ReaderSettings(this).also { keySettings = it }
        val action = if (settings.menuButton == code) "reader_menu" else settings.buttonAction(code) ?: return false
        if (!runAction(action)) return false
        mappedKeys.add(code)
        return true
    }

    // ---- Combos: two buttons held together given an action (ButtonMap.chords) ----

    /** The combos of this console's games: read again as the game comes back to the front. */
    private var chordList: List<ButtonMap.Chord>? = null

    private fun chords(): List<ButtonMap.Chord> = chordList ?: run {
        val settings = keySettings ?: ReaderSettings(this).also { keySettings = it }
        ButtonMap.chords(settings.preferences, Console.KEY).also { chordList = it }
    }

    /** The controller's buttons down now (the triggers pulled past half too), whoever has them. */
    private val downKeys = HashSet<Int>()

    /** The buttons of a combo that was made: neither the game's nor the reader's until let go. */
    private val chordKept = HashSet<Int>()

    /** Buttons of a combo held back from the game a moment, so that the other one can still come. */
    private val chordWaiting = HashSet<Int>()

    /** The pointer's combo while it holds the pointer. */
    private var pointerChord: ButtonMap.Chord? = null

    /** The triggers pulled past half way, as their axes say. */
    private val triggersPast = HashSet<Int>()

    private fun inChord(code: Int) = chords().any { it.a == code || it.b == code }

    /** Presses held back from the popup and lookup mode a moment, so that a combo can still be made. */
    private val readerWaiting = HashMap<Int, KeyEvent>()

    /**
     * True when [event], a press of a combo's button while the popup or lookup mode has the
     * buttons, is held back: it reaches the reader [CHORD_WAIT_MS] later, or as it is let go
     * sooner, unless the combo is made meanwhile (chordKey drops it). A press the reader has no
     * use for then is the game's.
     */
    private fun readerHoldsBack(event: KeyEvent): Boolean {
        val code = event.keyCode
        when (event.action) {
            KeyEvent.ACTION_DOWN -> {
                if (code in readerWaiting) return true
                if (event.repeatCount > 0 || !inChord(code)) return false
                readerWaiting[code] = KeyEvent(event)
                window.decorView.postDelayed({
                    readerWaiting.remove(code)?.let { if (!takenLate(it)) { keepForText(code); pressInGame(code) } }
                }, CHORD_WAIT_MS)
                return true
            }
            KeyEvent.ACTION_UP -> {
                // Let go before the moment ended: its press first, then this release as usual.
                val press = readerWaiting.remove(code) ?: return false
                if (takenLate(press)) return false
                keepForText(code)
                if (!textKeys.remove(code)) tapInGame(code)
                return true
            }
        }
        return false
    }

    /** Offers a press that was held back to the reader, then to the button's own shortcut; false when it is the game's. */
    private fun takenLate(press: KeyEvent) = ReaderGlue.onKey(press) || buttonAction(press)

    /** A press that was held back goes to the game, which has it until the button is let go. */
    private fun pressInGame(code: Int) {
        if (PcFaceClick.takes(Console.KEY, code) && code !in textKeys) {
            pcFaceClick.onButton(code, true)
        } else {
            heldKeys.add(code)
            pressPad()
            sendPad()
        }
    }

    /** A button let go while its press was held back: the game has it for [CHORD_TAP_MS]. */
    private fun tapInGame(code: Int) {
        if (PcFaceClick.takes(Console.KEY, code)) {
            pcFaceClick.tap()
            return
        }
        heldKeys.add(code)
        pressPad()
        sendPad()
        window.decorView.postDelayed({
            if (code !in downKeys) {
                heldKeys.remove(code)
                pressPad()
                sendPad()
            }
        }, CHORD_TAP_MS)
    }

    /**
     * A button went down or up ([event] null for a trigger moved as an axis). Down while the
     * other button of a combo is held: the combo's action runs (the pointer is held while both
     * are) and neither button reaches the game until it is let go. Its release still goes to the
     * reader, which may have had the first button's press. True when the event is the combo's.
     */
    private fun chordKey(code: Int, down: Boolean, repeat: Boolean, event: KeyEvent?): Boolean {
        if (code !in ButtonMap.PAD_INPUTS.values) return false
        if (!down) {
            downKeys.remove(code)
            if (pointerChord?.let { it.a == code || it.b == code } == true) {
                pointerChord = null
                io.github.sommepo.furoshiki.reader.cursor.HoverCursor.onHotkey(false)
            }
            if (!chordKept.remove(code)) return false
            if (event != null) ReaderGlue.onKey(event)
            return true
        }
        if (code in chordKept) return true
        if (repeat) return false
        downKeys.add(code)
        // A popup has its own buttons, unless lookup mode is on: then a combo (the one that turns
        // lookup mode off, above all) still works with the popup open.
        if (io.github.sommepo.furoshiki.reader.ui.PopupKeys.takesPad && !io.github.sommepo.furoshiki.reader.cursor.ReadMode.active) return false
        val chord = chords().firstOrNull { (it.a == code && it.b in downKeys) || (it.b == code && it.a in downKeys) } ?: return false
        val other = if (chord.a == code) chord.b else chord.a
        chordKept.add(code)
        chordKept.add(other)
        // What the first button began is taken back: its press held back from the game, or
        // given to it already, and a tap of Select the reader was waiting on.
        chordWaiting.remove(other)
        readerWaiting.remove(other)
        heldKeys.remove(other)
        if (PcFaceClick.takes(Console.KEY, other)) pcFaceClick.onButton(other, false)
        mappedKeys.remove(other)
        io.github.sommepo.furoshiki.reader.cursor.ReadMode.onChord()
        pressPad()
        sendPad()
        if (chord.action == ButtonMap.POINTER) {
            pointerChord = chord
            io.github.sommepo.furoshiki.reader.cursor.HoverCursor.onHotkey(true)
        } else {
            runAction(chord.action)
        }
        return true
    }

    /** What each action of shared/controllers/controllers.json does here; false for one this app has not. */
    private fun runAction(action: String): Boolean {
        when (action) {
            // Lookup mode: on and off, as its own button does it.
            ButtonMap.READ -> io.github.sommepo.furoshiki.reader.cursor.ReadMode.toggle()
            "reader_menu" -> showReaderMenu()
            "reader_pause_game" -> {
                held = !held
                applyPause()
            }
            "reader_pause_stats" -> ReaderSession.toggleStatsPaused()
            "reader_sentence_card" -> ReaderSession.dispatch(ReaderSession.Command.SENTENCE_CARD)
            "reader_word_card" -> ReaderSession.dispatch(ReaderSession.Command.WORD_CARD)
            "reader_undo_card" -> undoCard()
            "reader_backlog" -> backlogKey()
            "reader_close_popup" -> ReaderSession.dispatch(ReaderSession.Command.CLOSE_POPUP)
            "reader_next_choice" -> NextChoice.toggle()
            "furoshiki_game_menu" -> showMenu()
            "furoshiki_guide" -> guideKey()
            "furoshiki_guide_done" -> if (guide?.offered() == true) guide?.done()
            "furoshiki_guide_back" -> guide?.back()
            // The actions "Shortcut buttons" had and the controller screen had not (ActionKeys.TO_MAP).
            "furoshiki_ocr_read" -> ocr?.readNow()
            "reader_toggle_panel" -> ReaderSession.dispatch(ReaderSession.Command.TOGGLE_PANEL)
            "furoshiki_fast_forward" -> setFast(!fast)
            "furoshiki_touch_buttons" -> toggleTouchButtons()
            "reader_explain" -> explain()
            else -> return false
        }
        return true
    }

    /**
     * Lets go of everything the game has held. A stick or trigger moved back while a menu or another
     * screen has the controller sends the game nothing: it would stay held until it is moved again.
     */
    private fun releasePad() {
        heldKeys.clear()
        heldAxes.clear()
        sticks.fill(0)
        pulled.fill(0)
        triggers.fill(0)
        pressPad()
        if (started) sendPad()
    }

    /** Where the controller goes: the core (a test puts its own here, having no native library). */
    internal var padTo: (Long, Int, Int, Int, Int, Int, Int) -> Unit = { bits, leftX, leftY, rightX, rightY, leftTrigger, rightTrigger ->
        GameNative.setPad(bits, leftX, leftY, rightX, rightY, leftTrigger, rightTrigger)
    }

    private fun sendPad() {
        padTo(buttons, sticks[0], sticks[1], sticks[2], sticks[3], triggers[0], triggers[1])
    }

    /** Whether the device's own buttons come by their Nintendo letters (FaceButtons), read as the game comes to the front. */
    private var nintendoFace = false

    /** The screen that sets up text areas, while it is open: the Steam Controller's events come here, and are its. */
    private var ocrSetup: io.github.sommepo.furoshiki.ocr.OcrSetup? = null

    override fun dispatchKeyEvent(raw: KeyEvent): Boolean {
        ocrSetup?.let { return it.sendKey(raw) }
        if (steamKeyToMenu(raw)) return true
        // A menu on the second display, whose window never has the focus: its keys come here.
        if (ReaderGlue.lowerSheetOpen && raw.keyCode != KeyEvent.KEYCODE_VOLUME_UP && raw.keyCode != KeyEvent.KEYCODE_VOLUME_DOWN) {
            return ReaderGlue.lowerSheetKey(FaceButtons.byPlace(raw, nintendoFace))
        }
        // The face buttons by place, whatever the device's letters (FaceButtons).
        val event = FaceButtons.byPlace(raw, nintendoFace)
        if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0 && event.keyCode in ButtonMap.PAD_INPUTS.values) {
            io.github.sommepo.furoshiki.reader.cursor.HoverCursor.hide() // until the trackpad moves it
        }
        // What is held, for the input drawn in lookup mode (nothing is kept unless that is on).
        if (event.repeatCount == 0 && (event.action == KeyEvent.ACTION_DOWN || event.action == KeyEvent.ACTION_UP)) {
            io.github.sommepo.furoshiki.reader.cursor.ReadMode.Input.key(event.keyCode, event.action == KeyEvent.ACTION_DOWN)
        }
        // Volume buttons advance text (the game menu): a tap's going on, and no change of volume.
        // The settings kept for the buttons, not new ones: this runs for every press, repeat and release.
        val settings = keySettings ?: ReaderSettings(this).also { keySettings = it }
        if (VolumeKeys.takes(event.keyCode, settings.volumeAdvance)) {
            when (VolumeKeys.act(event.action, event.repeatCount, io.github.sommepo.furoshiki.reader.ui.PopupKeys.takesPad)) {
                VolumeKeys.Act.CLOSE_POPUP -> io.github.sommepo.furoshiki.reader.ui.PopupKeys.close()
                VolumeKeys.Act.ADVANCE -> ReaderSession.pressAdvance()
                VolumeKeys.Act.NONE -> {}
            }
            return true
        }
        // Two buttons held together given an action: before the reader and the game have them.
        if ((event.action == KeyEvent.ACTION_DOWN || event.action == KeyEvent.ACTION_UP) &&
            chordKey(event.keyCode, event.action == KeyEvent.ACTION_DOWN, event.repeatCount > 0, event)
        ) {
            return true
        }
        // An open popup or lookup mode takes priority (including Back to exit). A button of a
        // combo reaches it a moment late, so that the combo (Lookup mode on L3 and R3, say) still
        // runs when its other button comes, rather than the first one doing its own thing there.
        if (io.github.sommepo.furoshiki.reader.ui.PopupKeys.takesPad || io.github.sommepo.furoshiki.reader.cursor.ReadMode.active) {
            if (readerHoldsBack(event)) return true
            if (ReaderGlue.onKey(event)) return true
        }
        // Back closes a popup that leaves the controller with the game, too.
        if (event.keyCode == KeyEvent.KEYCODE_BACK && io.github.sommepo.furoshiki.reader.ui.PopupKeys.isOpen && ReaderGlue.onKey(event)) return true
        if (event.keyCode == KeyEvent.KEYCODE_BACK || event.keyCode == KeyEvent.KEYCODE_VOLUME_UP ||
            event.keyCode == KeyEvent.KEYCODE_VOLUME_DOWN
        ) {
            // The release of a press that closed the popup is the reader's, though no popup is open now.
            if (event.action == KeyEvent.ACTION_UP && ReaderGlue.onKey(event)) return true
            return super.dispatchKeyEvent(event)
        }
        if (ReaderGlue.onKey(event)) return true
        // A button given a shortcut does the shortcut, and the game hears nothing of it.
        if (buttonAction(event)) return true
        val code = event.keyCode
        if (code !in ButtonMap.PAD_INPUTS.values) return super.dispatchKeyEvent(event)
        val down = event.action == KeyEvent.ACTION_DOWN
        if (down && event.repeatCount == 0) keepForText(code)
        val pcFace = PcFaceClick.takes(Console.KEY, code)
        if (down && code in chordWaiting) return true
        if (down && event.repeatCount == 0 && code !in heldKeys && !pcFaceClick.isHeld(code) && inChord(code)) {
            // A button of a combo: the game has it a moment late, unless the other one comes.
            chordWaiting.add(code)
            window.decorView.postDelayed({
                if (chordWaiting.remove(code)) pressInGame(code)
            }, CHORD_WAIT_MS)
            return true
        }
        if (event.action == KeyEvent.ACTION_UP && chordWaiting.remove(code)) {
            // Let go within that moment and no combo: a tap, the game's now, let go after a frame or two.
            if (!textKeys.remove(code)) tapInGame(code)
            return true
        }
        if (pcFace) {
            if (down) {
                if (event.repeatCount == 0) pcFaceClick.onButton(code, true)
            } else if (event.action == KeyEvent.ACTION_UP) {
                pcFaceClick.onButton(code, false)
            }
            return true
        }
        if (down) {
            heldKeys.add(code)
        } else if (event.action == KeyEvent.ACTION_UP) {
            heldKeys.remove(code)
            textKeys.remove(code)
        }
        val selectDown = KeyEvent.KEYCODE_BUTTON_SELECT in heldKeys || KeyEvent.KEYCODE_BUTTON_SELECT in chordWaiting
        // These two are of the controller in the hand, whatever its buttons press in the game.
        // The guide's next step: Select and L1 show or hide it, Select and R1 tick it.
        val shoulder = when (code) {
            KeyEvent.KEYCODE_BUTTON_L1 -> 1
            KeyEvent.KEYCODE_BUTTON_R1 -> 2
            else -> 0
        }
        if (shoulder != 0 && down && selectDown && guide?.takesChord(shoulder) == true) {
            heldKeys.remove(KeyEvent.KEYCODE_BUTTON_SELECT)
            chordWaiting.remove(KeyEvent.KEYCODE_BUTTON_SELECT)
            heldKeys.remove(code)
            pressPad()
            sendPad()
            if (shoulder == 1) guide?.toggle() else guide?.done()
            return true
        }
        // Select and Start held together: the menu over the game.
        if (selectDown && (KeyEvent.KEYCODE_BUTTON_START in heldKeys || KeyEvent.KEYCODE_BUTTON_START in chordWaiting)) {
            heldKeys.clear()
            chordWaiting.clear()
            pressPad()
            sendPad()
            showMenu()
            return true
        }
        pressPad()
        sendPad()
        return true
    }

    /** The d-pad and the triggers that were pressed in the last movement, where they come as axes. */
    private var axesPressed = 0

    /** A d-pad or a trigger that reports itself as an axis hides the pointer as a button does, once a press. */
    private fun hidePointerFor(event: MotionEvent) {
        var pressed = 0
        fun note(bit: Int, on: Boolean) { if (on) pressed = pressed or (1 shl bit) }
        note(0, event.getAxisValue(MotionEvent.AXIS_HAT_X) < -0.5f)
        note(1, event.getAxisValue(MotionEvent.AXIS_HAT_X) > 0.5f)
        note(2, event.getAxisValue(MotionEvent.AXIS_HAT_Y) < -0.5f)
        note(3, event.getAxisValue(MotionEvent.AXIS_HAT_Y) > 0.5f)
        note(4, maxOf(event.getAxisValue(MotionEvent.AXIS_LTRIGGER), event.getAxisValue(MotionEvent.AXIS_BRAKE)) > 0.5f)
        note(5, maxOf(event.getAxisValue(MotionEvent.AXIS_RTRIGGER), event.getAxisValue(MotionEvent.AXIS_GAS)) > 0.5f)
        if (pressed and axesPressed.inv() != 0) io.github.sommepo.furoshiki.reader.cursor.HoverCursor.hide()
        axesPressed = pressed
    }

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        ocrSetup?.let { return it.sendMotion(event) }
        // Untaken, a stick or a hat comes back from Android as the d-pad's keys, for that menu.
        if (ReaderGlue.lowerSheetOpen) return super.dispatchGenericMotionEvent(event)
        if (event.source and InputDevice.SOURCE_CLASS_JOYSTICK == 0) return super.dispatchGenericMotionEvent(event)
        // Another window took the controller (a menu opened with a direction held). Android says so
        // with the last position in the event: read as one, it would hold that direction again.
        if (event.actionMasked == MotionEvent.ACTION_CANCEL) {
            io.github.sommepo.furoshiki.reader.cursor.ReadMode.Input.motion(0f, 0f, 0f, 0f, 0f, 0f, 0f, 0f)
            // Let go of, not forgotten: a trigger still counted as down would make a combo of the next button.
            for (code in triggersPast.toList()) chordKey(code, false, false, null)
            triggersPast.clear()
            stickToReader(emptySet(), event.deviceId)
            stickAtReader.clear()
            releasePad()
            return true
        }
        io.github.sommepo.furoshiki.reader.cursor.ReadMode.Input.motion(
            event.getAxisValue(MotionEvent.AXIS_X), event.getAxisValue(MotionEvent.AXIS_Y),
            event.getAxisValue(MotionEvent.AXIS_Z), event.getAxisValue(MotionEvent.AXIS_RZ),
            maxOf(event.getAxisValue(MotionEvent.AXIS_LTRIGGER), event.getAxisValue(MotionEvent.AXIS_BRAKE)),
            maxOf(event.getAxisValue(MotionEvent.AXIS_RTRIGGER), event.getAxisValue(MotionEvent.AXIS_GAS)),
            event.getAxisValue(MotionEvent.AXIS_HAT_X), event.getAxisValue(MotionEvent.AXIS_HAT_Y),
        )
        hidePointerFor(event)
        val stickMapped = stickMapped()
        if (stickMapped) stickToReader(event)
        if (ReaderGlue.onMotion(event)) return true
        fun axis(id: Int): Int {
            val value = event.getAxisValue(id)
            return if (abs(value) < DEAD_ZONE) 0 else (value * 32767).toInt()
        }
        val readingText = io.github.sommepo.furoshiki.reader.cursor.ReadMode.let { it.active && !it.inPopup && !it.choicesUp() }
        val middle = listOf(MotionEvent.AXIS_X, MotionEvent.AXIS_Y, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ)
            .all { abs(event.getAxisValue(it)) < 0.25f }
        textSticks = io.github.sommepo.furoshiki.reader.cursor.ReadMode.hasController || textSticks && !middle
        // A left stick mapped to buttons (a d-pad that comes as the stick) moves no stick in the game.
        sticks[0] = if (stickMapped || textSticks) 0 else axis(MotionEvent.AXIS_X)
        sticks[1] = if (stickMapped || textSticks) 0 else axis(MotionEvent.AXIS_Y)
        sticks[2] = if (readingText || textSticks) 0 else axis(MotionEvent.AXIS_Z)
        sticks[3] = if (readingText || textSticks) 0 else axis(MotionEvent.AXIS_RZ)
        pulled[0] = if (readingText) 0 else (maxOf(event.getAxisValue(MotionEvent.AXIS_LTRIGGER), event.getAxisValue(MotionEvent.AXIS_BRAKE)) * 255).toInt()
        pulled[1] = if (readingText) 0 else (maxOf(event.getAxisValue(MotionEvent.AXIS_RTRIGGER), event.getAxisValue(MotionEvent.AXIS_GAS)) * 255).toInt()
        // The d-pad as a hat and the triggers as axes are buttons of the controller like the
        // rest: they press what the map gives them. A trigger moved elsewhere counts as held
        // from half way (one on its own place is the core's by its pull alone, as it was).
        val hatX = event.getAxisValue(MotionEvent.AXIS_HAT_X)
        val hatY = event.getAxisValue(MotionEvent.AXIS_HAT_Y)
        heldAxes.clear()
        if (!readingText) {
            if (hatX < -0.5f) heldAxes.add(KeyEvent.KEYCODE_DPAD_LEFT)
            if (hatX > 0.5f) heldAxes.add(KeyEvent.KEYCODE_DPAD_RIGHT)
            if (hatY < -0.5f) heldAxes.add(KeyEvent.KEYCODE_DPAD_UP)
            if (hatY > 0.5f) heldAxes.add(KeyEvent.KEYCODE_DPAD_DOWN)
        }
        if (stickMapped && !textSticks) for (code in stickHeld) if (code !in stickAtReader) heldAxes.add(code)
        val sides = intArrayOf(KeyEvent.KEYCODE_BUTTON_L2, KeyEvent.KEYCODE_BUTTON_R2)
        for (side in 0..1) {
            val code = sides[side]
            // A trigger past half way is a button of a combo too (one that also comes as a key
            // is seen there first, and here again only as the same press).
            val raw = if (side == 0) maxOf(event.getAxisValue(MotionEvent.AXIS_LTRIGGER), event.getAxisValue(MotionEvent.AXIS_BRAKE))
            else maxOf(event.getAxisValue(MotionEvent.AXIS_RTRIGGER), event.getAxisValue(MotionEvent.AXIS_GAS))
            if ((raw > 0.5f) != (code in triggersPast)) {
                if (raw > 0.5f) triggersPast.add(code) else triggersPast.remove(code)
                chordKey(code, raw > 0.5f, false, null)
            }
            if (code in chordKept) {
                pulled[side] = 0
                continue
            }
            // Asked only while the trigger is pulled: the answer reads the settings.
            if (pulled[side] > 0 && readerHas(code)) {
                pulled[side] = 0
                continue
            }
            val own = padPlaces[code]?.singleOrNull() == ButtonMap.PAD_PLACES.indexOf(if (side == 0) "l2" else "r2")
            if (pulled[side] > 127 && !own) heldAxes.add(code)
        }
        pressPad()
        sendPad()
        return true
    }

    companion object {
        /** The game in play is to be quit, as the menu's row does it and without a question. */
        const val EXTRA_QUIT = "quit"

        /** The game in play in this process. */
        @android.annotation.SuppressLint("StaticFieldLeak")
        private var live: GameActivity? = null

        /** How long a button of a combo is held back from the game, for the other one to come (the desktop's 70 ms). */
        private const val CHORD_WAIT_MS = 70L
        /** How long the game has a button of a combo that was only tapped. */
        private const val CHORD_TAP_MS = 50L
        /** How long the game may take to stop before it is ended anyway. */
        private const val LEAVE_AT_MOST_MS = 4000L

        /** The longest wait for a card that is being sent as the game ends. */
        private const val CARD_AT_MOST_MS = 5000L
        /** The same where the main thread waits. */
        private const val CARD_AT_CLOSE_MS = 2000L
        /** Beyond the slots the menu shows: the state of the last quit. The desktop's number. */
        private const val RESUME_SLOT = 99
        private const val RESUME_SAVE_AT_MOST_MS = 2500L

        /** Out of sight this long, a game's place is saved: before Android stops the process's work (after about ten seconds). */
        private const val LEFT_SAVE_AFTER_MS = 3000L
        private const val LEFT_SAVE_TRIES = 4
        private const val LEFT_SAVES_WRITTEN_MS = 500L
        /** How long a save the player asked for by name is waited for before they are asked again. */
        private const val RESUME_ASKED_AT_MOST_MS = 8000L
        private const val STATE_ANSWER_AT_MOST_MS = 6000L
        private const val RESUME_LOAD_AFTER_MS = 600L
        /** How long a core is given to find the state of the last quit: the PS2's knows it once the game has booted. */
        private const val RESUME_FIND_TRIES = 40
        private const val RESUME_FIND_EVERY_MS = 1000L

        /** The Game menu's rows, by key ([showMenu]'s `returnTo`). */
        private const val MENU_RESUME = "resume"
        private const val MENU_BACKLOG = "backlog"
        private const val MENU_UNDO_CARD = "undo_card"
        private const val MENU_READ_TEXT = "read_text"
        private const val MENU_TEXT_AREA = "text_area"
        private const val MENU_GUIDE = "guide"
        /** The toolbar's arrow, in dp: what a finger has. */
        private const val HANDLE_DP = 44
        private const val MENU_COUNT = "count"
        private const val MENU_FAST = "fast"
        private const val MENU_LOOKUP_MODE = "lookup_mode"
        private const val MENU_VOLUME = "volume"
        private const val MENU_TOUCH = "touch"
        private const val MENU_STATS = "stats"
        private const val MENU_TOOLBAR = "toolbar"
        private const val MENU_POPUP = "popup"
        private const val MENU_ANKI = "anki"
        private const val MENU_DICTIONARIES = "dictionaries"
        private const val MENU_GAME_SETTINGS = "game_settings"
        private const val MENU_SETTINGS = "settings"
        private const val MENU_SAVE = "save"
        private const val MENU_LOAD = "load"
        private const val MENU_DISC = "disc"
        private const val MENU_START_OVER = "start_over"
        private const val MENU_QUIT = "quit"
        /** How soon after a row is taken the game must pause for its screen to count as opened by it. */
        private const val MENU_RETURN_WINDOW_MS = 3000L

        const val EXTRA_PATH = "path"
        const val EXTRA_CONSOLE = "console"
        const val EXTRA_GAME = "game"
        /** A savestate slot to load once the game runs (SavesActivity); 99 is the resume state. */
        const val EXTRA_STATE = "state"
        /** The game was started by a touch on the second display. */
        const val EXTRA_BELOW = "below"
        /** When the state chosen on the Saves screen was written, as that screen listed it. */
        const val EXTRA_STATE_SAVED = "state_saved"
        private const val DEAD_ZONE = 0.12f
        private val KEYS_AFTER_MS = longArrayOf(250, 1000, 2500)
        private const val KEYS_CARRIED_AFTER_MS = 600L
        private const val MENU_WAITS = 15

        private const val KEY_PAD_MAP = "pad_map"

        /**
         * The old "Buttons" dialog of the game's menu kept one map for every console ("home",
         * `pad_map`: a place to the key given to it). The controller mapping screen has the
         * game's buttons now: what the dialog was given becomes all consoles' buttons there,
         * once, and the old map is gone. Called by the page too, before it shows the buttons.
         */
        fun migratePadMap(context: android.content.Context) {
            val kept = context.getSharedPreferences("home", android.content.Context.MODE_PRIVATE)
            val text = kept.getString(KEY_PAD_MAP, null) ?: return
            runCatching {
                val given = org.json.JSONObject(text)
                val places = HashMap<Int, Int>()
                for (place in given.keys()) place.toIntOrNull()?.let { places[it] = given.getInt(place) }
                ButtonMap.migratePlaces(ReaderSettings.fresh(context), places)
            }
            kept.edit().remove(KEY_PAD_MAP).commit()
        }
    }
}
