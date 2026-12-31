// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.Activity
import android.app.Presentation
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.os.SystemClock
import android.view.Display
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.TextView
import io.github.sommepo.furoshiki.reader.stats.LineAccounting
import io.github.sommepo.furoshiki.reader.PresentedLine
import io.github.sommepo.furoshiki.reader.ReaderSettings
import io.github.sommepo.furoshiki.reader.model.RubySpan
import io.github.sommepo.furoshiki.reader.TestSupport
import io.github.sommepo.furoshiki.reader.model.TextLine
import io.github.sommepo.furoshiki.reader.cursor.HoverCursor
import io.github.sommepo.furoshiki.reader.cursor.ReadMode
import io.github.sommepo.furoshiki.reader.dict.DictionaryImporter
import io.github.sommepo.furoshiki.reader.dict.DictionaryStore
import io.github.sommepo.furoshiki.reader.stats.ReadingCounters
import io.github.sommepo.furoshiki.reader.ui.BacklogView
import io.github.sommepo.furoshiki.reader.ui.LookupPopupView
import io.github.sommepo.furoshiki.reader.ui.ReaderOverlay
import io.github.sommepo.furoshiki.reader.ui.ReaderSheet
import io.github.sommepo.furoshiki.reader.ui.ReaderTextView
import io.github.sommepo.furoshiki.reader.ui.LookupLayer
import io.github.sommepo.furoshiki.reader.ui.WordLink
import io.github.sommepo.furoshiki.reader.ui.SecondScreen
import io.github.sommepo.furoshiki.reader.ui.SheetBuilder
import java.io.File
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import org.robolectric.shadows.ShadowDialog
import org.robolectric.shadows.ShadowDisplayManager

/**
 * The second display of a device with two while a game runs, in its own window as on the device: the
 * session's strip, the line, the trackpad and the keys, and what opens over them. With
 * READER_PREVIEW_DIR set each state is kept as a picture (READER_PREVIEW_THEMES names the themes).
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(qualifiers = "w835dp-h470dp-land-368dpi")
class LowerScreenTest {
    /** Robolectric's activities know no display of their own. */
    class Upper : Activity() {
        override fun getDisplay(): Display = getSystemService(android.hardware.display.DisplayManager::class.java).getDisplay(Display.DEFAULT_DISPLAY)
    }

    class Below : Activity() {
        override fun getDisplay(): Display = getSystemService(android.hardware.display.DisplayManager::class.java).displays.last()
    }

    private lateinit var activity: Activity
    private var second: SecondScreen? = null
    private val armed = HoverCursor.armed
    private val pressed = ArrayList<String>()

    private val line = TextLine(
        sequence = 1, frame = 1, audioPosition = 0, channel = "dialogue", speaker = "声",
        text = "君は旅人だろう？\n夜になる前に、道をよく見張れ。",
        ruby = listOf(RubySpan(0, 1, "きみ"), RubySpan(2, 2, "たびびと"), RubySpan(9, 1, "よる"), RubySpan(16, 1, "みち"), RubySpan(20, 2, "みは")),
        sourceId = "a", meta = emptyMap(), timestamp = 1
    )

    private val host = object : ReaderOverlay.Host {
        override fun openBacklog() {}
        override fun openStatistics() {}
        override fun openSettings() {}
        override fun openDictionaries() {}
        override fun openAnkiSetup() {}
        override fun chooseCardAudio() {}
        override fun hasSecondaryScreen() = true
    }

    @Before
    fun setUp() {
        ShelfLook.install()
        val id = ShadowDisplayManager.addDisplay("w539dp-h470dp-land-368dpi", TYPE_EXTERNAL)
        activity = Robolectric.buildActivity(Upper::class.java).setup().get()
        shadowOf(activity.getSystemService(android.hardware.display.DisplayManager::class.java).getDisplay(id)).apply {
            setFlags(Display.FLAG_PRESENTATION)
            setName("Lower")
        }
        HoverCursor.armed = { true }
    }

    @After
    fun tearDown() {
        second?.stop()
        HoverCursor.armed = armed
        HoverCursor.refresh()
        TestSupport.resetStores()
    }

    private fun theme(key: String) {
        ReaderSettings.fresh(activity).edit().putString(ReaderSettings.KEY_SHELF_THEME, key).commit()
    }

    private fun keys(context: android.content.Context): View = LowerKeys.view(
        context,
        listOf(
            LowerKeys.Key("Pause", { "pause" in pressed }, "Resume") { pressed += "pause" },
            LowerKeys.Key("Backlog", { second?.backlogShown == true }) { second!!.setBacklog(if (second!!.backlogShown) null else "g") },
            LowerKeys.Key("Explain") {},
            LowerKeys.Key("Guide") {},
            LowerKeys.Key("Menu") {},
        ),
    )

    private fun start(before: (SecondScreen) -> Unit = {}): SecondScreen = SecondScreen(activity) {}.also {
        it.host = host
        it.over = ::keys
        it.backlogChanged = { LowerKeys.repaint() }
        before(it)
        second = it
        it.start()
        settle()
    }

    private val window: Presentation get() = ShadowDialog.getShownDialogs().filterIsInstance<Presentation>().last()
    private val root: ViewGroup get() = window.findViewById<ViewGroup>(android.R.id.content).getChildAt(0) as ViewGroup
    private val overlay: ReaderOverlay get() = TestSupport.find(root, ReaderOverlay::class.java)!!

    private fun settle() {
        repeat(3) {
            shadowOf(android.os.Looper.getMainLooper()).idleFor(java.time.Duration.ofMillis(300))
            root.measure(View.MeasureSpec.makeMeasureSpec(WIDTH, View.MeasureSpec.EXACTLY), View.MeasureSpec.makeMeasureSpec(HEIGHT, View.MeasureSpec.EXACTLY))
            root.layout(0, 0, WIDTH, HEIGHT)
        }
    }

    private fun read(view: View) {
        val font = TestSupport.previewFont() ?: return
        if (view is ReaderTextView) view.typeface = font
        if (view is ViewGroup) for (at in 0 until view.childCount) read(view.getChildAt(at))
    }

    private fun picture(name: String) {
        val dir = System.getenv("READER_PREVIEW_DIR") ?: return
        read(root)
        settle()
        // Marks glide by the clock: what is kept is where they come to rest.
        repeat(3) {
            root.draw(Canvas(Bitmap.createBitmap(WIDTH, HEIGHT, Bitmap.Config.ARGB_8888)))
            shadowOf(android.os.Looper.getMainLooper()).idleFor(java.time.Duration.ofMillis(300))
        }
        val bitmap = Bitmap.createBitmap(WIDTH, HEIGHT, Bitmap.Config.ARGB_8888)
        root.draw(Canvas(bitmap))
        File(dir).mkdirs()
        File(dir, "$name.png").outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
    }

    private fun touch(action: Int, x: Float, y: Float) {
        val now = SystemClock.uptimeMillis()
        MotionEvent.obtain(now, now, action, x, y, 0).let { window.dispatchTouchEvent(it); it.recycle() }
    }

    private fun tap(x: Float, y: Float) {
        touch(MotionEvent.ACTION_DOWN, x, y)
        touch(MotionEvent.ACTION_UP, x, y)
        settle()
    }

    private fun at(view: View): android.graphics.Rect = android.graphics.Rect(0, 0, view.width, view.height).also {
        root.offsetDescendantRectToMyCoords(view, it)
        // Moved without a layout, as the handle and the strip are.
        generateSequence(view) { above -> (above.parent as? View)?.takeIf { above !== root } }.forEach { part -> it.offset(part.translationX.toInt(), part.translationY.toInt()) }
    }

    private fun tap(view: View) = at(view).let { tap(it.exactCenterX(), it.exactCenterY()) }

    private fun key(label: String): TextView =
        TestSupport.find(root, TextView::class.java) { it.isShown && it.text.toString().equals(label, true) } ?: throw AssertionError("no $label in ${TestSupport.allText(root)}")

    /** The bar over the line, which folds it and brings it back. */
    private fun handle(): View = TestSupport.find(root, View::class.java) {
        it.isShown && it.contentDescription?.toString() in listOf(activity.getString(R.string.reader_hide_panel), activity.getString(R.string.reader_show_panel))
    }!!

    private fun press(code: Int) {
        second!!.key(KeyEvent(KeyEvent.ACTION_DOWN, code))
        second!!.key(KeyEvent(KeyEvent.ACTION_UP, code))
        settle()
    }

    private fun reading() {
        overlay.onSessionActivity(ReadingCounters(activeMs = 26 * 60_000L, characters = 2143))
        overlay.onLine(PresentedLine(line, LineAccounting(12, false, true, 1), 1))
        settle()
    }

    private fun text() = TestSupport.find(overlay, ReaderTextView::class.java) { it.text.isNotEmpty() }!!

    private fun menu(open: SecondScreen, rows: Int): ShelfMenu.Open {
        val menu = ShelfMenu(open.place!!).title("Game menu")
        val names = listOf("Resume", "Quick menu", "Save state", "Load state", "Discs", "Patches", "Screen", "Controls", "Card audio", "Settings", "Quit game")
        for (at in 0 until rows) menu.row(names[at % names.size], if (at == 2) "2026/12/29 14:03" else "") { pressed += names[at % names.size] }
        return menu.show().also { settle() }
    }

    @Test
    fun theLineIsThereFromTheStartAndTheTrackpadTakesTheRest() {
        start()
        reading()
        assertTrue(ReaderSettings(activity).lowerLine)
        assertTrue(text().isShown)
        val pad = overlay.trackpad.single()
        assertTrue("the pad ends over the line: ${pad.bottom}", pad.bottom < at(text()).top)
        assertTrue("the line is about the lowest third, for the thumbs: ${at(text())}", at(text()).centerY() >= HEIGHT * 2 / 3)
        assertTrue("and all of it is over the keys", at(text()).bottom <= at(key("Pause")).top)
        assertTrue("and has a good part of the display: $pad", pad.bottom - pad.top > HEIGHT / 3f)
        for (label in listOf("Pause", "Backlog", "Menu")) {
            val key = key(label)
            assertTrue("$label is ${key.height} high", key.height >= 48 * DENSITY)
            assertTrue(key.textSize >= 11 * DENSITY)
        }
        overlay.onLine(PresentedLine(line.copy(sequence = 2, text = "北の町まで。", ruby = emptyList()), LineAccounting(6, false, true, 1), 2))
        settle()
        assertTrue("a short line is at the foot: ${at(text())}", at(text()).bottom >= at(key("Pause")).top - 24 * DENSITY)
        assertTrue(TestSupport.allText(root).contains("2,143") || TestSupport.allText(root).contains("2143"))
    }

    /** Tapped above or below, the word is marked on the other display, and one display has the popup. */
    @Test
    fun aWordLookedUpOnOneDisplayIsMarkedOnTheOther() {
        class Display : WordLink.Side {
            var marked: IntRange? = null
            var closed = 0
            override fun linked(line: PresentedLine, range: IntRange?) { marked = range }
            override fun lookedUpElsewhere() { closed++ }
        }
        val above = Display()
        val below = Display()
        val shown = PresentedLine(line, LineAccounting(12, false, true, 1), 1)
        val own = ArrayList<IntRange?>()
        val target = object : LookupLayer.Target {
            override fun setHighlight(range: IntRange?) { own += range }
        }
        WordLink.join(above)
        WordLink.join(below)
        val fromBelow = WordLink.target(below, shown, target)
        val fromAbove = WordLink.target(above, shown, target)
        fromBelow.setHighlight(2..3)
        assertEquals(2..3, above.marked)
        assertEquals("a popup above goes", 1, above.closed)
        assertEquals(0, below.closed)
        fromAbove.setHighlight(16..16)
        assertEquals(16..16, below.marked)
        assertEquals(1, below.closed)
        // The popup below closes now: that takes no mark away which belongs to the word above.
        fromBelow.setHighlight(null)
        assertEquals(16..16, below.marked)
        fromAbove.setHighlight(null)
        assertEquals(null, below.marked)
        assertEquals("each marks its own display too", listOf(2..3, 16..16, null, null), own)
        WordLink.leave(above)
        WordLink.leave(below)
    }

    /** Android may keep its bars on a display whose window has no focus: then nothing lies under them. */
    @Test
    fun barsThatStayCoverNothing() {
        start()
        fun insets(top: Int, bottom: Int) = root.dispatchApplyWindowInsets(
            android.view.WindowInsets.Builder().setInsets(android.view.WindowInsets.Type.systemBars(), android.graphics.Insets.of(0, top, 0, bottom)).build()
        )
        insets(55, 110)
        settle()
        assertTrue("the keys end above the bar", at(key("Menu")).bottom <= HEIGHT - 110)
        assertTrue("the strip begins under the other", at(overlay).top >= 55)
        insets(0, 0)
        settle()
        assertEquals("hidden, they take no room", 0, at(overlay).top)
    }

    /** The line's switch is in Settings only where there is a second display to show it on. */
    @Test
    fun theSwitchIsInSettingsOnlyWithASecondDisplay() {
        val hidden = io.github.sommepo.furoshiki.reader.ui.ReaderSettingsActivity.hiddenHere(activity)
        assertEquals(!ReaderSettings.hasSecondDisplay(activity), ReaderSettings.KEY_LOWER_LINE in hidden)
        assertEquals("and the dimming", ReaderSettings.KEY_LOWER_LINE in hidden, ReaderSettings.KEY_LOWER_DIM in hidden)
        assertTrue("Lookup mode's too, and without a controller", ReaderSettings.KEY_READ_LOWER in hidden)
        assertEquals("with the row for the panel's display", ReaderSettings.KEY_PANEL_DISPLAY in hidden, ReaderSettings.KEY_LOWER_LINE in hidden)
    }

    /** The volume buttons are the system's on a device with two displays, also where the setting was once on. */
    @Test
    fun theVolumeButtonsNeverAdvanceTextWithASecondDisplay() {
        val two = ReaderSettings.hasSecondDisplay(activity)
        ReaderSettings(activity).volumeAdvance = true
        assertEquals(!two, ReaderSettings(activity).volumeAdvance)
        assertEquals(two, ReaderSettings.KEY_VOLUME_ADVANCE in io.github.sommepo.furoshiki.reader.ui.ReaderSettingsActivity.hiddenHere(activity))
        ReaderSettings(activity).volumeAdvance = false
    }

    /** Until the player chooses, the line follows the text panel's own switch and place. */
    @Test
    fun theLineIsOnUnlessThePanelWasTurnedOffOrPutAbove() {
        val kept = ReaderSettings.fresh(activity)
        fun on() = ReaderSettings(activity).lowerLine
        assertTrue(on())
        kept.edit().putBoolean(ReaderSettings.KEY_PANEL_AUTO_HIDE, true).commit()
        assertTrue("hiding while the game's text can be tapped is for one display", on())
        kept.edit().putBoolean(ReaderSettings.KEY_PANEL_ENABLED, false).commit()
        assertFalse(on())
        ReaderSettings(activity).lowerLine = true
        assertTrue("a choice counts before both", on())
    }

    @Test
    fun theLineCollapsesAndComesBackAndIsRemembered() {
        start()
        reading()
        val before = overlay.trackpad.single()
        tap(handle())
        assertFalse(ReaderSettings(activity).lowerLine)
        val open = overlay.trackpad.single()
        assertTrue("the pad grew: $before to $open", open.bottom > before.bottom)
        assertFalse(text().isShown)
        // A game started later has it as it was left.
        second!!.stop()
        start()
        reading()
        assertEquals(open.bottom, overlay.trackpad.single().bottom, 1f)
        tap(handle())
        assertEquals(before.bottom, overlay.trackpad.single().bottom, 1f)
        assertTrue(text().isShown)
    }

    private fun said(id: Int): View? = TestSupport.find(root, View::class.java) { it.isShown && it.contentDescription == activity.getString(id) }

    private fun drag(view: View, by: Float) {
        val from = at(view)
        val x = from.exactCenterX()
        val y = from.exactCenterY()
        touch(MotionEvent.ACTION_DOWN, x, y)
        for (step in 1..5) touch(MotionEvent.ACTION_MOVE, x, y + by * step / 5)
        touch(MotionEvent.ACTION_UP, x, y + by)
        settle()
    }

    /** A line as the session has it: kept in the backlog first, then shown. */
    private fun say(id: Int, text: String, speaker: String = "声", channel: String = "dialogue") {
        val said = line.copy(sequence = id.toLong(), text = text, ruby = emptyList(), speaker = speaker, channel = channel)
        overlay.onLine(PresentedLine(said, LineAccounting(6, false, true, 1), keep(said)))
        settle()
    }

    private fun keep(line: TextLine) = io.github.sommepo.furoshiki.reader.ReaderSession.database(activity).insertLine("", line, LineAccounting(6, false, true, 1))

    private fun openStream() {
        tap(said(R.string.reader_expand_panel)!!)
        TestSupport.await("the lines before") { settle(); lines().size > 2 }
    }

    private fun conversation(lines: Int = 14) {
        keep(line)
        for (at in 2..lines) say(at, listOf("北の町まで、あと三日はかかる。", "そうか。", "この道は夜になると誰も通らない。昔、旅人が何人も戻らなかったからだ。", "それでも、行かなければならない。")[at % 4], listOf("声", "旅人")[at % 2])
    }

    private val stream: BacklogView? get() = TestSupport.find(overlay, BacklogView::class.java) { it.isShown }
    private fun lines(): List<ReaderTextView> = ArrayList<ReaderTextView>().also { found ->
        fun look(view: View) {
            if (view is ReaderTextView && view.isShown && view.text.isNotEmpty()) found += view
            if (view is ViewGroup) for (at in 0 until view.childCount) look(view.getChildAt(at))
        }
        stream?.let(::look)
    }.sortedBy { at(it).top }

    /** The arrow fills the display with the lines, the newest at the foot where the line was, and brings the pad back. */
    @Test
    fun theArrowTakesTheLinesToTheTopAndBack() {
        start()
        assertNull("nothing to show yet", said(R.string.reader_expand_panel))
        reading()
        conversation()
        val alone = at(text())
        val pad = overlay.trackpad.single()
        assertNull(stream)
        openStream()
        assertTrue(ReaderSettings(activity).lowerStream)
        assertTrue("no pad is left: ${overlay.trackpad}", overlay.trackpad.isEmpty())
        assertTrue("the handle is at the top", at(handle()).top <= 2)
        val shown = lines()
        assertTrue("${shown.size} lines", shown.size > 3)
        val newest = shown.last()
        assertEquals("the newest is where it was", alone.top.toFloat(), at(newest).top.toFloat(), 2f)
        assertEquals(alone.left.toFloat(), at(newest).left.toFloat(), 2f)
        assertTrue("and a little larger", newest.textSize > shown[0].textSize * 1.1f && newest.textSize < shown[0].textSize * 1.4f)
        // The next line comes at the foot, and this one is one of the others.
        say(20, "着いた。")
        assertEquals("着いた。", lines().last().text.toString())
        assertEquals(1, lines().map { it.textSize }.count { it == lines().last().textSize })
        tap(said(R.string.reader_collapse_panel)!!)
        assertNull(stream)
        assertFalse(ReaderSettings(activity).lowerStream)
        assertTrue(text().isShown)
        assertTrue("the pad is back", overlay.trackpad.single().bottom >= pad.bottom - 2)
    }

    @Test
    fun theHandleIsDraggedToTheTopAndDownAgain() {
        start()
        reading()
        conversation()
        val before = overlay.trackpad.single()
        drag(handle(), -HEIGHT * .08f)
        assertNull("a small pull goes back", stream)
        assertEquals(before.bottom, overlay.trackpad.single().bottom, 1f)
        drag(handle(), -HEIGHT * .4f)
        assertNotNull(stream)
        assertTrue(at(handle()).top <= 2)
        // The strip under it is pulled as well: the display's own edge is too near the handle there.
        drag(TestSupport.find(root, TextView::class.java) { it.isShown && Regex("2,?143").containsMatchIn(it.text) }!!, HEIGHT * .4f)
        assertNull(stream)
        assertTrue(text().isShown)
        assertEquals(before.bottom, overlay.trackpad.single().bottom, 1f)
        drag(handle(), HEIGHT * .3f)
        assertFalse("down from there puts the line away", ReaderSettings(activity).lowerLine)
        tap(said(R.string.reader_expand_panel)!!)
        assertNotNull("the arrow goes to the top from anywhere", stream)
        // A game started later has it as it was left.
        second!!.stop()
        start()
        reading()
        assertNotNull(stream)
        assertTrue("with what was read before", lines().size > 1)
    }

    /** Lines read before are scrolled to; the next line brings the newest back, and a word opens beside itself. */
    @Test
    fun theLinesScrollAndTheNextOneIsShown() {
        installDictionary()
        start()
        reading()
        conversation(30)
        openStream()
        assertFalse(stream!!.scrolledBack)
        val x = WIDTH / 2f
        touch(MotionEvent.ACTION_DOWN, x, HEIGHT * .4f)
        for (step in 1..6) touch(MotionEvent.ACTION_MOVE, x, HEIGHT * (.4f + .06f * step))
        touch(MotionEvent.ACTION_UP, x, HEIGHT * .76f)
        settle()
        assertTrue(stream!!.scrolledBack)
        picture("stream-scrolled")
        say(40, "着いた。")
        assertFalse(stream!!.scrolledBack)
        assertEquals("着いた。", lines().last().text.toString())
        say(41, line.text)
        word("旅人", lines().last())
        val row = at(lines().last())
        val popup = at(popup())
        assertTrue("over the row: $popup and $row", popup.bottom <= row.bottom && popup.top >= 0)
        assertNotNull(lines().last().markedRange)
        picture("stream-word")
        say(42, "そうか。")
        assertFalse("the next line closes it", overlay.popupOpen)
    }

    /** The answers stand under the line they belong to, in the accent, and are lines like the others afterwards. */
    @Test
    fun theAnswersAreUnderTheLine() {
        start()
        reading()
        conversation(8)
        openStream()
        say(9, "行く\n戻る", "", TextLine.CHANNEL_CHOICE)
        val shown = lines()
        assertTrue(shown.last().text.contains("戻る"))
        assertTrue("the line is still the newest: ${shown.map { it.textSize }}", shown[shown.size - 2].textSize > shown[0].textSize * 1.1f)
        assertTrue(shown.last().currentTextColor != shown[shown.size - 2].currentTextColor)
        picture("stream-answers")
        say(10, "わかった。")
        assertEquals(1, lines().count { it.textSize == lines().last().textSize })
    }

    @Test
    fun theBacklogLiesOverTheLinesUpToTheHandle() {
        start()
        reading()
        conversation()
        openStream()
        second!!.setBacklog("g")
        settle()
        val view = TestSupport.find(root, BacklogView::class.java) { !overlayHas(it) }!!
        assertEquals(at(handle()).bottom.toFloat(), at(view).top.toFloat(), 2f)
        tap(handle())
        assertFalse(second!!.backlogShown)
        assertNotNull("the lines are still there", stream)
    }

    @Test
    fun minusAndPlusSizeTheTextInBothPlaces() {
        start()
        assertNull("no text yet", said(R.string.reader_text_larger))
        reading()
        conversation(30)
        openStream()
        fun size() = ReaderSettings(activity).fontSizeSp
        val before = size()
        val newest = lines().last().textSize
        val older = lines().first().textSize
        tap(said(R.string.reader_text_larger)!!)
        tap(said(R.string.reader_text_larger)!!)
        assertEquals(before + 4, size())
        assertTrue("the current line is larger", lines().last().textSize > newest)
        assertTrue("and those before it", lines().first().textSize > older)
        assertTrue("the current line is still at the foot: ${at(lines().last())}", at(lines().last()).bottom in at(key("Pause")).top - (24 * DENSITY).toInt()..at(key("Pause")).top)
        picture("stream-larger")

        // Scrolled back it stays among the same lines.
        val x = WIDTH / 2f
        touch(MotionEvent.ACTION_DOWN, x, HEIGHT * .4f)
        for (step in 1..6) touch(MotionEvent.ACTION_MOVE, x, HEIGHT * (.4f + .06f * step))
        touch(MotionEvent.ACTION_UP, x, HEIGHT * .76f)
        settle()
        tap(said(R.string.reader_text_larger)!!)
        assertTrue(stream!!.scrolledBack)
        tap(said(R.string.reader_text_smaller)!!)
        assertTrue(stream!!.scrolledBack)
        say(40, "君は旅人だろう？")
        tap(said(R.string.reader_collapse_panel)!!)
        val alone = text().textSize
        tap(said(R.string.reader_text_smaller)!!)
        assertEquals(before + 2, size())
        assertTrue("the line alone is smaller", text().textSize < alone)
        assertTrue("and still over the keys", at(text()).bottom <= at(key("Pause")).top)
        picture("line-sizes")

        ReaderSettings(activity).fontSizeSp = 100
        settle()
        assertEquals(64, size())
        assertFalse("no larger than that", said(R.string.reader_text_larger)!!.isEnabled)
        assertTrue(said(R.string.reader_text_smaller)!!.isEnabled)
        say(41, line.text)
        val scroller = generateSequence(text() as View) { it.parent as? View }.first { it is android.widget.ScrollView }
        assertTrue("a line too tall for the panel scrolls in it", scroller.canScrollVertically(1))
        assertTrue("which ends at the keys", at(scroller).bottom <= at(key("Pause")).top)
        assertTrue("and leaves the pad", overlay.trackpad.single().let { it.bottom - it.top } > 60 * DENSITY)
        picture("line-largest")
        tap(handle())
        assertNull("with the line put away there is nothing to size", said(R.string.reader_text_smaller))
    }

    private fun overlayHas(view: View) = generateSequence(view) { it.parent as? View }.any { it === overlay }

    @Test
    fun theBacklogSlidesOverTheLineAndLeavesThePad() {
        start()
        reading()
        second!!.setBacklog("g")
        settle()
        val view = TestSupport.find(root, BacklogView::class.java)!!
        val head = at(view).top
        assertTrue("$head", head in HEIGHT * 30 / 100..HEIGHT * 50 / 100)
        assertTrue("it ends at the keys", at(view).bottom <= at(key("Backlog")).top)
        val pad = overlay.trackpad.single()
        assertTrue("the pad is over it: ${pad.bottom} and $head", pad.bottom <= head && pad.bottom - pad.top > 60 * DENSITY)
        assertTrue(key("Backlog").isActivated)
        second!!.setBacklog(null)
        settle()
        assertNull(TestSupport.find(root, BacklogView::class.java))
        assertTrue(text().isShown)
    }

    @Test
    fun aMenuAskedForThereOpensThereAndTheControllerWorksIt() {
        val screen = start()
        reading()
        val open = menu(screen, 11)
        assertTrue(screen.sheetOpen)
        assertTrue("in that window", generateSequence(open.box as View) { it.parent as? View }.any { it === root })
        assertTrue("the window has not taken the focus", window.window!!.attributes.flags and android.view.WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE != 0)
        press(KeyEvent.KEYCODE_DPAD_DOWN)
        press(KeyEvent.KEYCODE_BUTTON_A)
        assertEquals(listOf("Quick menu"), pressed)
        assertFalse(screen.sheetOpen)
        menu(screen, 4)
        press(KeyEvent.KEYCODE_BUTTON_B)
        assertFalse(screen.sheetOpen)
        menu(screen, 4)
        press(KeyEvent.KEYCODE_BACK)
        assertFalse(screen.sheetOpen)
        assertEquals(listOf("Quick menu"), pressed)
    }

    /** The confirmations of the backlog and the reader's lists, which a window of no activity had no place for. */
    @Test
    fun theReadersPanelsOpenInThatWindowToo() {
        val screen = start()
        reading()
        var cleared = false
        SheetBuilder(screen.place!!).setTitle("Clear duplicates").setMessage("Remove 3 repeated lines?")
            .setPositiveButton("Clear") { _, _ -> cleared = true }.setNegativeButton("Cancel", null).show()
        settle()
        assertTrue(screen.sheetOpen)
        val dialogs = ShadowDialog.getShownDialogs().count { it.isShowing }
        assertEquals("no dialog of its own", 1, dialogs)
        tap(key("Clear"))
        assertTrue(cleared)
        assertFalse(screen.sheetOpen)
    }

    /** The strip has the session's figures and no keys: a card comes from a word's popup or the controller. */
    @Test
    fun theStripHasNothingButTheFigures() {
        start()
        reading()
        val figures = TestSupport.find(root, TextView::class.java) { it.isShown && Regex("2,?143").containsMatchIn(it.text) }!!
        assertEquals("the arrow, the figures, minus, plus and the pause button", 5, (figures.parent as ViewGroup).childCount)
        val said = TestSupport.allText(root)
        for (gone in listOf("Add card", "Replay audio")) assertFalse(said, said.contains(gone, true))
    }

    /** Only the button pauses the statistics: a thumb that rests on the figures changes nothing. */
    @Test
    fun theStatisticsArePausedByTheirButtonAlone() {
        start()
        reading()
        fun figures() = TestSupport.find(root, TextView::class.java) { it.isShown && Regex("2,?143").containsMatchIn(it.text) }!!
        fun button(said: String) = TestSupport.find(root, View::class.java) { it.isShown && it.contentDescription == said }
        assertFalse(figures().isClickable)
        val pause = button("Pause stats")!!
        assertTrue(pause.isClickable && pause.hasOnClickListeners())
        assertTrue("as big as a thumb needs", at(pause).width() >= 44 * DENSITY && at(pause).height() >= 43 * DENSITY)
        fun paused(now: Boolean) {
            ReaderSettings.fresh(activity).edit().putBoolean(ReaderSettings.KEY_STATS_PAUSED, now).commit()
            overlay.onActivityChanged()
            settle()
        }
        paused(true)
        assertTrue(figures().text.toString(), figures().text.startsWith("Stats paused"))
        assertNotNull(button("Resume stats"))
        picture("stats-paused")
        paused(false)
        assertFalse(figures().text.toString(), figures().text.startsWith("Stats paused"))
        assertNotNull(button("Pause stats"))
    }

    /** Why a card failed is answered by a touch, so it is asked where the touches are. */
    @Test
    fun aFailedCardIsToldOnTheDisplayThatIsTouched() {
        val screen = start()
        reading()
        val opened = ArrayList<android.content.Intent>()
        val reader = io.github.sommepo.furoshiki.reader.ui.ReaderHost(activity, { true }, place = { screen.place }, below = { opened.add(it) })
        assertTrue(reader.offerAnkiSetup("AnkiDroid is not connected yet. Open Anki setup and tap Connect."))
        settle()
        assertTrue(screen.sheetOpen)
        assertEquals("nothing over the game", 1, ShadowDialog.getShownDialogs().count { it.isShowing })
        picture("card-failed")
        tap(key("Open Anki setup"))
        assertFalse(screen.sheetOpen)
        assertEquals(io.github.sommepo.furoshiki.reader.ui.AnkiSetupActivity::class.java.name, opened.single().component?.className)
        assertNull("not over the game", shadowOf(activity).nextStartedActivity)
    }

    /** Text areas are drawn with a finger: the page is on the second display and gone once it is saved. */
    @Test
    fun theTextAreasAreSetOnTheDisplayThatIsTouched() {
        val screen = start()
        reading()
        var closed = 0
        var saved: io.github.sommepo.furoshiki.ocr.OcrGame? = null
        fun open() = io.github.sommepo.furoshiki.ocr.OcrSetup(
            activity, Bitmap.createBitmap(640, 360, Bitmap.Config.ARGB_8888).apply { eraseColor(Color.DKGRAY) },
            io.github.sommepo.furoshiki.ocr.OcrLayout(640, 360, android.graphics.Rect(0, 0, 640, 360)), io.github.sommepo.furoshiki.ocr.OcrGame(),
            read = { "読んだ" }, onSave = { saved = it }, onClosed = { closed++ },
            padLogic = object : io.github.sommepo.furoshiki.ocr.OcrPadLogic {
                override fun open() {}
                override fun step(input: io.github.sommepo.furoshiki.ocr.OcrPadInput, seconds: Float, aspect: Float, area: io.github.sommepo.furoshiki.ocr.OcrArea) = null
            },
            place = screen.place!!,
        ).also { it.show(); settle() }
        open()
        assertTrue(screen.sheetOpen)
        assertEquals("nothing over the game", 1, ShadowDialog.getShownDialogs().count { it.isShowing })
        picture("text-areas")
        tap(key("Save"))
        assertNotNull(saved)
        assertFalse(screen.sheetOpen)
        assertEquals(1, closed)
        val again = open()
        for (action in listOf(KeyEvent.ACTION_DOWN, KeyEvent.ACTION_UP)) again.sendKey(KeyEvent(action, KeyEvent.KEYCODE_BUTTON_B))
        settle()
        assertFalse("B leaves it", screen.sheetOpen)
        assertEquals(2, closed)
    }

    /** The window goes while a screen of the app's is there: made again, it is the trackpad without waiting for a line. */
    @Test
    fun theTrackpadIsBackWithTheWindow() {
        val screen = start()
        assertTrue(overlay.trackpad.isNotEmpty())
        screen.stop()
        assertFalse(HoverCursor.always)
        screen.start()
        settle()
        assertTrue(HoverCursor.always)
        assertTrue(overlay.trackpad.isNotEmpty())
    }

    /** A screen of the reader's on the second display is over once it, and what it led to, is gone. */
    @Test
    fun aScreenBelowIsOverOnceTheLastOneIsGone() {
        val display = activity.getSystemService(android.hardware.display.DisplayManager::class.java).displays.last().displayId
        var over = 0
        val main = shadowOf(android.os.Looper.getMainLooper())
        val screens = io.github.sommepo.furoshiki.reader.BelowScreens(activity, display) { over++ }
        assertTrue(screens.open(android.content.Intent(activity, Below::class.java)))
        val first = Robolectric.buildActivity(Below::class.java).setup()
        val next = Robolectric.buildActivity(Below::class.java).setup()
        main.idleFor(java.time.Duration.ofSeconds(20))
        first.pause().stop().destroy()
        main.idleFor(java.time.Duration.ofSeconds(1))
        assertEquals(0, over)
        screens.shutIfUnseen()
        assertEquals("one is still seen", 0, over)
        next.pause().stop().destroy()
        main.idleFor(java.time.Duration.ofSeconds(1))
        assertEquals(1, over)
        // One that never comes does not keep the game waiting.
        io.github.sommepo.furoshiki.reader.BelowScreens(activity, display) { over++ }.open(android.content.Intent(activity, Below::class.java))
        main.idleFor(java.time.Duration.ofSeconds(10))
        assertEquals(2, over)
    }

    /** Where Android leaves the focus below, that window has it and the game hears every button. */
    @Test
    fun theControllerIsPassedOnWhereAndroidKeepsTheFocusBelow() {
        val heard = ArrayList<Int>()
        val screen = start { it.padKeys = { event -> heard += event.keyCode; true } }
        fun takesFocus() = window.window!!.attributes.flags and android.view.WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE == 0
        assertFalse(takesFocus())
        screen.carries = true
        assertTrue(takesFocus())
        window.dispatchKeyEvent(KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BUTTON_A))
        window.dispatchKeyEvent(KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BACK))
        assertEquals(listOf(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BACK), heard)
        screen.carries = false
        assertFalse(takesFocus())
    }

    @Test
    fun theTitleStandsThereUntilTheGameRuns() {
        val screen = start { it.setCurtain("ステインズ・ゲート", "Loading") }
        assertTrue(TestSupport.allText(root).contains("LOADING"))
        screen.setCurtain(null)
        settle()
        assertFalse(TestSupport.allText(root).contains("LOADING"))
    }

    @Test
    fun aWordOfTheLineOpensItsPopupOverIt() {
        installDictionary()
        start()
        reading()
        word("旅人")
        val popup = popup()
        assertTrue("over the line: ${at(popup)} and ${at(text())}", at(popup).bottom <= at(text()).top + 2)
        assertTrue(at(popup).top >= 0)
        // A tap on the trackpad puts it away.
        tap(WIDTH - 12 * DENSITY, 12 * DENSITY)
        assertNull(TestSupport.find(root, LookupPopupView::class.java) { it.isShown })
    }

    private fun framed(view: ReaderTextView = text()) = view.cursorRange?.let { view.text.substring(it.first, it.last + 1) }

    private fun step(code: Int) {
        ReadMode.onKey(KeyEvent(KeyEvent.ACTION_DOWN, code), inGame = true)
        ReadMode.onKey(KeyEvent(KeyEvent.ACTION_UP, code), inGame = true)
        words()
    }

    /** The words are found off the main thread. */
    private fun words() = repeat(6) {
        Thread.sleep(60)
        settle()
    }

    /** With the setting on, the controller's word is the line's, in the line alone and among all lines. */
    @Test
    fun lookupModeWalksTheLine() {
        installDictionary()
        ReaderSettings.fresh(activity).edit().putString(ReaderSettings.KEY_READ_STEP_SKIP_RANK, "0").commit()
        val armedBefore = ReadMode.armed
        ReadMode.armed = { true }
        try {
            start()
            reading()
            ReadMode.start()
            words()
            assertEquals("off, it is the game's own text that is read", null, framed())
            assertFalse(ReadMode.reads(overlay))

            ReaderSettings(activity).readLower = true
            words()
            assertTrue(ReadMode.reads(overlay))
            assertEquals("the first new word", "君", framed())
            val first = popup()
            assertTrue("the popup lies over the line: ${at(first)}", at(first).bottom <= at(text()).top)
            step(KeyEvent.KEYCODE_DPAD_RIGHT)
            assertEquals("は", framed())
            step(KeyEvent.KEYCODE_DPAD_RIGHT)
            assertEquals("旅人", framed())
            assertTrue(popup().isShown)
            assertEquals(2..3, text().markedRange)
            picture("lookup-mode-line")
            step(KeyEvent.KEYCODE_DPAD_DOWN)
            assertTrue("a word of the second row: ${text().cursorRange}", text().cursorRange!!.first > 8)

            // Its row among all lines: the same word, framed there.
            conversation(6)
            words()
            step(KeyEvent.KEYCODE_DPAD_RIGHT)
            val word = framed()
            assertNotNull(word)
            openStream()
            words()
            assertEquals(word, framed(lines().last()))
            picture("lookup-mode-stream")
            // Another line: the cursor is in it.
            say(7, "旅人は見張る。")
            words()
            assertEquals("旅人", framed(lines().last()))
            assertTrue("and in no other", lines().dropLast(1).all { it.cursorRange == null })

            // Larger text keeps the word.
            step(KeyEvent.KEYCODE_DPAD_RIGHT)
            val kept = framed(lines().last())
            ReaderSettings(activity).fontSizeSp += 2
            words()
            assertEquals(kept, framed(lines().last()))

            // Put away, there is no line to read: the game's text has the controller again.
            ReaderSettings(activity).showLower(line = false, stream = false)
            words()
            assertFalse(ReadMode.reads(overlay))
            ReaderSettings(activity).lowerLine = true
            words()
            assertTrue(ReadMode.reads(overlay))
            assertEquals("旅人", framed())
            ReadMode.stop()
            settle()
            assertEquals(null, framed())
        } finally {
            ReadMode.stop()
            ReadMode.armed = armedBefore
        }
    }

    private fun pass(ms: Long) = shadowOf(android.os.Looper.getMainLooper()).idleFor(java.time.Duration.ofMillis(ms))

    /** Dim while the game has no text, lit by a touch and by the next line; a line that may still be there stays lit longer. */
    @Test
    fun theDisplayDimsWhileThereIsNoText() {
        start()
        overlay.onProfileStatus(io.github.sommepo.furoshiki.reader.ProfileStatus("g", true, 1, ""))
        settle()
        assertFalse(overlay.dimmed)
        pass(9_000)
        assertTrue("a film before the first line", overlay.dimmed)
        assertTrue("the keys can still be made out", (overlay.dims!!.foreground.alpha) in 1..230)
        tap(WIDTH / 2f, 40 * DENSITY)
        assertFalse(overlay.dimmed)
        pass(9_000)
        assertTrue(overlay.dimmed)
        reading()
        assertFalse(overlay.dimmed)
        assertEquals(0, overlay.dims!!.foreground.alpha)
        pass(30_000)
        assertFalse("nobody said that the line has gone", overlay.dimmed)
        pass(60_000)
        assertTrue(overlay.dimmed)
        second!!.setBacklog("g")
        settle()
        pass(120_000)
        assertFalse("the backlog is read", overlay.dimmed)
        second!!.setBacklog(null)
        settle()
        val menu = menu(second!!, 5)
        pass(120_000)
        assertFalse("a menu is open", overlay.dimmed)
        menu.dismiss()
        pass(120_000)
        assertTrue(overlay.dimmed)
        assertSame("behind the system's bars too", root, overlay.dims)
        ReaderSettings.fresh(activity).edit().putBoolean(ReaderSettings.KEY_LOWER_DIM, false).commit()
        overlay.onActivityChanged()
        pass(120_000)
        assertFalse("turned off in Settings", overlay.dimmed)
    }

    /** Pictures of every state in each theme. */
    @Test
    fun pictures() {
        if (System.getenv("READER_PREVIEW_DIR") == null) return
        installDictionary()
        val lines = listOf("朝の光が窓から差し込んでいる。", "どこへ行くつもりだ？", "北の町まで。三日はかかる。", "北の町まで。三日はかかる。", line.text)
        lines.forEachIndexed { at, text ->
            io.github.sommepo.furoshiki.reader.ReaderSession.database(activity).insertLine(
                "g", line.copy(text = text, ruby = if (at == 4) line.ruby else emptyList(), speaker = if (at == 0) "" else "声", timestamp = 1798000000000L + at * 9000),
                LineAccounting(text.length, false, at != 3, null),
            )
        }
        for (key in (System.getenv("READER_PREVIEW_THEMES") ?: "kon paper mono").split(' ')) {
            theme(key)
            pressed.clear()
            val screen = start { it.setCurtain("CHAOS;HEAD らぶChu☆Chu!", "Loading") }
            picture("$key-0-loading")
            screen.setCurtain(null)
            reading()
            picture("$key-1-line")
            word("旅人")
            popup()
            picture("$key-2-word")
            tap(WIDTH - 12 * DENSITY, 12 * DENSITY)
            tap(handle())
            picture("$key-3-collapsed")
            conversation()
            openStream()
            picture("$key-3-stream")
            tap(handle())
            second!!.setBacklog("g")
            TestSupport.await("the backlog") { TestSupport.allText(root).contains("北の町") }
            picture("$key-4-backlog")
            second!!.setBacklog(null)
            settle()
            menu(screen, 11).also { picture("$key-5-menu") }.dismiss()
            settle()
            menu(screen, 22).also { picture("$key-6-menu-long") }.dismiss()
            settle()
            SheetBuilder(screen.place!!).setTitle("Clear duplicates").setMessage("Remove 3 repeated lines?")
                .setPositiveButton("Clear") { _, _ -> }.setNegativeButton("Cancel", null).show()
            settle()
            picture("$key-7-question")
            press(KeyEvent.KEYCODE_BUTTON_B)
            pass(70_000)
            picture("$key-8-dim")
            screen.stop()
            second = null
        }
    }

    private fun word(word: String, view: ReaderTextView = text()) {
        val start = view.text.indexOf(word)
        val row = view.layout.getLineForOffset(start)
        val box = at(view)
        tap(
            box.left + view.totalPaddingLeft + view.layout.getPrimaryHorizontal(start) + view.paint.textSize / 2,
            box.top + view.totalPaddingTop + view.layout.getLineBaseline(row) - view.paint.textSize / 2,
        )
    }

    private fun popup(): LookupPopupView {
        TestSupport.await("the popup") { TestSupport.find(root, LookupPopupView::class.java) { it.isShown } != null }
        settle()
        return TestSupport.find(root, LookupPopupView::class.java) { it.isShown }!!
    }

    private fun installDictionary() {
        val store = DictionaryStore.get(activity)
        if (store.database.hasEnabledDictionaries()) return
        val zip = File(activity.cacheDir, "test-dict.zip")
        ZipOutputStream(zip.outputStream()).use { out ->
            out.putNextEntry(ZipEntry("index.json"))
            out.write("""{"title":"Test Dict","revision":"1","format":3}""".toByteArray())
            out.closeEntry()
            out.putNextEntry(ZipEntry("term_bank_1.json"))
            out.write(
                """[["見張る","みはる","v5","v5",10,["to keep watch","to stand guard"],1,""],
                    ["旅人","たびびと","n","",5,["traveller","wanderer","pilgrim"],3,""],
                    ["旅","たび","n","",4,["travel","trip","journey"],4,""],
                    ["君","きみ","pn","",5,["you","buddy"],5,""]]""".toByteArray()
            )
            out.closeEntry()
        }
        DictionaryImporter(store.database).import(zip)
    }

    private companion object {
        const val WIDTH = 1240
        const val HEIGHT = 1080
        const val DENSITY = 2.3f

        /** Display.TYPE_EXTERNAL, which the SDK hides. */
        const val TYPE_EXTERNAL = 2
    }
}
