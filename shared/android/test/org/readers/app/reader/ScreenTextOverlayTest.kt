// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.app.Activity
import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.os.Looper
import android.view.KeyEvent
import android.os.SystemClock
import android.view.MotionEvent
import android.text.Spanned
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.ImageButton
import android.widget.TextView
import androidx.preference.PreferenceManager
import java.io.File
import java.time.Duration
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import org.readers.app.reader.dict.DictionaryImporter
import org.readers.app.reader.dict.DictionaryStore
import org.readers.app.reader.mining.CardMedia
import org.readers.app.reader.mining.Miner
import org.readers.app.reader.mining.WordAudio
import org.readers.app.reader.model.ScreenLayout
import org.readers.app.reader.model.TextLine
import org.readers.app.reader.cursor.ReadMode
import org.readers.app.reader.screen.Area
import org.readers.app.reader.screen.ScreenGeometry
import org.readers.app.reader.stats.LineAccounting
import org.readers.app.reader.stats.ReadingCounters
import org.readers.app.reader.ui.AudioPromptView
import org.readers.app.reader.ui.LookupLayer
import org.readers.app.reader.ui.PopupKeys
import org.readers.app.reader.ui.LookupPopupView
import org.readers.app.reader.ui.ReaderHost
import org.readers.app.reader.ui.ReaderOverlay
import org.readers.app.reader.ui.ReaderTextView
import org.readers.app.reader.ui.ScreenTextLayer
import org.readers.app.reader.ui.WordMarkLook
import org.readers.app.reader.cursor.HoverCursor
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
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
import org.robolectric.shadows.ShadowToast

/**
 * The game's own text as something to tap: the real overlay views over a stand-in for the game
 * picture, driven by real touch events. A tap on a character of the game's text box looks up
 * the word that starts there; nothing that begins inside the box reaches the game; everything
 * else does.
 *
 * The stand-in draws made-up text at the positions a game would report, so the pictures
 * kept with READER_PREVIEW_DIR show whether the mark lands on the word.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(qualifiers = "w834dp-h469dp-369dpi") // an AYN Thor's upper display: 1920x1080
class ScreenTextOverlayTest {
    private lateinit var activity: Activity
    private lateinit var root: FrameLayout
    private lateinit var overlay: ReaderOverlay
    private lateinit var layer: ScreenTextLayer
    private var gameTaps = 0
    private var goneOn = 0
    private val picked = mutableListOf<Int>()
    private var canPick = true

    private val host = object : ReaderOverlay.Host {
        override fun openBacklog() {}
        override fun openStatistics() {}
        override fun openSettings() {}
        override fun openDictionaries() {}
        override fun openAnkiSetup() {}
        override fun chooseCardAudio() {}
        override fun hasSecondaryScreen() = false
        override fun goOn() {
            goneOn++
        }
        override fun pickAnswer(answer: Int): Boolean {
            picked.add(answer)
            return canPick
        }
    }

    // The picture large on the left, a trackpad area small beside it.
    private val topArea = Area(0f, 115f, 1416f, 965f)
    private val bottomArea = Area(1416f, 115f, 1920f, 493f)
    private val geometry = ScreenGeometry(1920, 1080, listOf(topArea), listOf(bottomArea))

    private val text = "今日は良い天気だ\n散歩に行こう"
    private val line = TextLine(
        sequence = 7, frame = 1, audioPosition = 0, channel = "dialogue", speaker = "",
        text = text, ruby = emptyList(), sourceId = "made-up", meta = emptyMap(), timestamp = 1,
        window = "w"
    )
    private val presented = PresentedLine(line, LineAccounting(14, false, true, 1), 7)

    /** Two rows from x 40, 16 pixels a character, at y 191 and 217: a message window. */
    private val layout = ScreenLayout.fromJson(
        buildString {
            append("""{"window":"w","seq":7,"space":[400,240],"box":[0,179,400,61],"glyphs":[""")
            var x = 40
            var y = 191
            text.forEachIndexed { i, c ->
                if (i > 0) append(',')
                if (c == '\n') {
                    append("null")
                    x = 40
                    y += 26
                } else {
                    append("[$x,$y,16,21]")
                    x += 16
                }
            }
            append("]}")
        }
    )!!

    private fun scaleX(x: Float) = topArea.left + x * topArea.width / 400f
    private fun scaleY(y: Float) = topArea.top + y * topArea.height / 240f

    /** Centre of the character at [offset] of the text, where the game draws it. */
    private fun centreOf(offset: Int): Pair<Float, Float> {
        val cell = layout.cells[offset]!!
        return scaleX(cell.x + cell.width / 2) to scaleY(cell.y + cell.height / 2)
    }

    /** Draws what the game would: a text box with the text at its reported positions. */
    private inner class GamePicture(context: Context) : View(context) {
        private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
        var showText = true

        override fun onDraw(canvas: Canvas) {
            canvas.drawColor(0xFF2B3A4A.toInt())
            paint.color = 0xFF10151B.toInt()
            canvas.drawRect(bottomArea.left, bottomArea.top, bottomArea.right, bottomArea.bottom, paint)
            if (!showText) return
            paint.color = 0xFFF2F2EE.toInt()
            canvas.drawRect(scaleX(8f), scaleY(180f), scaleX(392f), scaleY(240f), paint)
            paint.color = 0xFF3A0A0A.toInt()
            paint.textSize = topArea.height / 240f * 15f
            TestSupport.previewFont()?.let { paint.typeface = it }
            text.forEachIndexed { i, c ->
                val cell = layout.cells[i] ?: return@forEachIndexed
                canvas.drawText(c.toString(), scaleX(cell.x + 0.5f), scaleY(cell.y + 16f), paint)
            }
        }
    }

    private lateinit var game: GamePicture

    @Before
    fun setUp() {
        // Every test has its own data directory; a dictionary store left by another test class
        // would point at files that are gone, or at that class's dictionary.
        TestSupport.resetStores()
        WordAudio.fetcher = { null } // no recordings from the network
        activity = Robolectric.buildActivity(Activity::class.java).setup().get()
        // The tests before touch play's own are of the reader's taps alone.
        PreferenceManager.getDefaultSharedPreferences(activity).edit()
            .putBoolean(ReaderSettings.KEY_TOUCH_PLAY, false).commit()
        activity.setTheme(com.google.android.material.R.style.Theme_Material3_DayNight_NoActionBar)
        root = FrameLayout(activity)
        game = GamePicture(activity).apply { setOnClickListener { gameTaps++ } }
        root.addView(game, FrameLayout.LayoutParams(-1, -1))
        overlay = ReaderOverlay(activity, host, secondary = false).also { it.gameSurface = game }
        root.addView(overlay)
        activity.setContentView(root, ViewGroup.LayoutParams(1920, 1080))
        layer = TestSupport.find(root, ScreenTextLayer::class.java)!!
        layer.geometrySource = { geometry }
        layout()
    }

    @After
    fun tearDown() {
        anki?.close()
        // A popup left open would answer the next test's keys until its view is collected.
        while (PopupKeys.close()) Unit
        root.removeAllViews() // else this overlay answers lookup mode in the tests after it
        Miner.forget()
        Miner.mediaOverride = null
        runningGame("")
        ReaderSession.screen.clear()
        TestSupport.resetStores()
    }

    private fun layout() {
        repeat(2) {
            TestSupport.idle()
            TestSupport.applyFont(root)
            root.measure(
                View.MeasureSpec.makeMeasureSpec(1920, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(1080, View.MeasureSpec.EXACTLY)
            )
            root.layout(0, 0, 1920, 1080)
        }
    }

    /** The game shows the line: its text arrives, then where it is. */
    private fun showInGame() {
        overlay.onLine(presented)
        ReaderSession.screen.adoptLine(presented)
        ReaderSession.screen.applyLayout(layout)
        overlay.onScreenTextChanged()
        layout()
    }

    private fun tap(x: Float, y: Float) {
        val now = SystemClock.uptimeMillis()
        val down = MotionEvent.obtain(now, now, MotionEvent.ACTION_DOWN, x, y, 0)
        val up = MotionEvent.obtain(now, now + 40, MotionEvent.ACTION_UP, x, y, 0)
        root.dispatchTouchEvent(down)
        root.dispatchTouchEvent(up)
        down.recycle()
        up.recycle()
        TestSupport.idle()
    }

    /** [more] is further rows for the term bank, each starting with a comma. */
    private fun installDictionary(more: String = "") {
        val store = DictionaryStore.get(activity)
        val zip = File(activity.cacheDir, "screen-dict.zip")
        ZipOutputStream(zip.outputStream()).use { out ->
            out.putNextEntry(ZipEntry("index.json"))
            out.write("""{"title":"Test Dict","revision":"1","format":3}""".toByteArray())
            out.closeEntry()
            out.putNextEntry(ZipEntry("term_bank_1.json"))
            out.write(
                """[["天気","てんき","n","",10,["weather"],1,""],
                    ["散歩","さんぽ","n vs","vs",9,["walk","stroll"],2,""],
                    ["行く","いく","v5","v5",8,["to go"],3,""],
                    ["今日","きょう","n","",7,["today"],4,""],
                    ["良い","よい","adj-i","adj-i",6,["good"],5,""]$more]""".toByteArray()
            )
            out.closeEntry()
        }
        DictionaryImporter(store.database).import(zip)
    }

    private fun popup(): LookupPopupView = TestSupport.find(root, LookupPopupView::class.java)!!

    private fun awaitPopup(containing: String): LookupPopupView {
        TestSupport.await("the popup to show $containing") {
            popup().visibility == View.VISIBLE && TestSupport.allText(popup()).contains(containing)
        }
        layout()
        return popup()
    }

    /** The layer alone, drawn once its mark has finished fading in (the glide takes frames 50 ms apart). */
    private fun drawnLayer(): Bitmap {
        val bitmap = Bitmap.createBitmap(layer.width, layer.height, Bitmap.Config.ARGB_8888)
        repeat(40) {
            shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(50))
            bitmap.eraseColor(0)
            layer.draw(Canvas(bitmap))
        }
        return bitmap
    }

    /** [actual] is [expected], opaque or nearly, give or take a little on each channel. */
    private fun assertNear(expected: Int, actual: Int) {
        val close = Color.alpha(actual) >= 0xF0 &&
            listOf(Color::red, Color::green, Color::blue).all { kotlin.math.abs(it(expected) - it(actual)) <= 8 }
        assertTrue("expected #%08X, drawn #%08X".format(expected, actual), close)
    }

    /** The text panel: the overlay's own child the line is in. */
    private fun panel(): View {
        var current: View = TestSupport.find(root, ReaderTextView::class.java)!!
        while (current.parent !is ReaderOverlay) current = current.parent as View
        return current
    }

    @Test
    fun lookupModeFindsTheTextWhereThePictureIsNow() {
        // The texts were placed while the picture stood lower (the screen turned with the game in
        // the background); since then it has come back where it is, with nothing placing them again.
        val lower = ScreenGeometry(1920, 1080, listOf(Area(0f, 400f, 1416f, 1080f)), listOf(bottomArea))
        var now = lower
        layer.geometrySource = { now }
        installDictionary()
        showInGame()
        now = geometry

        val armedBefore = ReadMode.armed
        val choicesBefore = ReadMode.choicesUp
        ReadMode.armed = { true }
        ReadMode.choicesUp = { false }
        try {
            ReadMode.start()
            TestSupport.await("lookup mode to mark a word") { layer.marks.isNotEmpty() }
            val popup = awaitPopup("today")
            // The word in hand is marked where the game draws it now: 今日 in the first row.
            val mark = layer.marks.single()
            assertEquals(scaleY(191f), mark.top, 0.5f)
            assertEquals(scaleY(212f), mark.bottom, 0.5f)
            val nextTo = (popup.bottom <= mark.top && mark.top - popup.bottom < 40) ||
                (popup.top >= mark.bottom && popup.top - mark.bottom < 40)
            assertTrue("popup (${popup.top} to ${popup.bottom}) is next to the word (${mark.top} to ${mark.bottom})", nextTo)
        } finally {
            ReadMode.stop()
            ReadMode.armed = armedBefore
            ReadMode.choicesUp = choicesBefore
        }
    }

    @Test
    fun tappingAWordInTheGamesOwnTextLooksItUp() {
        installDictionary()
        showInGame()

        // Nothing of the reader is on screen: no panel, no marks.
        assertEquals(View.GONE, panel().visibility)
        assertEquals(View.GONE, popup().visibility)
        assertTrue(layer.marks.isEmpty())
        TestSupport.snapshot(root, 1920, 1080, "screen-text-idle")

        // 天気 starts at offset 5.
        val (x, y) = centreOf(5)
        tap(x, y)
        val popup = awaitPopup("天気")
        TestSupport.snapshot(root, 1920, 1080, "screen-text-lookup")
        val shown = TestSupport.allText(popup)
        assertTrue(shown, shown.contains("てんき"))
        assertTrue(shown, shown.contains("weather"))
        assertEquals("looking a word up must not touch the game", 0, gameTaps)

        // The word is marked where the game draws it: the cells of 天 and 気.
        val mark = layer.marks.single()
        assertEquals(scaleX(120f), mark.left, 0.5f)
        assertEquals(scaleX(152f), mark.right, 0.5f)
        assertEquals(scaleY(191f), mark.top, 0.5f)
        assertEquals(scaleY(212f), mark.bottom, 0.5f)
        // However the mark is drawn, it is the same mark: a frame, a line, a stroke, or nothing at all.
        layer.markStyle = ReaderSettings.WORD_MARK_OUTLINE
        TestSupport.snapshot(root, 1920, 1080, "screen-text-lookup-outline")
        // An underline in the colour chosen, under the word and nowhere over it.
        val middle = ((mark.left + mark.right) / 2).toInt()
        layer.markStyle = ReaderSettings.WORD_MARK_UNDERLINE
        layer.markColour = "cyan"
        var drawn = drawnLayer()
        TestSupport.snapshot(root, 1920, 1080, "screen-text-lookup-underline")
        assertNear(WordMarkLook.COLOURS.getValue("cyan"), drawn.getPixel(middle, (mark.bottom + 3 * density).toInt()))
        assertEquals(0, Color.alpha(drawn.getPixel(middle, ((mark.top + mark.bottom) / 2).toInt())))
        // A marker's stroke over the lower part of the word, half seen through.
        layer.markStyle = ReaderSettings.WORD_MARK_MARKER
        layer.markColour = "pink"
        drawn = drawnLayer()
        TestSupport.snapshot(root, 1920, 1080, "screen-text-lookup-marker")
        val stroke = drawn.getPixel(middle, (mark.top + mark.height * 0.8f).toInt())
        assertTrue("half seen through: ${Color.alpha(stroke)}", Color.alpha(stroke) in 0x70..0x90)
        assertEquals(0, Color.alpha(drawn.getPixel(middle, (mark.top + mark.height * 0.3f).toInt())))
        layer.markColour = ReaderSettings.WORD_MARK_COLOUR_DEFAULT
        layer.markStyle = ReaderSettings.WORD_MARK_NONE
        TestSupport.snapshot(root, 1920, 1080, "screen-text-lookup-unmarked")
        assertEquals(mark, layer.marks.single())
        layer.markStyle = ReaderSettings.WORD_MARK_HIGHLIGHT

        // The popup is on screen, right next to the word: just above or just below its row.
        assertTrue("popup on screen", popup.top >= 0 && popup.bottom <= 1080)

        val nextTo = (popup.bottom <= mark.top && mark.top - popup.bottom < 40) ||

            (popup.top >= mark.bottom && popup.top - mark.bottom < 40)

        assertTrue("popup (${popup.top} to ${popup.bottom}) is next to the word (${mark.top} to ${mark.bottom})", nextTo)
        assertEquals("the panel stays away", View.GONE, panel().visibility)
    }

    @Test
    fun aConjugatedWordIsFoundFromItsFirstCharacter() {
        installDictionary()
        showInGame()
        val (x, y) = centreOf(12) // 行 of 行こう
        tap(x, y)
        val shown = TestSupport.allText(awaitPopup("行く"))
        assertTrue(shown, shown.contains("to go"))
        assertEquals(3, layer.marks.single().let { ((it.right - it.left) / (scaleX(16f) - scaleX(0f)) + 0.5f).toInt() })
    }

    @Test
    fun theTextBoxIsSafeAndTheRestOfTheScreenIsTheGames() {
        installDictionary()
        showInGame()

        // In the text box, right of the first row: not a character, and not the game either.
        tap(scaleX(300f), scaleY(201f))
        assertEquals(0, gameTaps)
        assertEquals(View.GONE, popup().visibility)
        // Left of the last row, still in the box. (On a character a lookup would start, and
        // its popup, arriving whenever the lookup is done, would take the taps that follow.)
        tap(scaleX(10f), scaleY(228f))
        assertEquals(0, gameTaps)
        assertEquals(View.GONE, popup().visibility)

        // Above the box, and on the other screen: the game.
        tap(scaleX(200f), scaleY(100f))
        assertEquals(1, gameTaps)
        tap(bottomArea.left + 100f, bottomArea.top + 100f)
        assertEquals(2, gameTaps)
    }

    // ---- Touch play ----

    private val answers = "はい\nいいえ\nもう一度"
    private val choiceLine = TextLine(
        sequence = 8, frame = 2, audioPosition = 0, channel = "choice", speaker = "",
        text = answers, ruby = emptyList(), sourceId = "made-up-choice", meta = emptyMap(),
        timestamp = 2, window = "choice"
    )
    private val choice = PresentedLine(choiceLine, LineAccounting(7, false, true, 1), 8)

    /** The three answers one under the other in the middle of the picture, 16 a character. */
    private val choiceLayout = ScreenLayout.fromJson(
        buildString {
            append("""{"window":"choice","seq":8,"space":[400,240],"glyphs":[""")
            var x = 150
            var y = 60
            answers.forEachIndexed { i, c ->
                if (i > 0) append(',')
                if (c == '\n') {
                    append("null")
                    x = 150
                    y += 30
                } else {
                    append("[$x,$y,16,21]")
                    x += 16
                }
            }
            append("]}")
        }
    )!!

    private fun touchPlay(gameTakesTouch: Boolean = false, said: Boolean = true) {
        layer.touchPlay = true
        layer.touchMode = {
            when {
                !said -> ""
                gameTakesTouch -> ReaderCatalog.TOUCH_GAME
                else -> ReaderCatalog.TOUCH_PRESS
            }
        }
    }

    private fun showChoice() {
        overlay.onLine(choice)
        ReaderSession.screen.adoptLine(choice)
        ReaderSession.screen.applyLayout(choiceLayout)
        overlay.onScreenTextChanged()
        layout()
    }

    private fun press(x: Float, y: Float, millis: Long) {
        val now = SystemClock.uptimeMillis()
        val down = MotionEvent.obtain(now, now, MotionEvent.ACTION_DOWN, x, y, 0)
        val up = MotionEvent.obtain(now, now + millis, MotionEvent.ACTION_UP, x, y, 0)
        root.dispatchTouchEvent(down)
        root.dispatchTouchEvent(up)
        down.recycle()
        up.recycle()
        TestSupport.idle()
    }

    /** The centre of character [index] of the choice's text. */
    private fun answerCentre(index: Int): Pair<Float, Float> {
        val cell = choiceLayout.cells[index]!!
        return scaleX(cell.x + cell.width / 2) to scaleY(cell.y + cell.height / 2)
    }

    @Test
    fun touchPlayATapOnThePictureOrBesideTheTextGoesOnAndAWordIsStillLookedUp() {
        installDictionary()
        touchPlay()
        showInGame()
        tap(scaleX(200f), scaleY(100f)) // above the box
        assertEquals(1, goneOn)
        assertEquals("the game gets no touch of its own", 0, gameTaps)
        tap(scaleX(300f), scaleY(201f)) // in the box, right of the first row
        assertEquals(2, goneOn)
        val (x, y) = centreOf(0)
        tap(x, y)
        awaitPopup("今日")
        assertEquals(2, goneOn)
        // With the popup open a tap puts it away, and only that.
        tap(scaleX(200f), scaleY(100f))
        assertEquals(View.GONE, popup().visibility)
        assertEquals(2, goneOn)
        tap(scaleX(200f), scaleY(100f))
        assertEquals(3, goneOn)
    }

    @Test
    fun aGameWithAMouseGetsTheTapsBesideTheWordsAndAWordIsStillLookedUp() {
        installDictionary()
        showInGame()
        tap(scaleX(300f), scaleY(201f)) // in the box, right of the first row
        assertEquals("only for a game with a mouse", 0, gameTaps)
        overlay.gameHasMouse = true
        tap(scaleX(300f), scaleY(201f))
        assertEquals(1, gameTaps)
        val (x, y) = centreOf(0)
        tap(x, y)
        awaitPopup("今日")
        assertEquals(1, gameTaps)
        // With the popup open the tap puts it away, and only that.
        tap(scaleX(300f), scaleY(201f))
        assertEquals(View.GONE, popup().visibility)
        assertEquals(1, gameTaps)
    }

    @Test
    fun aGameWhoseAnswersAreClickedGetsEveryTapOnAnAnswerAndAHeldFingerLooksItUp() {
        installDictionary(""",["はい","はい","int","",5,["yes"],6,""]""")
        val presses = ArrayList<Triple<Boolean, Float, Float>>()
        val before = HoverCursor.gameMouse
        HoverCursor.gameMouse = object : HoverCursor.GameMouse {
            override fun moveTo(x: Float, y: Float) {}
            override fun button(right: Boolean, down: Boolean, x: Float, y: Float) {
                assertEquals(false, right)
                presses.add(Triple(down, x, y))
            }
        }
        try {
            showInGame()
            overlay.answersTakeClicks = true
            tap(scaleX(300f), scaleY(201f)) // in the story's box, right of the first row
            assertEquals("beside the story's words", 0, presses.size + gameTaps)
            showChoice()
            fun clicksAt(x: Float, y: Float, millis: Long = 40) {
                presses.clear()
                press(x, y, millis)
                shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(200)) // the button is held a moment
                assertEquals(listOf(Triple(true, x, y), Triple(false, x, y)), presses)
                assertEquals(View.GONE, popup().visibility)
            }
            // On a word, and beside the shortest answer, where a longer one still has characters.
            val (wordX, wordY) = answerCentre(0)
            clicksAt(wordX, wordY)
            val rows = answers.split('\n')
            val row = rows.indexOf(rows.minBy { it.length })
            val besideX = scaleX(150f + 16f * rows.maxOf { it.length } - 4f)
            val besideY = scaleY(60f + 30f * row + 10f)
            clicksAt(besideX, besideY)
            clicksAt(besideX, besideY, 800)
            // A held finger looks the word up and clicks nothing.
            presses.clear()
            press(wordX, wordY, 800)
            awaitPopup("yes")
            assertEquals(0, presses.size)
            // With the popup open a tap on the answer still picks it.
            clicksAt(wordX, wordY)
            assertEquals("only through the mouse", 0, gameTaps)
        } finally {
            HoverCursor.gameMouse = before
        }
    }

    @Test
    fun touchPlayATapOnAnAnswerPicksItAndAHeldFingerLooksItUp() {
        installDictionary(""",["はい","はい","int","",5,["yes"],6,""]""")
        touchPlay()
        showInGame()
        showChoice()
        val (x1, y1) = answerCentre(0) // は of はい
        tap(x1, y1)
        val (x3, y3) = answerCentre(answers.indexOf('一'))
        tap(x3, y3)
        assertEquals(listOf(0, 2), picked)
        assertEquals(0, goneOn)
        assertEquals(0, gameTaps)
        // In the choice's box beside an answer: neither goes on (yes would pick whatever is
        // lit) nor picks.
        tap(scaleX(208f), scaleY(70f)) // right of はい, under the width of もう一度
        assertEquals(listOf(0, 2), picked)
        assertEquals(0, goneOn)
        // Beside the answers a tap would confirm whatever is lit: it does nothing.
        tap(scaleX(200f), scaleY(20f))
        tap(scaleX(10f), scaleY(150f))
        assertEquals(0, goneOn)
        assertEquals(0, gameTaps)
        // Held: the word.
        press(x1, y1, 800)
        awaitPopup("はい")
        assertEquals(listOf(0, 2), picked)
        // A game whose profile does not know the cursor: the player is told.
        tap(scaleX(10f), scaleY(150f)) // closes the popup (away from where it stands)
        assertEquals(View.GONE, popup().visibility)
        assertEquals(listOf(0, 2), picked)
        canPick = false
        val (x2, y2) = answerCentre(answers.indexOf('い', 3))
        tap(x2, y2)
        assertEquals(listOf(0, 2, 1), picked)
        assertTrue(ShadowToast.getTextOfLatestToast().toString().contains("On-screen buttons"))
    }

    @Test
    fun aLookupInAChoiceStopsAtItsAnswer() {
        installDictionary(""",["はい","はい","int","",5,["yes"],6,""],["廃位","はいい","n","",9,["dethronement"],7,""]""")
        touchPlay()
        showInGame()
        showChoice()
        val (x, y) = answerCentre(0)
        press(x, y, 800)
        val popup = awaitPopup("yes")
        assertFalse(TestSupport.allText(popup).contains("dethronement"))
    }

    @Test
    fun lookupModeMakesAnAnswersWordNoLongerThanTheAnswer() {
        installDictionary(""",["はい","はい","int","",5,["yes"],6,""],["は","は","prt","",5,["topic"],8,""],["い","い","n","",5,["stomach"],9,""],["廃位","はいい","n","",9,["dethronement"],7,""]""")
        showInGame()
        showChoice()
        val armedBefore = ReadMode.armed
        val choicesBefore = ReadMode.choicesUp
        ReadMode.armed = { true }
        ReadMode.choicesUp = { false }
        try {
            ReadMode.start()
            TestSupport.await("lookup mode to mark a word") { layer.marks.isNotEmpty() }
            // The choice stands above the message: three rows up to はい, two cells wide. The other
            // answers are not in the dictionary and get no mark; this one follows its lookup.
            repeat(3) { overlay.onReadKey(ReadMode.Key.UP) }
            TestSupport.await("the mark on はい") { layer.marks.singleOrNull()?.top == scaleY(60f) }
            assertEquals(scaleX(150f), layer.marks.single().left, 0.5f)
            assertEquals(scaleX(182f), layer.marks.single().right, 0.5f)
            // Longer changes nothing at the answer's end, so shorter leaves は alone.
            overlay.onReadKey(ReadMode.Key.LONGER)
            overlay.onReadKey(ReadMode.Key.SHORTER)
            TestSupport.await("the mark on は alone") { layer.marks.singleOrNull()?.right == scaleX(166f) }
            // Longer again and without its first character: い, and then はい once more. No further back
            // than the answer's start.
            overlay.onReadKey(ReadMode.Key.LONGER)
            overlay.onReadKey(ReadMode.Key.START_AFTER)
            TestSupport.await("the mark on い alone") { layer.marks.singleOrNull()?.left == scaleX(166f) }
            repeat(2) { overlay.onReadKey(ReadMode.Key.START_BEFORE) }
            TestSupport.await("the mark on はい") { layer.marks.singleOrNull()?.let { it.left < scaleX(151f) && it.right > scaleX(181f) } == true }
        } finally {
            ReadMode.stop()
            ReadMode.armed = armedBefore
            ReadMode.choicesUp = choicesBefore
        }
    }

    /** Lookup mode, started over the game's text, for the length of [body]. */
    private fun inLookupMode(body: () -> Unit) {
        val armedBefore = ReadMode.armed
        val choicesBefore = ReadMode.choicesUp
        ReadMode.armed = { true }
        ReadMode.choicesUp = { false }
        // The popup stays up for as long as a test waits.
        PreferenceManager.getDefaultSharedPreferences(activity).edit().putInt(ReaderSettings.KEY_POPUP_AUTOHIDE, 0).commit()
        try {
            ReadMode.start()
            TestSupport.await("lookup mode to mark a word") { layer.marks.isNotEmpty() }
            body()
        } finally {
            ReadMode.stop()
            ReadMode.armed = armedBefore
            ReadMode.choicesUp = choicesBefore
        }
    }

    private fun leave(ms: Long) {
        shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(ms))
        TestSupport.idle()
        Thread.sleep(150) // the count is written on the lookups' own thread
    }

    /** The words counted as looked up, and how often. */
    private fun counted(): Map<String, Int> =
        ReaderSession.database(activity).oftenLookedUp(1, 100).associate { it.expression to it.count }

    @Test
    fun southClosesThePopupInLookupModeAndOnlyTheNextPressIsTheGames() {
        installDictionary()
        showInGame()
        fun south(action: Int) = ReadMode.onKey(KeyEvent(action, KeyEvent.KEYCODE_BUTTON_A), inGame = true)
        inLookupMode {
            TestSupport.await("the popup of the word it waits on") { PopupKeys.isOpen }
            assertTrue("the press that closes the popup", south(KeyEvent.ACTION_DOWN))
            assertFalse(PopupKeys.isOpen)
            assertTrue("still held", south(KeyEvent.ACTION_DOWN))
            assertTrue("let go", south(KeyEvent.ACTION_UP))
            leave(1000)
            assertFalse("the popup stays closed", PopupKeys.isOpen)
            assertTrue(ReadMode.active)
            assertFalse("the next press is the game's", south(KeyEvent.ACTION_DOWN))
            assertFalse(south(KeyEvent.ACTION_UP))
        }
    }

    @Test
    fun lookupModeCountsAWordMovedToAndNotTheOneItWaitsOn() {
        installDictionary()
        showInGame()
        inLookupMode {
            // The word it put itself on, however long the line is read.
            leave(10 * LookupLayer.COUNT_STEPPED_AFTER_MS)
            assertEquals(emptyMap<String, Int>(), counted())
            val first = layer.marks.first().left
            repeat(2) { overlay.onReadKey(ReadMode.Key.RIGHT) } // over は, which has no entry, to 良い
            TestSupport.await("the next word's mark") { layer.marks.isNotEmpty() && layer.marks.first().left != first }
            leave(LookupLayer.COUNT_AFTER_MS)
            assertEquals("passing by", emptyMap<String, Int>(), counted())
            leave(LookupLayer.COUNT_STEPPED_AFTER_MS)
            TestSupport.await("the word moved to, counted") { counted() == mapOf("良い" to 1) }
        }
    }

    @Test
    fun lookupModeCountsTheWordItWaitsOnWhenItsPopupIsUsed() {
        installDictionary()
        showInGame()
        inLookupMode {
            leave(LookupLayer.COUNT_STEPPED_AFTER_MS)
            assertEquals(emptyMap<String, Int>(), counted())
            overlay.onReadScroll(40)
            TestSupport.await("the word whose popup was scrolled, counted") { counted() == mapOf("今日" to 1) }
        }
    }

    @Test
    fun anIgnoredWordIsNotUnknownInLookupMode() {
        useAnki() // with no cards: every word is new
        installDictionary()
        showInGame()
        // The deck is read once a word was asked about.
        centreOf(5).let { (x, y) -> tap(x, y) }
        awaitPopup("weather")
        TestSupport.await("the mark of a word not in Anki") { markedUnknown("天気") }
        tap(5f, 5f)
        val settings = ReaderSettings(activity)
        inLookupMode { assertEquals("the first new word, 今日", scaleX(40f), layer.marks.first().left, 0.5f) }
        val today = org.readers.app.reader.store.LookedUpWord("今日", "きょう", 0)
        settings.setIgnored(today, true)
        inLookupMode { assertEquals("the next new word, 良い", scaleX(88f), layer.marks.first().left, 0.5f) }
        settings.setIgnored(today, false)
        assertTrue(settings.ignoredWords.isEmpty())
        inLookupMode { assertEquals("今日 again", scaleX(40f), layer.marks.first().left, 0.5f) }
    }

    @Test
    fun theWordsLookedUpMostAreSiftedToVocabulary() {
        installDictionary(""",["は","は","prt","",5,["topic"],8,""]""")
        val db = ReaderSession.database(activity)
        repeat(4) { db.countLookup("は", "は", "TEST-1", it.toLong()) }
        repeat(2) { db.countLookup("天気", "てんき", "TEST-1", it.toLong()) }
        db.countLookup("天気", "てんき", "TEST-2", 9)
        repeat(5) { db.countLookup("散歩", "さんぽ", "TEST-2", it.toLong()) }
        val kept = org.readers.app.reader.ui.OftenWords.sift(activity, db.oftenLookedUp(3, 100))
        assertEquals(listOf("散歩" to 5, "天気" to 3), kept.map { it.expression to it.count })
    }

    @Test
    fun touchPlayLeavesTheAppsOwnButtonOverTheGameItsTouches() {
        touchPlay()
        showInGame()
        // The app's settings button over the game, top right: touch play once took it for the
        // game's yes.
        overlay.appControlsAt = { x, y -> x > scaleX(440f) && y < scaleY(40f) }
        tap(scaleX(460f), scaleY(20f))
        assertEquals(0, goneOn)
        assertEquals("the touch goes on to what is under the layer", 1, gameTaps)
        tap(scaleX(200f), scaleY(100f))
        assertEquals(1, goneOn)
    }

    @Test
    fun touchPlayAGameMadeForTouchGetsTheTapsOnItsPictureAndAnswers() {
        touchPlay(gameTakesTouch = true)
        showInGame()
        showChoice()
        tap(scaleX(200f), scaleY(20f))
        assertEquals(1, gameTaps)
        val (x, y) = answerCentre(0)
        tap(x, y)
        assertEquals(2, gameTaps)
        assertEquals(0, goneOn)
        assertTrue(picked.isEmpty())
        // Its text box stays the reader's.
        tap(scaleX(300f), scaleY(201f))
        assertEquals(2, gameTaps)
    }

    @Test
    fun touchPlayIsNotForAGameWhoseProfileSaysNothingOfItOrWithTheSettingOff() {
        showInGame()
        tap(scaleX(200f), scaleY(100f))
        assertEquals(1, gameTaps)
        touchPlay(said = false)
        tap(scaleX(200f), scaleY(100f))
        assertEquals(2, gameTaps)
        assertEquals(0, goneOn)
    }

    @Test
    fun anotherWordWithOneTapWhileThePopupIsOpenAndTheBoxClosesIt() {
        installDictionary()
        showInGame()
        val (x, y) = centreOf(5)
        tap(x, y)
        awaitPopup("天気")

        val (x2, y2) = centreOf(9) // 散歩
        tap(x2, y2)
        val shown = TestSupport.allText(awaitPopup("散歩"))
        assertTrue(shown, shown.contains("さんぽ"))
        assertEquals(scaleX(40f), layer.marks.single().left, 0.5f)
        assertEquals(scaleY(217f), layer.marks.single().top, 0.5f)

        // A tap in the box beside the text puts the popup away; nothing reaches the game.
        tap(scaleX(300f), scaleY(201f))
        assertEquals(View.GONE, popup().visibility)
        assertTrue(layer.marks.isEmpty())
        assertEquals(0, gameTaps)
    }

    @Test
    fun aTapOnASpaceBetweenWordsLooksNothingUp() {
        installDictionary()
        val spaced = PresentedLine(line.copy(text = text.replace("は", "\u3000")), presented.accounting, presented.backlogId)
        overlay.onLine(spaced)
        ReaderSession.screen.adoptLine(spaced)
        ReaderSession.screen.applyLayout(layout)
        overlay.onScreenTextChanged()
        layout()
        val (x, y) = centreOf(0)
        tap(x, y)
        awaitPopup("今日")

        val (x2, y2) = centreOf(2) // the space
        tap(x2, y2)
        assertEquals(View.GONE, popup().visibility)
        assertEquals(0, gameTaps)

        // Played by touch it goes on, as a tap beside the text does.
        touchPlay()
        tap(x2, y2)
        assertEquals(View.GONE, popup().visibility)
        assertEquals(1, goneOn)
    }

    @Test
    fun aTapElsewhereClosesThePopupWithoutReachingTheGame() {
        installDictionary()
        showInGame()
        val (x, y) = centreOf(0)
        tap(x, y)
        awaitPopup("今日")

        tap(scaleX(200f), scaleY(20f))
        assertEquals(View.GONE, popup().visibility)
        assertEquals("closing the popup must not click into the game", 0, gameTaps)
        tap(scaleX(200f), scaleY(20f))
        assertEquals(1, gameTaps)
    }

    @Test
    fun whenTheTextLeavesTheScreenItsPlaceBelongsToTheGameAgain() {
        showInGame()
        val (x, y) = centreOf(5)
        ReaderSession.screen.applyLayout(ScreenLayout.fromJson("""{"window":"w","seq":7,"closed":true}""")!!)
        overlay.onScreenTextChanged()
        game.showText = false
        tap(x, y)
        assertEquals(1, gameTaps)
        assertTrue(layer.texts.isEmpty())
        // The panel does not jump in for a line that could be read in the game's picture.
        assertEquals(View.GONE, panel().visibility)
    }

    @Test
    fun thePanelShowsALineTheGameDoesNotPlace() {
        // The line says which window it is in, but no position follows.
        overlay.onLine(presented)
        layout()
        assertEquals("give the position a moment to arrive", View.GONE, panel().visibility)
        shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(600))
        layout()
        assertEquals(View.VISIBLE, panel().visibility)
        TestSupport.snapshot(root, 1920, 1080, "screen-text-panel-fallback")

        // The position arrives after all: the panel makes way.
        ReaderSession.screen.adoptLine(presented)
        ReaderSession.screen.applyLayout(layout)
        overlay.onScreenTextChanged()
        layout()
        assertEquals(View.GONE, panel().visibility)
    }

    @Test
    fun settingsSwitchTappingOffAndKeepThePanelBesideIt() {
        val prefs = PreferenceManager.getDefaultSharedPreferences(activity)
        showInGame()
        val (x, y) = centreOf(5)

        // Panel and tappable text together; the panel at the top, clear of the game's text box.
        prefs.edit().putBoolean(ReaderSettings.KEY_PANEL_AUTO_HIDE, false)
            .putString(ReaderSettings.KEY_PANEL_POSITION, ReaderSettings.POSITION_TOP).commit()
        TestSupport.idle()
        layout()
        assertEquals(View.VISIBLE, panel().visibility)
        assertEquals(1, layer.texts.size)

        // Outlines of what can be tapped, for checking positions on a device.
        prefs.edit().putBoolean(ReaderSettings.KEY_SCREEN_TEXT_OUTLINE, true).commit()
        TestSupport.idle()
        layout()
        TestSupport.snapshot(root, 1920, 1080, "screen-text-outline")

        // Tapping the game's text switched off: its text box is the game's again.
        prefs.edit().putBoolean(ReaderSettings.KEY_SCREEN_TEXT, false).commit()
        TestSupport.idle()
        layout()
        assertTrue(layer.texts.isEmpty())
        tap(x, y)
        assertEquals(1, gameTaps)
        assertEquals(View.VISIBLE, panel().visibility)

        prefs.edit().clear().commit()
    }

    // ---- The card box of the popup ----

    private var anki: AnkiConnectStub? = null
    private val density get() = activity.resources.displayMetrics.density

    /** Cards go to a stand-in AnkiConnect, into a note type whose first field is the word. */
    private fun useAnki(allowDuplicates: Boolean = false, url: String? = null): AnkiConnectStub {
        val stub = AnkiConnectStub().also { anki = it }
        PreferenceManager.getDefaultSharedPreferences(activity).edit()
            .putString(ReaderSettings.KEY_ANKI_TRANSPORT, ReaderSettings.ANKI_ANKICONNECT)
            .putString(ReaderSettings.KEY_ANKICONNECT_URL, url ?: stub.url)
            .putString(ReaderSettings.KEY_ANKI_DECK, "日本語::Mining")
            .putString(ReaderSettings.KEY_ANKI_MODEL, "Lapis")
            .putString(ReaderSettings.KEY_ANKI_FIELDS, """{"Expression":"{expression}","Sentence":"{sentence}"}""")
            .putBoolean(ReaderSettings.KEY_ANKI_DUPLICATES, allowDuplicates)
            .commit()
        TestSupport.idle()
        return stub
    }

    private fun box(description: String): ImageButton? =
        TestSupport.find(popup(), ImageButton::class.java) { it.contentDescription == description && it.isShown }

    private fun addBox() = box("Add to Anki")
    private fun bookBox() = box("View in Anki")

    /** Where [view] is drawn in the root, as left, top, right, bottom. */
    private fun placeOf(view: View): IntArray {
        var x = 0
        var y = 0
        var current: View? = view
        while (current != null && current !== root) {
            x += current.left - current.scrollX + current.translationX.toInt()
            y += current.top - current.scrollY + current.translationY.toInt()
            current = current.parent as? View
        }
        return intArrayOf(x, y, x + view.width, y + view.height)
    }

    /**
     * The searches for words: those a popup asks in one request (multi) and the one before a
     * note is sent, not those that read the deck into the device's copy ("Field:_*").
     */
    private fun queries(stub: AnkiConnectStub) =
        (
            stub.received("multi").flatMap { request ->
                val actions = request.getJSONObject("params").getJSONArray("actions")
                List(actions.length()) { actions.getJSONObject(it).getJSONObject("params").getString("query") }
            } + stub.received("findNotes").map { it.getJSONObject("params").getString("query") }
            ).filterNot { it.contains(":_*") }

    @Test
    fun thePlusSitsInABoxAtTheBottomRightOfThePopupAndMakesACard() {
        boxesBottomRight()
        val stub = useAnki()
        installDictionary()
        showInGame()
        centreOf(5).let { (x, y) -> tap(x, y) } // 天気
        val popup = awaitPopup("weather")
        TestSupport.await("Anki to be asked about the word") { queries(stub).isNotEmpty() }
        assertEquals(listOf("\"deck:日本語::Mining\" \"Expression:天気\""), queries(stub))
        layout()
        TestSupport.snapshot(root, 1920, 1080, "popup-box-add")

        val add = addBox()!!
        assertNull("Anki does not have the word: no book", bookBox())
        assertNotNull("the plus is in a box", add.background)
        val at = placeOf(add)
        val within = placeOf(popup)
        assertTrue("box at the popup's right edge", within[2] - at[2] in 0..(8 * density).toInt())
        assertTrue("box at the popup's bottom edge", within[3] - at[3] in 0..(8 * density).toInt())

        // The text stops short of the box: its last line ends in a blank as wide as the box.
        val senses = TestSupport.find(popup, TextView::class.java) { it.text.toString().contains("weather") }!!
        val lastLine = senses.layout.lineCount - 1
        val textRight = placeOf(senses)[0] + senses.layout.getLineRight(lastLine)
        assertTrue("the last line ($textRight) ends before the box (${at[2]})", textRight <= at[2] + 1)
        val written = senses.paint.measureText("1 n weather")
        assertTrue(
            "the word of the last line is left of the box",
            placeOf(senses)[0] + written <= at[2] - 24 * density + 1
        )

        add.performClick()
        TestSupport.await("the note to be sent") { stub.received("addNote").isNotEmpty() }
        val note = stub.received("addNote").single().getJSONObject("params").getJSONObject("note")
        assertEquals("日本語::Mining", note.getString("deckName"))
        assertEquals("天気", note.getJSONObject("fields").getString("Expression"))
        assertEquals("今日は良い<b>天気</b>だ散歩に行こう", note.getJSONObject("fields").getString("Sentence"))
        assertEquals("Anki was asked once more before the note was sent", 2, queries(stub).size)
        assertEquals("the note type's first field was asked for once", 1, stub.received("modelFieldNames").size)

        // The word is in Anki now: the box shows the open book, and the book shows the note.
        TestSupport.await("the book") { bookBox() != null }
        assertNull(addBox())
        TestSupport.await("the card's answer") { ShadowToast.getTextOfLatestToast() == "Card added" }
        bookBox()!!.performClick()
        TestSupport.await("Anki's browser to be asked for") { stub.received("guiBrowse").isNotEmpty() }
        assertEquals(
            "nid:1496198395707",
            stub.received("guiBrowse").single().getJSONObject("params").getString("query")
        )
        assertEquals("none of this touched the game", 0, gameTaps)
    }

    /** An Anki that takes its time does not keep the plus busy: the book is there while the card is sent. */
    @Test
    fun theBookIsThereWhileTheCardIsStillOnItsWay() {
        val stub = useAnki()
        installDictionary()
        showInGame()
        centreOf(5).let { (x, y) -> tap(x, y) }
        awaitPopup("weather")
        TestSupport.await("Anki to be asked about the word") { queries(stub).isNotEmpty() }
        ShadowToast.reset()
        stub.delayMs = 700
        addBox()!!.performClick()
        TestSupport.await("the book") { bookBox() != null }
        assertTrue("the note is not in Anki yet", stub.received("addNote").isEmpty())
        assertNull("nothing is said before Anki has answered", ShadowToast.getTextOfLatestToast())

        // Pressed now, the book opens the note as soon as there is one.
        bookBox()!!.performClick()
        TestSupport.idle()
        assertTrue(stub.received("guiBrowse").isEmpty())

        // The same word looked up again meanwhile: still the book, so that it is not added twice.
        tap(1700f, 60f)
        TestSupport.await("the popup to close") { popup().visibility != View.VISIBLE }
        centreOf(5).let { (x, y) -> tap(x, y) }
        awaitPopup("weather")
        assertTrue("the note is still not in Anki", ShadowToast.getTextOfLatestToast() == null)
        assertNotNull(bookBox())
        assertNull(addBox())

        TestSupport.await("the card's answer") { ShadowToast.getTextOfLatestToast() == "Card added" }
        TestSupport.await("the note") { stub.received("guiBrowse").isNotEmpty() }
        assertEquals(1, stub.received("addNote").size)
        assertNotNull(bookBox())
    }

    @Test
    fun aCardAnkiRefusesGivesThePlusBack() {
        val stub = useAnki()
        installDictionary()
        showInGame()
        centreOf(5).let { (x, y) -> tap(x, y) }
        awaitPopup("weather")
        TestSupport.await("Anki to be asked about the word") { queries(stub).isNotEmpty() }
        stub.delayMs = 300
        stub.requiredKey = "another"
        addBox()!!.performClick()
        TestSupport.await("the book") { bookBox() != null }
        TestSupport.await("the plus") { addBox() != null }
        assertNull(bookBox())
        assertTrue(stub.received("addNote").isEmpty())
        assertTrue("and it can be pressed again", addBox()!!.isEnabled)
    }

    @Test
    fun aWordAnkiAlreadyHasShowsAnOpenBookInstead() {
        boxesBottomRight()
        val stub = useAnki()
        stub.find = { query -> if (query.contains("天気")) listOf(11L, 12L) else emptyList() }
        installDictionary()
        showInGame()
        centreOf(5).let { (x, y) -> tap(x, y) }
        val popup = awaitPopup("weather")
        TestSupport.await("the book") { bookBox() != null }
        layout()
        TestSupport.snapshot(root, 1920, 1080, "popup-box-in-deck")
        assertNull("no plus for a word that is there", addBox())
        val at = placeOf(bookBox()!!)
        val within = placeOf(popup)
        assertTrue(within[2] - at[2] in 0..(8 * density).toInt())
        assertTrue(within[3] - at[3] in 0..(8 * density).toInt())

        bookBox()!!.performClick()
        TestSupport.await("Anki's browser to be asked for") { stub.received("guiBrowse").isNotEmpty() }
        assertEquals("nid:11,12", stub.received("guiBrowse").single().getJSONObject("params").getString("query"))
        assertTrue("nothing was added", stub.received("addNote").isEmpty())

        // Another word of the same line, which Anki does not have: the plus again.
        centreOf(9).let { (x, y) -> tap(x, y) } // 散歩
        awaitPopup("stroll")
        TestSupport.await("Anki to be asked about 散歩") { queries(stub).any { it.contains("散歩") } }
        TestSupport.idle()
        assertNotNull(addBox())
        assertNull(bookBox())
    }

    @Test
    fun withDuplicatesAllowedThePlusStaysBesideTheBook() {
        boxesBottomRight()
        val stub = useAnki(allowDuplicates = true)
        stub.find = { listOf(11L) }
        installDictionary()
        showInGame()
        centreOf(5).let { (x, y) -> tap(x, y) }
        val popup = awaitPopup("weather")
        TestSupport.await("the book") { bookBox() != null }
        layout()
        TestSupport.snapshot(root, 1920, 1080, "popup-box-both")
        val book = placeOf(bookBox()!!)
        val add = placeOf(addBox()!!)
        val within = placeOf(popup)
        assertTrue("the book is left of the plus", book[2] <= add[0] + 1)
        assertTrue("both inside the popup", book[0] >= within[0] && add[2] <= within[2])
        val senses = TestSupport.find(popup, TextView::class.java) { it.text.toString().contains("weather") }!!
        assertTrue(
            "the text is left of both boxes",
            placeOf(senses)[0] + senses.paint.measureText("1 n weather") <= book[2] - 24 * density + 1
        )

        addBox()!!.performClick()
        TestSupport.await("the note to be sent") { stub.received("addNote").isNotEmpty() }
        val options = stub.received("addNote").single().getJSONObject("params").getJSONObject("note")
            .getJSONObject("options")
        assertTrue(options.getBoolean("allowDuplicate"))
        TestSupport.await("the book again") { bookBox() != null && addBox()?.isEnabled == true }
        bookBox()!!.performClick()
        TestSupport.await("Anki's browser to be asked for") { stub.received("guiBrowse").isNotEmpty() }
        assertEquals(
            "the old note and the new one",
            "nid:11,1496198395707",
            stub.received("guiBrowse").single().getJSONObject("params").getString("query")
        )
    }

    @Test
    fun withUpdateTheExistingCardThePlusBringsTheNoteUpToDate() {
        val stub = useAnki()
        PreferenceManager.getDefaultSharedPreferences(activity).edit()
            .putBoolean(ReaderSettings.KEY_ANKI_UPDATE_EXISTING, true).commit()
        stub.find = { listOf(11L, 12L) }
        installDictionary()
        showInGame()
        centreOf(5).let { (x, y) -> tap(x, y) }
        awaitPopup("weather")
        TestSupport.await("the book and the plus") { bookBox() != null && addBox() != null }
        addBox()!!.performClick()
        TestSupport.await("the note to be updated") { stub.received("updateNoteFields").isNotEmpty() }
        val note = stub.received("updateNoteFields").single().getJSONObject("params").getJSONObject("note")
        assertEquals("the newest of the notes Anki has", 12L, note.getLong("id"))
        val fields = note.getJSONObject("fields")
        assertTrue("the line of this lookup", fields.getString("Sentence").contains("<b>"))
        assertFalse("never the field Anki tells notes apart by", fields.has("Expression"))
        assertTrue("nothing was added", stub.received("addNote").isEmpty())
    }

    @Test
    fun updateExistingCardWorksWithAllowDuplicatesAndKeepsCombinedAudioField() {
        val stub = useAnki(allowDuplicates = true)
        PreferenceManager.getDefaultSharedPreferences(activity).edit()
            .putBoolean(ReaderSettings.KEY_ANKI_UPDATE_EXISTING, true)
            .putString(
                ReaderSettings.KEY_ANKI_FIELDS,
                """{"Expression":"{expression}","Sentence":"{sentence}","Combined":"{sentence}{word-audio}","WordOnly":"{word-audio}","WrappedWord":"<span>{word-audio}</span>"}"""
            )
            .commit()
        stub.find = { listOf(11L, 12L) }
        installDictionary()
        showInGame()
        centreOf(5).let { (x, y) -> tap(x, y) }
        awaitPopup("weather")
        TestSupport.await("the book and the plus") { bookBox() != null && addBox() != null }
        addBox()!!.performClick()
        TestSupport.await("the note to be updated or added") {
            stub.received("updateNoteFields").isNotEmpty() || stub.received("addNote").isNotEmpty()
        }
        assertTrue("must update existing note rather than adding a duplicate", stub.received("addNote").isEmpty())
        val note = stub.received("updateNoteFields").single().getJSONObject("params").getJSONObject("note")
        assertEquals(12L, note.getLong("id"))
        val fields = note.getJSONObject("fields")
        assertTrue("combined field holding {word-audio} alongside other markers must be kept", fields.has("Combined"))
        assertFalse("pure {word-audio} field must not be overwritten", fields.has("WordOnly"))
        assertFalse("HTML wrapping only {word-audio} must not overwrite existing word audio", fields.has("WrappedWord"))
        assertFalse("key field must never be overwritten", fields.has("Expression"))
    }

    @Test
    fun duplicateCheckIncludesConsoleWhenFirstFieldUsesConsoleMarker() {
        val prevConsole = ReaderSettings.console
        ReaderSettings.console = "ps2"
        try {
            val stub = useAnki()
            PreferenceManager.getDefaultSharedPreferences(activity).edit()
                .putString(ReaderSettings.KEY_ANKI_FIELDS, """{"Expression":"{expression} ({console})","Sentence":"{sentence}"}""")
                .commit()
            installDictionary()
            showInGame()
            centreOf(5).let { (x, y) -> tap(x, y) }
            awaitPopup("weather")
            TestSupport.await("Anki to be asked about the word") { queries(stub).isNotEmpty() }
            assertEquals(
                listOf("\"deck:日本語::Mining\" \"Expression:天気 (PlayStation 2)\""),
                queries(stub)
            )
        } finally {
            ReaderSettings.console = prevConsole
        }
    }

    @Test
    fun lookInsideRespectsWholeUsesRootLengthInAskAnkiAndKeepsTrailIfBackFails() {
        val stub = useAnki()
        // First field uses {sentence}, which bolds the word range. Pre-populate Anki with the
        // game's 2-character word bolded ("<b>天気</b>"), not a 4-character range ("<b>天気だ。</b>").
        PreferenceManager.getDefaultSharedPreferences(activity).edit()
            .putString(ReaderSettings.KEY_ANKI_FIELDS, """{"Expression":"{sentence}","Sentence":"{expression}"}""")
            .commit()
        stub.find = { query ->
            if (query.contains(":_*")) listOf(77L)
            else if (query.contains("<b>天気</b>")) listOf(77L)
            else emptyList()
        }
        stub.noteFields = mapOf(77L to mapOf("Expression" to "今日は良い<b>天気</b>だ。散歩に行こう。"))
        installDictionary(more = """,["天気予報","てんきよほう","n","",12,["weather forecast"],6,""]""")
        showInGame()
        centreOf(5).let { (x, y) -> tap(x, y) } // 天気 (2 chars)
        awaitPopup("weather")
        TestSupport.await("deck read so knownNow uses AnkiIndex") { bookBox() != null }

        // Look up a cross-reference link with whole = true: only the whole-word match should appear,
        // not the shorter prefix "天気" ("weather"), and askAnki must keep the game word's rootLength (2).
        popup().onLookInside?.invoke("天気予報", true)
        val nested = awaitPopup("weather forecast")
        assertEquals(listOf("天気"), popup().trail)
        assertFalse("whole=true must not include shorter prefix match", TestSupport.allText(nested).contains("weather\n"))
        assertFalse("whole=true must filter out shorter prefix entry", TestSupport.allText(nested).contains("てんき\n"))
        // The note is found only with rootLength=2, by the copy of the deck or, before it is read, by Anki.
        TestSupport.await("the sentence's note, found with the game word's length") { bookBox() != null }

        // If a back lookup finds nothing (e.g. dictionary disabled), trail and popup must stay intact.
        val db = DictionaryStore.get(activity).database
        val id = db.dictionaries().single().id
        db.setEnabled(id, false)
        popup().onBack?.invoke(-1)
        TestSupport.idle()
        Thread.sleep(150)
        TestSupport.idle()
        assertEquals("failed back lookup must not clear trail", listOf("天気"), popup().trail)
        assertTrue("failed back lookup must keep current popup", TestSupport.allText(popup()).contains("weather forecast"))

        // Re-enable and go back: returns to the game's word and clears the trail.
        db.setEnabled(id, true)
        popup().onBack?.invoke(-1)
        TestSupport.await("back to game word") {
            popup().trail.isEmpty() && !TestSupport.allText(popup()).contains("weather forecast") &&
                TestSupport.allText(popup()).contains("weather")
        }
    }

    @Test
    fun aWordAddedElsewhereMeanwhileIsNotAddedAgain() {
        val stub = useAnki()
        var asked = 0
        stub.find = { query -> if (query.contains(":_*") || asked++ == 0) emptyList() else listOf(5L) }
        installDictionary()
        showInGame()
        centreOf(5).let { (x, y) -> tap(x, y) }
        awaitPopup("weather")
        TestSupport.await("Anki to be asked about the word") { queries(stub).isNotEmpty() }
        TestSupport.idle()
        addBox()!!.performClick()
        TestSupport.await("the book") { bookBox() != null }
        TestSupport.await("the card's answer") { ShadowToast.getTextOfLatestToast() == "Already in Anki" }
        assertTrue("AnkiConnect Android would have added it: it must not be asked to", stub.received("addNote").isEmpty())
        assertNull(addBox())
    }

    @Test
    fun anAnkiThatDoesNotAnswerLeavesThePlus() {
        val gone = AnkiConnectStub()
        val address = gone.url
        gone.close()
        useAnki(url = address)
        installDictionary()
        showInGame()
        centreOf(5).let { (x, y) -> tap(x, y) }
        awaitPopup("weather")
        TestSupport.await("the plus to say that Anki is away") { sign(addBox()) == "Away" }
        layout()
        TestSupport.snapshot(root, 1920, 1080, "popup-box-away")
        assertNull(bookBox())
        addBox()!!.performClick()
        TestSupport.await("the card to be kept for later") {
            ShadowToast.getTextOfLatestToast() == "Anki not reachable. Card saved for later"
        }
        assertEquals("天気", Miner.queue(activity).jobs().single().job.title)
    }

    /** What the box shows: "Ring" while Anki is asked, "Away", or the plus or book itself. */
    private fun sign(box: ImageButton?): String? = box?.drawable?.javaClass?.simpleName

    @Test
    fun aRingTurnsWhileAnkiIsAskedAndThePlusFollows() {
        val stub = useAnki()
        stub.delayMs = 1500
        installDictionary()
        showInGame()
        centreOf(5).let { (x, y) -> tap(x, y) }
        awaitPopup("weather")
        assertEquals("not known yet: the ring", "Ring", sign(addBox()))
        layout()
        TestSupport.snapshot(root, 1920, 1080, "popup-box-checking")
        TestSupport.await("Anki's answer") { sign(addBox()) != "Ring" }
        assertNotEquals("Away", sign(addBox()))
        assertNull(bookBox())
    }

    @Test
    fun theDevicesCopyOfTheDeckAnswersBeforeAnkiDoes() {
        val stub = useAnki()
        // The deck has 天気: what the copy reads, and what a search for it finds.
        stub.noteFields = mapOf(11L to mapOf("Expression" to "天気"))
        stub.find = { query -> if (query.contains(":_*") || query.contains("天気")) listOf(11L) else emptyList() }
        installDictionary()
        showInGame()
        // A first word: the deck is read into the copy meanwhile.
        centreOf(9).let { (x, y) -> tap(x, y) } // 散歩
        awaitPopup("stroll")
        TestSupport.await("the deck to be read") { stub.received("notesInfo").isNotEmpty() }
        TestSupport.await("the copy to be kept") {
            java.io.File(activity.filesDir, "reader/anki_index.json").exists()
        }
        // Anki is slow now; the book is there before it answers.
        stub.delayMs = 3000
        tap(5f, 5f) // the popup, as wide as it may be, may cover the next word
        TestSupport.idle()
        centreOf(5).let { (x, y) -> tap(x, y) } // 天気
        awaitPopup("weather")
        assertNotNull("the book at once", bookBox())
        assertNull(addBox())
        stub.delayMs = 0
    }

    /** Whether the headword [word] is drawn with the mark of a word not in Anki. */
    private fun markedUnknown(word: String): Boolean {
        // A top corner (the default) begins the headline with the boxes' room (an object character).
        val headline = TestSupport.find(popup(), TextView::class.java) {
            it.text.toString().replace("\uFFFC", "").trimStart().startsWith(word) && it.isShown
        }!!
        val text = headline.text as? Spanned ?: return false
        return text.getSpans(0, text.length, Any::class.java).any { it.javaClass.simpleName == "UnknownMark" }
    }

    @Test
    fun aWordNotInAnkiIsMarkedAndOneInAnkiIsNot() {
        val stub = useAnki()
        stub.find = { query -> if (query.contains("天気")) listOf(11L) else emptyList() }
        installDictionary()
        showInGame()
        centreOf(9).let { (x, y) -> tap(x, y) } // 散歩, not in Anki
        awaitPopup("stroll")
        TestSupport.await("the mark of a word not in Anki") { markedUnknown("散歩") }
        layout()
        TestSupport.snapshot(root, 1920, 1080, "popup-unknown-word")
        tap(5f, 5f)
        TestSupport.idle()
        centreOf(5).let { (x, y) -> tap(x, y) } // 天気, in Anki
        awaitPopup("weather")
        TestSupport.await("the book") { bookBox() != null }
        assertFalse(markedUnknown("天気"))

        // Switched off, nothing is marked.
        PreferenceManager.getDefaultSharedPreferences(activity).edit()
            .putBoolean(ReaderSettings.KEY_POPUP_MARK_UNKNOWN, false).commit()
        tap(5f, 5f)
        TestSupport.idle()
        centreOf(9).let { (x, y) -> tap(x, y) }
        awaitPopup("stroll")
        TestSupport.await("Anki's answer") { addBox() != null && sign(addBox()) != "Ring" }
        assertFalse(markedUnknown("散歩"))
    }

    @Test
    fun aWordLookedUpForAMomentIsCountedOncePerLineAndTheCountShown() {
        installDictionary()
        showInGame()
        fun lookUp() {
            tap(5f, 5f)
            TestSupport.idle()
            centreOf(5).let { (x, y) -> tap(x, y) }
            awaitPopup("weather")
        }
        // A popup closed before its moment is not counted.
        lookUp()
        tap(5f, 5f)
        TestSupport.idle()
        shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(LookupLayer.COUNT_AFTER_MS + 100))
        lookUp()
        assertFalse(TestSupport.allText(popup()).contains("Looked up"))
        // Left up for its moment: counted.
        shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(LookupLayer.COUNT_AFTER_MS + 100))
        TestSupport.await("the lookup to be kept") {
            ReaderSession.database(activity).lookups("天気", "てんき").count == 1
        }
        // The same word in the same line again is not counted again, and the count is shown.
        lookUp()
        assertTrue(TestSupport.allText(popup()), TestSupport.allText(popup()).contains("Looked up once"))
        shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(LookupLayer.COUNT_AFTER_MS + 100))
        TestSupport.idle()
        assertEquals(1, ReaderSession.database(activity).lookups("天気", "てんき").count)
        layout()
        TestSupport.snapshot(root, 1920, 1080, "popup-lookup-count")

        // With when and where.
        PreferenceManager.getDefaultSharedPreferences(activity).edit()
            .putString(ReaderSettings.KEY_POPUP_LOOKUPS, "where").commit()
        lookUp()
        val said = TestSupport.allText(popup())
        assertTrue(said, said.contains("Looked up once · first "))
        // Off: nothing said.
        PreferenceManager.getDefaultSharedPreferences(activity).edit()
            .putString(ReaderSettings.KEY_POPUP_LOOKUPS, "off").commit()
        lookUp()
        assertFalse(TestSupport.allText(popup()).contains("Looked up"))
    }

    @Test
    fun thePopupStaysShortAndTheBoxOfALongEntryWaitsInItsCorner() {
        boxesBottomRight()
        // 良い with a dozen senses more: far more than a short popup shows at once.
        installDictionary(
            (2..13).joinToString("") { n -> """,["良い","よい","adj-i","adj-i",6,["sense number $n"],5,""]""" }
        )
        showInGame()
        centreOf(3).let { (x, y) -> tap(x, y) } // 良い
        val popup = awaitPopup("sense number 13")
        layout()
        TestSupport.snapshot(root, 1920, 1080, "popup-short")
        val within = placeOf(popup)
        assertTrue("a quarter of the screen at most: ${popup.height}", popup.height <= 1080 * 27 / 100)
        assertTrue("and it uses what it may", popup.height > 1080 * 20 / 100)

        // The entry ends far below, yet its box is in the popup's bottom right corner.
        val add = addBox()!!
        val waiting = placeOf(add)
        assertTrue("box at the popup's right edge", within[2] - waiting[2] in 0..(8 * density).toInt())
        assertTrue(
            "box at the popup's bottom edge (${waiting[3]} of ${within[3]})",
            within[3] - waiting[3] in 0..(8 * density).toInt()
        )
        add.performClick() // and it can be pressed there (no Anki is set up: it says so)
        TestSupport.await("the answer") { ShadowToast.getTextOfLatestToast() != null }

        // Scrolled to the end, the box is where the entry ends: beside its last line.
        popup.scrollTo(100_000)
        layout()
        assertTrue(popup.scrolled > 0)
        val settled = placeOf(addBox()!!)
        val last = TestSupport.find(popup, TextView::class.java) { it.text.toString().contains("sense number 13") }!!
        assertTrue("box beside the last line", settled[3] >= placeOf(last)[3] && settled[3] <= within[3])

        // How tall the popup may get is a setting.
        tap(scaleX(200f), scaleY(100f))
        PreferenceManager.getDefaultSharedPreferences(activity).edit()
            .putInt(ReaderSettings.KEY_POPUP_HEIGHT, 60).commit()
        TestSupport.idle()
        centreOf(3).let { (x, y) -> tap(x, y) }
        val taller = awaitPopup("sense number 13")
        layout()
        assertTrue("taller now: ${taller.height}", taller.height > 1080 * 27 / 100)
        assertTrue(taller.height <= 1080 * 60 / 100)
        PreferenceManager.getDefaultSharedPreferences(activity).edit().clear().commit()
    }

    // ---- The session line ----

    private fun sessionLine(): TextView? =
        TestSupport.find(root, TextView::class.java) { it.text.contains("字") && it.isShown }

    @Test
    fun theSessionSoFarIsShownSmallInTheTopRightCorner() {
        showInGame()
        assertNull("nothing was counted yet", sessionLine())
        overlay.onSessionActivity(ReadingCounters(activeMs = 12 * 60_000L, characters = 1234, lines = 80))
        layout()
        TestSupport.snapshot(root, 1920, 1080, "session-line")
        val line = sessionLine()!!
        assertEquals("1,234字 · 6,170/h · 12m", line.text.toString())
        val at = placeOf(line)
        assertTrue("at the right edge", 1920 - at[2] in 0..(12 * density).toInt())
        assertTrue("at the top", at[1] in 0..(8 * density).toInt())
        // A slip, with room for its shadow round it.
        assertTrue("small: ${line.height} high", line.height <= 32 * density)
        assertTrue("dim: the game shows through", (line.currentTextColor ushr 24) < 0xE0)

        // It is not in the way: a tap on it is the game's.
        tap((at[0] + at[2]) / 2f, (at[1] + at[3]) / 2f)
        assertEquals(1, gameTaps)

        // It follows the session, says when counting is paused, and can be switched off.
        layout()
        assertFalse(sessionLine()!!.isLayoutRequested)
        overlay.onSessionActivity(ReadingCounters(activeMs = 13 * 60_000L, characters = 1300, lines = 84))
        assertEquals("1,300字 · 6,000/h · 13m", sessionLine()!!.text.toString())
        // Measured and drawn again: the line draws itself, and a new text alone does not do that.
        assertTrue(sessionLine()!!.isLayoutRequested)
        val prefs = PreferenceManager.getDefaultSharedPreferences(activity)
        prefs.edit().putBoolean(ReaderSettings.KEY_STATS_PAUSED, true).commit()
        TestSupport.idle()
        // Paused: a small mark before the line, and the line as it was.
        assertEquals("1,300字 · 6,000/h · 13m", sessionLine()!!.text.toString())
        assertTrue(overlay.pauseShown)
        assertNotNull("the mark is drawn before the line", sessionLine()!!.compoundDrawables[0])
        layout()
        TestSupport.snapshot(root, 1920, 1080, "session-line-paused")
        prefs.edit().putBoolean(ReaderSettings.KEY_SESSION_HUD, false).commit()
        TestSupport.idle()
        // Without the line the mark stays, alone in the corner: paused must not go unnoticed.
        assertNull(sessionLine())
        assertTrue(overlay.pauseShown)
        val mark = TestSupport.find(root, TextView::class.java) {
            it.isShown && it.contentDescription == "Stats paused"
        }
        assertNotNull(mark)
        prefs.edit().putBoolean(ReaderSettings.KEY_STATS_PAUSED, false).commit()
        TestSupport.idle()
        assertFalse(overlay.pauseShown)
        assertNull(TestSupport.find(root, TextView::class.java) {
            it.isShown && it.contentDescription == "Stats paused"
        })
        // Both settings back to what they are at first (removed, not cleared: clear() tells the
        // listeners nothing in an app that targets Android 10 or older, as Station Reader does).
        prefs.edit().remove(ReaderSettings.KEY_SESSION_HUD).remove(ReaderSettings.KEY_STATS_PAUSED).commit()
        TestSupport.idle()
        assertNotNull("on unless switched off", sessionLine())
        assertNull("not paused: no mark", sessionLine()!!.compoundDrawables[0])
        overlay.onSessionActivity(null)
        assertNull("the game was closed", sessionLine())
    }

    @Test
    fun theSecondScreenHasTheSessionInItsStripAlone() {
        val second = ReaderOverlay(activity, host, secondary = true)
        root.addView(second)
        layout()
        second.onSessionActivity(ReadingCounters(activeMs = 60_000L, characters = 50))
        layout()
        val said = TestSupport.allText(second).lines().filter { it.contains("字") }
        assertEquals("$said", 1, said.size)
        // Over a console's own lower screen there is no strip and no figures.
        val console = ReaderOverlay(activity, host, secondary = true, overGame = true)
        root.addView(console)
        layout()
        console.onSessionActivity(ReadingCounters(activeMs = 60_000L, characters = 50))
        layout()
        assertFalse(TestSupport.allText(console).contains("字"))
    }

    @Test
    fun theLayerFollowsTheScreensWhenTheyAreRearranged() {
        showInGame()
        assertNotNull(layer.texts.singleOrNull())
        // The picture moves to the right half of the display.
        val moved = Area(960f, 0f, 1920f, 576f)
        layer.geometrySource = { ScreenGeometry(1920, 1080, listOf(moved), emptyList()) }
        // No notice is given; the next touch looks again.
        tap(scaleX(48f), scaleY(201f)) // where the text was
        assertEquals(1, gameTaps)
        // Where its box is now, beside the text: on a character a lookup would start, and its
        // popup would take the tap further down.
        tap(moved.left + 300f * 2.4f, moved.top + 201f * 2.4f)
        assertEquals(1, gameTaps)
        assertEquals(moved.left + 40f * 2.4f, layer.texts.single().characters.first().drawn.left, 0.5f)

        // No surface to map onto (the game is starting up): nothing is taken.
        layer.geometrySource = { null }
        tap(moved.left + 300f * 2.4f, moved.top + 201f * 2.4f)
        assertEquals(2, gameTaps)
    }

    // ---- The line's audio on a card ----

    /** Stands in for the game: every line has a clip of what the game played, a small file. */
    private class Clips(private val directory: File) : CardMedia {
        val made = ArrayList<File>()

        override fun captureNow(callback: (File?) -> Unit) = callback(null)

        override fun screenshotFor(backlogId: Long): File? = null

        override fun audioClip(backlogId: Long, start: Long, end: Long?, callback: (File?) -> Unit) {
            val file = File(directory, "clip-${made.size}.m4a").apply { writeBytes(ByteArray(64) { 1 }) }
            made.add(file)
            callback(file)
        }
    }

    /**
     * Cards go to the stand-in Anki, into a note type with a field for the line's audio, and
     * the game has a clip for every line. [general] is the choice in Reader settings; left out,
     * nothing was chosen there.
     */
    private fun useAudio(general: String? = null): Pair<AnkiConnectStub, Clips> {
        val stub = useAnki()
        stub.models = mapOf("Lapis" to listOf("Expression", "Sentence", "SentenceAudio"))
        val editor = PreferenceManager.getDefaultSharedPreferences(activity).edit().putString(
            ReaderSettings.KEY_ANKI_FIELDS,
            """{"Expression":"{expression}","Sentence":"{sentence}","SentenceAudio":"{audio}"}"""
        )
        if (general != null) editor.putString(ReaderSettings.KEY_CARD_AUDIO, general)
        editor.commit()
        val clips = Clips(activity.cacheDir)
        Miner.mediaOverride = clips
        return stub to clips
    }

    /** Says which game is running, as the session would: [key] is its title ID, or empty. */
    private fun runningGame(key: String) {
        ReaderSession::class.java.getDeclaredField("titleId").apply {
            isAccessible = true
            set(null, key)
        }
    }

    private fun question(): AudioPromptView = TestSupport.find(root, AudioPromptView::class.java)!!

    private fun awaitQuestion(): AudioPromptView {
        TestSupport.await("the question about the audio") { question().isShown }
        layout()
        return question()
    }

    /** The question's button whose sign means [label] (its content description). */
    private fun answer(label: String): View =
        TestSupport.find(question(), View::class.java) { it.contentDescription == label && it.isShown }!!

    /** What the question's buttons mean, as their content descriptions say. */
    private fun answers(): List<String> = listOf("Play", "Stop", "With audio", "Without audio")
        .filter { label -> TestSupport.find(question(), View::class.java) { it.contentDescription == label && it.isShown } != null }

    /** A real tap on the middle of the question's button whose sign means [label]. */
    private fun tapAnswer(label: String) {
        val button = answer(label)
        val at = placeOf(button)
        tap((at[0] + at[2]) / 2f, (at[1] + at[3]) / 2f)
    }

    /** The question takes no answer in its first moment: let that pass. */
    private fun letTheQuestionSettle() =
        shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(AudioPromptView.GUARD_MS + 50))

    private fun sentNote(stub: AnkiConnectStub) =
        stub.received("addNote").single().getJSONObject("params").getJSONObject("note").getJSONObject("fields")

    /** Looks 天気 up in the game's text and presses the plus of its entry. */
    private fun askForACard(stub: AnkiConnectStub) {
        installDictionary()
        showInGame()
        centreOf(5).let { (x, y) -> tap(x, y) }
        awaitPopup("weather")
        TestSupport.await("Anki to be asked about the word") { queries(stub).isNotEmpty() }
        layout()
        addBox()!!.performClick()
    }

    @Test
    fun aGameSetToNeverMakesCardsWithoutAudioAndDoesNotAsk() {
        val (stub, clips) = useAudio(general = "never")
        askForACard(stub)
        TestSupport.await("the note to be sent") { stub.received("addNote").isNotEmpty() }
        assertEquals("", sentNote(stub).getString("SentenceAudio"))
        assertEquals("天気", sentNote(stub).getString("Expression"))
        assertTrue("no clip was even made", clips.made.isEmpty())
        assertTrue("nothing was stored in Anki's media", stub.received("storeMediaFile").isEmpty())
        assertFalse("nobody was asked", question().isShown)
    }

    @Test
    fun aGameSetToAlwaysMakesCardsWithTheirAudioAndDoesNotAsk() {
        val (stub, clips) = useAudio(general = "always")
        askForACard(stub)
        TestSupport.await("the note to be sent") { stub.received("addNote").isNotEmpty() }
        val stored = stub.received("storeMediaFile").single().getJSONObject("params").getString("filename")
        assertTrue(stored, stored.endsWith(".m4a"))
        assertEquals("[sound:$stored]", sentNote(stub).getString("SentenceAudio"))
        assertFalse("nobody was asked", question().isShown)
        TestSupport.await("the clip to be removed") { !clips.made.single().exists() }
    }

    @Test
    fun unlessToldOtherwiseACardAsksAboutItsAudioAndWithoutLeavesItOut() {
        val (stub, clips) = useAudio()
        askForACard(stub)
        val question = awaitQuestion()
        TestSupport.snapshot(root, 1920, 1080, "card-audio-question")
        // Signs, no words: what each button does is said to a screen reader only.
        assertEquals("", TestSupport.allText(question).trim())
        assertEquals(listOf("Play", "With audio", "Without audio"), answers())

        // It is inside the picture, over the plus that asked for the card: no gap between the
        // popup and the question for the cursor to look a word up in on its way.
        val at = placeOf(question)
        val plus = placeOf(addBox()!!)
        assertTrue("within the screen: ${at.toList()}", at[0] >= 0 && at[1] >= 0 && at[2] <= 1920 && at[3] <= 1080)
        val plusX = (plus[0] + plus[2]) / 2
        val plusY = (plus[1] + plus[3]) / 2
        assertTrue("over the plus: ${at.toList()} ${plus.toList()}", plusX in at[0]..at[2] && plusY in at[1]..at[3])

        // Nothing is sent while the question is open, and the plus cannot be pressed again.
        Thread.sleep(200)
        TestSupport.idle()
        assertTrue("no note before the answer", stub.received("addNote").isEmpty())
        assertFalse(addBox()!!.isEnabled)

        // The press that asked for the card is not an answer, however quickly it comes again.
        tapAnswer("With audio")
        assertTrue("an answer in the first moment is not taken", question.isShown)

        letTheQuestionSettle()
        tapAnswer("Without audio")
        assertFalse("answered: the question is gone", question.isShown)
        TestSupport.await("the note to be sent") { stub.received("addNote").isNotEmpty() }
        assertEquals("", sentNote(stub).getString("SentenceAudio"))
        assertEquals("今日は良い<b>天気</b>だ散歩に行こう", sentNote(stub).getString("Sentence"))
        assertTrue("nothing was stored in Anki's media", stub.received("storeMediaFile").isEmpty())
        assertFalse("the clip is removed", clips.made.single().exists())
        TestSupport.await("the book") { bookBox() != null }
        TestSupport.await("the card's answer") { ShadowToast.getTextOfLatestToast() == "Card added" }
        assertEquals("none of this touched the game", 0, gameTaps)
    }

    @Test
    fun answeredWithAudioTheCardGetsTheClip() {
        val (stub, clips) = useAudio(general = "ask")
        askForACard(stub)
        awaitQuestion()
        letTheQuestionSettle()
        tapAnswer("With audio")
        assertFalse(question().isShown)
        TestSupport.await("the note to be sent") { stub.received("addNote").isNotEmpty() }
        val stored = stub.received("storeMediaFile").single().getJSONObject("params").getString("filename")
        assertEquals("[sound:$stored]", sentNote(stub).getString("SentenceAudio"))
        TestSupport.await("the clip to be removed") { !clips.made.single().exists() }
    }

    @Test
    fun aTapBesideTheQuestionCallsTheCardOff() {
        val (stub, clips) = useAudio()
        askForACard(stub)
        awaitQuestion()
        letTheQuestionSettle()
        ShadowToast.reset()

        tap(1700f, 60f) // on the game's picture, far from the popup and the question
        assertFalse("the question is gone", question().isShown)
        Thread.sleep(300)
        TestSupport.idle()
        assertTrue("no card", stub.received("addNote").isEmpty())
        assertTrue("nothing was stored in Anki's media", stub.received("storeMediaFile").isEmpty())
        assertFalse("the clip is removed", clips.made.single().exists())
        assertNull("nothing is said about a card the user called off", ShadowToast.getTextOfLatestToast())
        assertEquals("the tap went to nothing else: the game", 0, gameTaps)
        assertEquals("nor the popup, which is still open", View.VISIBLE, popup().visibility)
        assertTrue("and its plus can be pressed again", addBox()!!.isEnabled)

        // Pressed again, the question comes again.
        addBox()!!.performClick()
        awaitQuestion()
        assertEquals(2, clips.made.size)
    }

    @Test
    fun theClipCanBeHeardBeforeAnswering() {
        val (stub, clips) = useAudio()
        askForACard(stub)
        val question = awaitQuestion()
        letTheQuestionSettle()
        // Robolectric's player plays what it has been told about: one second, ready at once.
        org.robolectric.shadows.ShadowMediaPlayer.addMediaInfo(
            org.robolectric.shadows.util.DataSource.toDataSource(clips.made.single().path),
            org.robolectric.shadows.ShadowMediaPlayer.MediaInfo(1000, 0)
        )
        fun placeOfAnswer(label: String) = placeOf(answer(label)).toList()
        val before = placeOfAnswer("With audio") to placeOfAnswer("Without audio")
        tapAnswer("Play")
        TestSupport.await("the button to offer stopping") { "Stop" in answers() }
        layout()
        assertEquals(
            "the other buttons stay where they are while the first says Stop",
            before,
            placeOfAnswer("With audio") to placeOfAnswer("Without audio")
        )
        assertTrue("listening is not an answer", question.isShown)
        assertTrue(stub.received("addNote").isEmpty())

        // Played to its end, the button offers it again.
        shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(1200))
        assertTrue(answers().toString(), "Play" in answers())

        // Stopped half way by the same button, and still nothing is answered.
        tapAnswer("Play")
        TestSupport.await("the button to offer stopping") { "Stop" in answers() }
        tapAnswer("Stop")
        assertTrue("Play" in answers())
        assertTrue(question.isShown)

        tapAnswer("With audio")
        TestSupport.await("the note to be sent") { stub.received("addNote").isNotEmpty() }
        assertTrue(sentNote(stub).getString("SentenceAudio").startsWith("[sound:"))
    }

    @Test
    fun aSentenceCardAsksInTheMiddleOfTheScreen() {
        val (stub, _) = useAudio()
        showInGame()
        overlay.onCommand(ReaderSession.Command.SENTENCE_CARD)
        val question = awaitQuestion()
        TestSupport.snapshot(root, 1920, 1080, "card-audio-question-sentence")
        val at = placeOf(question)
        assertTrue("centred across: ${at.toList()}", at[0] + at[2] in 1919..1921)
        assertTrue("centred down: ${at.toList()}", at[1] + at[3] in 1079..1081)

        letTheQuestionSettle()
        tapAnswer("With audio")
        TestSupport.await("the note to be sent") { stub.received("addNote").isNotEmpty() }
        assertEquals("今日は良い天気だ散歩に行こう", sentNote(stub).getString("Expression"))
        assertTrue(sentNote(stub).getString("SentenceAudio").startsWith("[sound:"))

        // The card is taken back out of Anki, once. Anki has the note as it was sent.
        val sent = sentNote(stub)
        val note = 1496198395707L
        stub.noteFields = mapOf(note to sent.keys().asSequence().associateWith { sent.getString(it) })
        stub.find = { query -> if ("nid:" in query) listOf(note) else emptyList() }
        TestSupport.await("the card to be the last one made") { Miner.canUndo }
        val answers = ArrayList<Pair<Boolean, String?>>()
        Miner(activity).undo { undone, failure -> answers += undone to failure }
        Miner(activity).undo { undone, failure -> answers += undone to failure }
        TestSupport.await("both answers") { answers.size == 2 }
        assertEquals(listOf(true to null, false to null), answers.toList())
        val removed = stub.received("deleteNotes").single().getJSONObject("params").getJSONArray("notes")
        assertEquals(1, removed.length())
    }

    @Test
    fun aGamesOwnChoiceComesBeforeTheGeneralOne() {
        val settings = ReaderSettings(activity)
        val aceAttorney = Console.Test.GAME
        val other = Console.Test.UNKNOWN_GAME
        assertEquals("nothing chosen anywhere: ask", ReaderSettings.CardAudio.ASK, settings.cardAudioFor(aceAttorney))
        assertNull(settings.cardAudioOf(aceAttorney))

        settings.setCardAudioOf(aceAttorney, ReaderSettings.CardAudio.NEVER)
        TestSupport.idle()
        assertEquals(ReaderSettings.CardAudio.NEVER, settings.cardAudioFor(aceAttorney))
        assertEquals("another game is not affected", ReaderSettings.CardAudio.ASK, settings.cardAudioFor(other))

        // The running game's own choice is what its cards go by, whatever the general one says.
        val (stub, clips) = useAudio(general = "always")
        assertEquals(ReaderSettings.CardAudio.ALWAYS, settings.cardAudioFor(other))
        runningGame(aceAttorney)
        askForACard(stub)
        TestSupport.await("the note to be sent") { stub.received("addNote").isNotEmpty() }
        assertEquals("", sentNote(stub).getString("SentenceAudio"))
        assertTrue(clips.made.isEmpty())

        // Taken back, the game follows the general choice again.
        settings.setCardAudioOf(aceAttorney, null)
        TestSupport.idle()
        assertNull(settings.cardAudioOf(aceAttorney))
        assertEquals(ReaderSettings.CardAudio.ALWAYS, settings.cardAudioFor(aceAttorney))
    }

    @Test
    fun theReaderMenuOpensOverTheEmulatorsOwnScreen() {
        // The game's screen has the emulator's theme, which is not the reader's: the menu
        // and the list under it are made all the same (they once ended the app there).
        val plain = Robolectric.buildActivity(Activity::class.java).setup().get()
        plain.setTheme(android.R.style.Theme_DeviceDefault)
        runningGame(Console.Test.OTHER_GAME)
        val menu = ReaderHost(plain, { false })
        menu.showMenu(View(plain))
        TestSupport.idle()
        assertTrue(TestSupport.sheet().isShowing)
        val entries = TestSupport.sheetRows().map { it.first }
        assertTrue("the menu has the reload entry: $entries", entries.contains("Reload game script"))
        // The row that opens the settings says so (it was "Even more settings" under "More settings").
        assertTrue("the menu has Settings: $entries", entries.contains("Settings"))
        TestSupport.sheet().dismiss()
        menu.chooseCardAudio()
        TestSupport.idle()
        assertTrue(TestSupport.sheet().isShowing)
    }

    @Test
    fun theReaderMenuSetsWhatTheRunningGamesCardsDoWithTheirAudio() {
        val game = Console.Test.OTHER_GAME
        runningGame(game)
        val settings = ReaderSettings(activity)
        val menu = ReaderHost(activity, { false })

        fun open(): List<Pair<String, Boolean>> {
            menu.chooseCardAudio()
            TestSupport.idle()
            return TestSupport.sheetRows()
        }
        var rows = open()
        val offered = rows.map { it.first }
        assertEquals(
            listOf("Default (Ask each time)", "Always", "Ask each time", "Never"),
            offered
        )
        assertEquals("the game has no choice of its own yet", 0, rows.indexOfFirst { it.second })

        val panel = TestSupport.sheet()
        TestSupport.press("Never")
        assertFalse("chosen: the list closes", panel.isShowing)
        assertEquals(ReaderSettings.CardAudio.NEVER, settings.cardAudioOf(game))
        assertEquals("only this game was changed", ReaderSettings.CardAudio.ASK, settings.cardAudioGeneral)

        // Opened again it shows the choice, and the first entry takes it back.
        rows = open()
        assertEquals(3, rows.indexOfFirst { it.second })
        TestSupport.press("Default (Ask each time)")
        assertNull(settings.cardAudioOf(game))

        // A game whose profile says its lines have no voices: that is what its first entry is.
        val folder = java.io.File(activity.getExternalFilesDir(null), "reader/profiles").apply { mkdirs() }
        java.io.File(folder, "${Console.Test.GAME}.lua").writeText("-- reader: title 作り話\n-- reader: audio never\n")
        ReaderCatalog.forget()
        runningGame(Console.Test.GAME)
        rows = open()
        assertEquals("This game (Never)" to true, rows.first())
    }

    /** The boxes where they stood before their corner could be chosen (the bottom left now). */
    private fun boxesBottomRight() {
        androidx.preference.PreferenceManager.getDefaultSharedPreferences(activity).edit()
            .putString(ReaderSettings.KEY_CARD_CORNER, "bottom_right").commit()
    }
}
