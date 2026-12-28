// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the PPSSPP Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import org.readers.app.R
import org.readers.app.reader.Console
import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.ColorFilter
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PixelFormat
import android.graphics.RectF
import android.graphics.Typeface
import android.graphics.drawable.Drawable
import android.util.TypedValue
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.widget.FrameLayout
import android.widget.LinearLayout
import androidx.preference.PreferenceManager

/**
 * On-screen controller overlay for touch-played games. Places the d-pad cross on the left edge
 * (with left shoulder buttons above and SELECT/- below) and the console's face-button diamond
 * ([Console.TOUCH_FACE]) on the right edge (with right shoulder buttons above and START/+ below).
 * Visible only while touch play is enabled; the center area passes touches through to the game.
 * Holding a button holds the corresponding console input. A tab above each side collapses or
 * expands both sides, and that collapsed state persists across sessions.
 *
 * Each button is rendered by [TouchKeyFace] using vector shapes centered in the button bounds
 * (avoiding font baseline offsets on glyphs such as ▲ or ‹) and styled with the app theme colors
 * and typeface ([look]): themed background, hairline border, and accent highlight while pressed.
 */
@SuppressLint("ViewConstructor")
class TouchButtons(
    context: Context,
    /** Presses (true) or releases (false) a console button by its key code. */
    private val press: (code: Int, down: Boolean) -> Unit
) : FrameLayout(context) {

    /** Definition of an on-screen button: key code for [press], label, and default accent color. */
    data class Button(val code: Int, val label: String, val colour: Int)

    /** Theme colors and typeface for the on-screen buttons. */
    private val look = lookOf(context)
    private var shownNames: List<String> = emptyList()
    private val preferences = PreferenceManager.getDefaultSharedPreferences(context)
    private val leftSide = Side(atLeft = true)
    private val rightSide = Side(atLeft = false)

    /** One side of the controller: its tab, and under it what the tab tucks away. */
    private inner class Side(val atLeft: Boolean) {
        val root = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            gravity = if (atLeft) Gravity.START else Gravity.END
        }
        val tabFace = TouchKeyFace("›", TouchKeyFace.BOX, look.ink, look, dp(1f).toFloat(), 0f)
        val tab = TouchKeyView(context, tabFace)
        val body = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
        }

        init {
            tab.apply {
                tag = if (atLeft) TAB_LEFT else TAB
                alpha = look.restAlpha
                setOnClickListener { tucked = !tucked }
            }
            root.addView(tab, LinearLayout.LayoutParams(dp(TAB_DP * 1.4f), dp(TAB_DP)).apply {
                setMargins(0, 0, 0, dp(GAP_DP))
            })
            root.addView(body, LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT))
            addView(root, LayoutParams(
                LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT,
                (if (atLeft) Gravity.START else Gravity.END) or Gravity.CENTER_VERTICAL
            ).apply { if (atLeft) leftMargin = dp(EDGE_DP) else rightMargin = dp(EDGE_DP) })
        }

        /**
         * Lays out these buttons: shoulders on top, the cross or diamond, the small ones under.
         * [above] and [below] say whether either side has such a row: a side without one keeps its
         * room, so that the cross and the diamond are level.
         */
        fun fill(names: List<String>, diamond: List<String>, above: Boolean, below: Boolean) {
            body.removeAllViews()
            root.visibility = if (names.isEmpty()) GONE else VISIBLE
            if (names.isEmpty()) return
            val inDiamond = diamond.filter { it in names }
            val shoulders = shoulders(names, diamond)
            val small = small(names, diamond)
            if (above) body.addView(row(shoulders), wrap(bottom = GAP_DP).apply { height = dp(PILL_DP) })
            if (inDiamond.isNotEmpty()) body.addView(cross(diamond, names), wrap())
            if (below) body.addView(row(small), wrap(top = GAP_DP).apply { height = dp(PILL_DP) })
        }

        fun showTucked(away: Boolean) {
            // Hidden but still taking its room: the side stays centred as it was, so the tab does not
            // move between the two states.
            body.visibility = if (away) INVISIBLE else VISIBLE
            // The arrow points the way the buttons go: out from the edge, or back to it.
            tabFace.label = if (away == atLeft) "›" else "‹"
            tab.invalidate()
            tab.contentDescription = context.getString(if (away) R.string.reader_touch_show else R.string.reader_touch_hide)
        }
    }

    init {
        visibility = GONE
        showTucked()
    }

    /** The buttons are tucked away behind their tabs (kept between starts). */
    var tucked: Boolean
        get() = preferences.getBoolean(KEY_TUCKED, false)
        set(value) {
            preferences.edit().putBoolean(KEY_TUCKED, value).apply()
            showTucked()
        }

    private fun showTucked() {
        val away = tucked
        leftSide.showTucked(away)
        rightSide.showTucked(away)
    }

    /** Shows the buttons of these names (unknown names are passed over), or none. */
    fun show(names: List<String>) {
        val known = names.filter { it in BUTTONS }
        if (known == shownNames) return
        shownNames = known
        val (left, right) = known.partition { it in LEFT }
        val above = shoulders(left, DPAD).isNotEmpty() || shoulders(right, FACE).isNotEmpty()
        val below = small(left, DPAD).isNotEmpty() || small(right, FACE).isNotEmpty()
        leftSide.fill(left, DPAD, above, below)
        rightSide.fill(right, FACE, above, below)
        visibility = if (known.isEmpty()) GONE else VISIBLE
    }

    /** A PC game's diamond has a shoulder button in it (L or R): it is drawn there alone. */
    private fun shoulders(names: List<String>, diamond: List<String>) =
        names.filter { SHOULDER.matches(it) && it !in diamond }

    private fun small(names: List<String>, diamond: List<String>) =
        names.filter { !SHOULDER.matches(it) && it !in diamond }

    /** The names shown, for tests (also while tucked away). */
    val names: List<String> get() = shownNames

    /** The buttons can be seen and touched (shown, and not tucked away). */
    val buttonsShown: Boolean
        get() = visibility == VISIBLE && listOf(leftSide, rightSide).any {
            it.root.visibility == VISIBLE && it.body.visibility == VISIBLE
        }

    /**
     * Four buttons where a cross (or diamond) has them, `ways` naming the top, right, bottom and
     * left one; a way without a shown button is left empty, so each keeps its place.
     */
    private fun cross(ways: List<String>, shown: List<String>): View {
        val cell = dp(SIZE_DP) + dp(CROSS_GAP_DP)
        val box = FrameLayout(context)
        val places = listOf(1 to 0, 2 to 1, 1 to 2, 0 to 1)
        for ((name, place) in ways.zip(places)) {
            if (name !in shown) continue
            box.addView(round(name, BUTTONS.getValue(name)), LayoutParams(dp(SIZE_DP), dp(SIZE_DP)).apply {
                leftMargin = place.first * cell
                topMargin = place.second * cell
            })
        }
        box.minimumWidth = 3 * cell - dp(CROSS_GAP_DP)
        box.minimumHeight = 3 * cell - dp(CROSS_GAP_DP)
        return box
    }

    /** Small buttons side by side (shoulders, START and SELECT). */
    private fun row(names: List<String>) = LinearLayout(context).apply {
        orientation = LinearLayout.HORIZONTAL
        for (name in names) {
            val pill = pill(name, BUTTONS.getValue(name))
            // Its width is given: a plain view asked to wrap takes all the room there is.
            addView(pill, LinearLayout.LayoutParams(pill.minimumWidth, dp(PILL_DP)).apply {
                setMargins(dp(GAP_DP / 2), 0, dp(GAP_DP / 2), 0)
            })
        }
    }

    private fun wrap(top: Float = 0f, bottom: Float = 0f) =
        LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT).apply {
            topMargin = dp(top)
            bottomMargin = dp(bottom)
        }

    private fun sp(value: Float) =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, value, resources.displayMetrics)

    /** A button of the cross or the diamond: the d-pad's as squares that make a cross, a face button round. */
    private fun round(name: String, button: Button) = key(
        name, button, if (name in DPAD) TouchKeyFace.BOX else TouchKeyFace.ROUND, sp(when (button.label.length) { 1 -> 17f; 2 -> 12f; else -> 9f })
    )

    private fun pill(name: String, button: Button): View {
        val size = sp(if (button.label.length > 2) 9f else 11f)
        return key(name, button, TouchKeyFace.BOX, size).apply {
            // As wide as its word needs, and never narrower than a shoulder button is.
            val paint = Paint().apply {
                textSize = size
                typeface = look.face ?: Typeface.DEFAULT_BOLD
                letterSpacing = .08f
            }
            minimumWidth = maxOf(dp(PILL_DP * 1.6f), (paint.measureText(button.label) + dp(20f)).toInt())
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun key(name: String, button: Button, shape: Int, textSize: Float): View {
        // A button the console gives a colour of its own (the PlayStation's symbols, the
        // Dreamcast's letters) keeps it; the plain ones take the theme's ink.
        val ink = if (look.oneInk || button.colour == TAB_INK) look.ink else button.colour
        val face = TouchKeyFace(button.label, shape, ink, look, dp(1f).toFloat(), textSize)
        return TouchKeyView(context, face).apply {
            tag = name
            contentDescription = name
            alpha = look.restAlpha
            setOnTouchListener { view, event ->
                when (event.actionMasked) {
                    MotionEvent.ACTION_DOWN -> {
                        view.alpha = 1f
                        face.held = true
                        view.invalidate()
                        press(button.code, true)
                    }
                    MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                        view.alpha = look.restAlpha
                        face.held = false
                        view.invalidate()
                        press(button.code, false)
                    }
                }
                true
            }
        }
    }

    private fun dp(value: Float) =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, resources.displayMetrics).toInt()

    companion object {
        private const val SIZE_DP = 40f
        private const val CROSS_GAP_DP = 2f
        private const val PILL_DP = 24f
        private const val GAP_DP = 8f
        private const val TAB_DP = 26f
        private const val EDGE_DP = 10f
        /** The buttons' ground and edge, the console's ([ReaderStyle]). */
        private const val FILL = ReaderStyle.TOUCH_FILL
        private const val EDGE = ReaderStyle.TOUCH_EDGE

        /** The preference that keeps the buttons tucked away. */
        const val KEY_TUCKED = "reader_touch_buttons_tucked"

        /** The tabs' tags, for tests: the right side's, and the left side's. */
        const val TAB = "tab"
        const val TAB_LEFT = "tab-left"

        private const val TAB_INK = 0xFFE8ECF2.toInt()

        /**
         * The buttons' colours and face for a screen. An app with themes sets this before a game's
         * screen is made (Furoshiki: its page's theme, GameActivity); otherwise the console's own
         * ([ReaderStyle]) with each button's colour.
         */
        @JvmStatic
        var lookOf: (Context) -> TouchKeyFace.Look = {
            TouchKeyFace.Look(FILL, EDGE, TAB_INK, TAB_INK, FILL, null, oneInk = false)
        }

        /** The d-pad's buttons: top, right, bottom, left. */
        private val DPAD = listOf("up", "right", "down", "left")

        /** Shoulder buttons (L, R, L1, R2, ZL…): above the cross or the diamond. */
        private val SHOULDER = Regex("z?[lr][12]?")

        /** Every button, as they are shown for a game played by touch (the console's: [Console]). */
        val ALL: List<String> get() = Console.TOUCH_ALL

        /** The buttons on the left side (the rest are on the right). */
        private val LEFT: Set<String> get() = Console.TOUCH_LEFT

        /** The face buttons where the console's controller has them: top, right, bottom, left. */
        private val FACE: List<String> get() = Console.TOUCH_FACE

        /** The console's buttons by the names scripts use ([Console.TOUCH_BUTTONS]). */
        val BUTTONS: Map<String, Button> get() = Console.TOUCH_BUTTONS
    }
}

/**
 * What an on-screen button shows, drawn on its centre: its ground (round, or a box with a small
 * corner) with a hairline, and on it an arrow, a controller's symbol or a word. The arrows of the
 * d-pad (▲ ▼ ◀ ▶), the tabs' (‹ ›), the PlayStation's ○ × □ △ and the menu's ≡ are shapes, so
 * each is in the middle whatever a font would make of it; a letter or a word is set by its own
 * measure, not its line's. Under a finger ([held]) the ground is the accent.
 */
class TouchKeyFace(
    var label: String,
    private val shape: Int,
    private val ink: Int,
    val look: Look,
    private val hairline: Float,
    private val textSize: Float,
) : Drawable() {
    /**
     * [fill] the ground, [edge] its hairline, [ink] what is on it; [accent] and [onAccent] under a
     * finger. [top]: a rule of this colour along a box's top, as the popup has one (0: none).
     * [cut]: a box's top right and bottom left corners are cut. [restAlpha]: how solid a button is
     * with no finger on it.
     */
    class Look(
        val fill: Int, val edge: Int, val ink: Int, val accent: Int, val onAccent: Int, val face: Typeface?, val oneInk: Boolean,
        val top: Int = 0, val cut: Boolean = false, val restAlpha: Float = 0.62f,
    )

    var held = false
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val path = Path()
    private val ground = Path()
    private val box = RectF()

    /** The button's own shape within its bounds, in [into]: what its ground fills. */
    fun outline(into: Path) {
        box.set(bounds)
        box.inset(hairline / 2, hairline / 2)
        into.rewind()
        if (shape == BOX && look.cut) {
            val c = hairline * 6.5f
            into.moveTo(box.left, box.top)
            into.lineTo(box.right - c, box.top)
            into.lineTo(box.right, box.top + c)
            into.lineTo(box.right, box.bottom)
            into.lineTo(box.left + c, box.bottom)
            into.lineTo(box.left, box.bottom - c)
            into.close()
        } else {
            val corner = if (shape == ROUND) minOf(box.width(), box.height()) / 2 else hairline * 3
            into.addRoundRect(box, corner, corner, Path.Direction.CW)
        }
    }

    override fun draw(canvas: Canvas) {
        outline(ground)
        paint.strokeCap = Paint.Cap.BUTT
        paint.style = Paint.Style.FILL
        paint.color = if (held) look.accent else look.fill
        canvas.drawPath(ground, paint)
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = hairline
        paint.color = if (held) look.accent else look.edge
        canvas.drawPath(ground, paint)
        if (shape == BOX && look.top != 0 && !held) {
            // The popup's rule along the top, as far as the cut corner.
            val rule = hairline * 2
            paint.strokeWidth = rule
            paint.color = look.top
            val end = if (look.cut) box.right - hairline * 6.5f else box.right
            canvas.drawLine(bounds.left.toFloat(), bounds.top + rule / 2, end + hairline / 2, bounds.top + rule / 2, paint)
        }

        val colour = if (held) look.onAccent else ink
        val cx = box.centerX()
        val cy = box.centerY()
        val r = minOf(box.width(), box.height()) * .2f // half of what a symbol takes
        paint.color = colour
        paint.strokeWidth = hairline * 2
        paint.strokeCap = Paint.Cap.ROUND
        paint.strokeJoin = Paint.Join.ROUND
        path.rewind()
        when (label) {
            // A filled arrow, its three corners the same way from the centre.
            "\u25b2", "\u25bc", "\u25c0", "\u25b6" -> {
                val turn = when (label) { "\u25b2" -> 0f; "\u25b6" -> 90f; "\u25bc" -> 180f; else -> 270f }
                // Between its corners' balance and its outline's middle, which is where the eye
                // has an arrow's centre; then turned.
                path.moveTo(cx, cy - r * .9f)
                path.lineTo(cx + r * .9f, cy + r * .6f)
                path.lineTo(cx - r * .9f, cy + r * .6f)
                path.close()
                paint.style = Paint.Style.FILL
                canvas.save()
                canvas.rotate(turn, cx, cy)
                canvas.drawPath(path, paint)
                canvas.restore()
            }
            "\u2039", "\u203a" -> {
                val way = if (label == "\u203a") 1f else -1f
                val h = box.height() * .2f
                path.moveTo(cx - way * h * .5f, cy - h)
                path.lineTo(cx + way * h * .5f, cy)
                path.lineTo(cx - way * h * .5f, cy + h)
                paint.style = Paint.Style.STROKE
                canvas.drawPath(path, paint)
            }
            "\u25cb" -> {
                paint.style = Paint.Style.STROKE
                canvas.drawCircle(cx, cy, r, paint)
            }
            "\u00d7" -> {
                paint.style = Paint.Style.STROKE
                val d = r * .85f
                canvas.drawLine(cx - d, cy - d, cx + d, cy + d, paint)
                canvas.drawLine(cx + d, cy - d, cx - d, cy + d, paint)
            }
            "\u25a1" -> {
                paint.style = Paint.Style.STROKE
                val d = r * .88f
                canvas.drawRect(cx - d, cy - d, cx + d, cy + d, paint)
            }
            "\u25b3" -> {
                paint.style = Paint.Style.STROKE
                path.moveTo(cx, cy - r * 1.05f)
                path.lineTo(cx + r * 1.05f, cy + r * .78f)
                path.lineTo(cx - r * 1.05f, cy + r * .78f)
                path.close()
                canvas.drawPath(path, paint)
            }
            "\u2261" -> {
                paint.style = Paint.Style.STROKE
                for (step in -1..1) canvas.drawLine(cx - r, cy + step * r * .7f, cx + r, cy + step * r * .7f, paint)
            }
            else -> {
                paint.style = Paint.Style.FILL
                paint.typeface = look.face ?: Typeface.DEFAULT_BOLD
                paint.textSize = textSize
                paint.textAlign = Paint.Align.CENTER
                paint.letterSpacing = if (label.length > 1) .08f else 0f
                // By the letters' own height (capitals and digits): the line's room above and
                // below them is not the same.
                val bounds = android.graphics.Rect()
                // A long name on a round button is a row for each word, made small enough for the circle.
                val rows = if (shape == ROUND) label.split(' ') else listOf(label)
                val widest = rows.maxOf { paint.measureText(it) }
                paint.textSize = textSize * labelScale(widest, textSize * (.7f + 1.1f * (rows.size - 1)), box.width(), box.height(), shape == ROUND)
                paint.getTextBounds("H", 0, 1, bounds)
                val step = paint.textSize * 1.1f
                rows.forEachIndexed { i, row ->
                    canvas.drawText(row, cx, cy + bounds.height() / 2f + (i - (rows.size - 1) / 2f) * step, paint)
                }
            }
        }
    }

    override fun setAlpha(alpha: Int) = Unit
    override fun setColorFilter(filter: ColorFilter?) = Unit
    @Deprecated("Deprecated in Java")
    override fun getOpacity() = PixelFormat.TRANSLUCENT

    companion object {
        const val ROUND = 0
        const val BOX = 1

        /** How much smaller a label of [w] by [h] is drawn to lie inside its button with a margin; at most 1. */
        fun labelScale(w: Float, h: Float, buttonWidth: Float, buttonHeight: Float, round: Boolean): Float {
            val fit = if (round) minOf(buttonWidth, buttonHeight) * .84f / kotlin.math.hypot(w, h)
            else minOf(buttonWidth * .84f / w, buttonHeight * .84f / h)
            return if (fit.isFinite()) minOf(1f, fit) else 1f
        }
    }
}

/**
 * An on-screen button: its [face] drawn at the view's size. A plain view, so whoever adds it
 * gives it its size.
 */
@SuppressLint("ViewConstructor")
class TouchKeyView(context: Context, val face: TouchKeyFace) : View(context) {
    override fun onDraw(canvas: Canvas) {
        face.setBounds(0, 0, width, height)
        face.draw(canvas)
    }
}
