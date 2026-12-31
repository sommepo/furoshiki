// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.reader.ui

import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.drawable.Drawable
import android.view.View
import io.github.sommepo.furoshiki.R
import io.github.sommepo.furoshiki.reader.Console

/**
 * The console's look for the word popup, the question about a card's audio and the pointer, in
 * the place of a reader app's file of this name: each console's is its fork's drawing, chosen by
 * the console this process plays. A new console adds its look here and in [Console].
 */
object ConsoleLook {
    interface Look {
        fun ground(density: Float): Drawable
        fun rule(density: Float): Drawable
        fun entry(density: Float, first: Boolean, head: View): Drawable?
        fun drawPointer(canvas: Canvas, paint: Paint, x: Float, y: Float, size: Float)
    }

    private val look: Look get() = when (Console.KEY) {
        "dc", "saturn" -> DreamcastLook
        "3ds", "nds" -> ThreeDsLook // melonDS Reader's look is Azahar Reader's
        "ps1", "psvita" -> PlayStationLook // Vita3K Reader's look is Station Reader's
        "ps2" -> Ps2Look
        else -> PspLook
    }

    fun ground(density: Float): Drawable = look.ground(density)

    fun rule(density: Float): Drawable = look.rule(density)

    fun entry(density: Float, first: Boolean, head: View): Drawable? = look.entry(density, first, head)

    /** The console's pointer; in a game played with a mouse, the usual mouse arrow. */
    fun drawPointer(canvas: Canvas, paint: Paint, x: Float, y: Float, size: Float) {
        if (io.github.sommepo.furoshiki.Places.hasMouse(Console.KEY)) {
            drawArrow(canvas, paint, x, y, size)
        } else {
            look.drawPointer(canvas, paint, x, y, size)
        }
    }

    /** The mouse arrow with its tip at the place it points at, as the desktop's Style::DrawArrow. */
    private fun drawArrow(canvas: Canvas, paint: Paint, x: Float, y: Float, size: Float) {
        val unit = size * 0.8f / 19
        val arrow = android.graphics.Path()
        ARROW.forEachIndexed { at, (dx, dy) ->
            if (at == 0) arrow.moveTo(x + dx * unit, y + dy * unit) else arrow.lineTo(x + dx * unit, y + dy * unit)
        }
        arrow.close()
        val pen = Paint(Paint.ANTI_ALIAS_FLAG)
        pen.color = android.graphics.Color.WHITE
        canvas.drawPath(arrow, pen)
        pen.style = Paint.Style.STROKE
        pen.strokeWidth = unit * 1.2f
        pen.strokeJoin = Paint.Join.ROUND
        pen.color = android.graphics.Color.BLACK
        canvas.drawPath(arrow, pen)
    }

    private val ARROW = listOf(0f to 0f, 0f to 16f, 3.8f to 12.6f, 6.3f to 18.4f, 8.8f to 17.3f, 6.3f to 11.7f, 11.4f to 11.7f)

    /** Standalone reader screens whose toolbar titles omit the "Settings · " prefix. */
    private val OWN_HEADER = setOf("ReaderStatsActivity", "ReaderBacklogActivity", "ReaderStartActivity")

    /**
     * Styles a reader activity ([ReaderScreen]: settings pages, Dictionaries, Anki setup,
     * Statistics, Game scripts, CRT filter) as the home page: its colours ([theme]), its faces,
     * the whole screen without the system's bars, and [ScreenHead] over a line with the back arrow
     * and "Settings · Section". Rows a list adds later are styled as they come into it.
     */
    @Suppress("UNUSED_PARAMETER")
    fun dressScreen(activity: android.app.Activity, root: android.widget.LinearLayout,
                    toolbar: com.google.android.material.appbar.MaterialToolbar, back: () -> Unit) {
        val look = io.github.sommepo.furoshiki.ShelfLook.of(activity)
        val text = io.github.sommepo.furoshiki.ShelfLook.text(activity)
        val mono = io.github.sommepo.furoshiki.ShelfLook.mono(activity)
        val display = io.github.sommepo.furoshiki.ShelfLook.display(activity)
        val overGame = activity is ReaderBacklogActivity
        root.setBackgroundColor(look.ground)
        activity.window.statusBarColor = look.ground
        activity.window.navigationBarColor = look.ground
        // Dark marks on a light ground (Paper). Once the window has its frame: it has none yet here.
        val marks = android.view.WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS or android.view.WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS
        root.post {
            runCatching {
                val bars = activity.window.decorView.windowInsetsController ?: return@runCatching
                bars.setSystemBarsAppearance(if (look.light) marks else 0, marks)
                bars.systemBarsBehavior = android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
                bars.hide(android.view.WindowInsets.Type.systemBars())
            }
        }
        val margin = activity.resources.getDimensionPixelSize(R.dimen.shelf_margin)
        toolbar.setBackgroundColor(look.ground)
        toolbar.setTitleTextColor(look.ink)
        toolbar.setSubtitleTextColor(look.muted)
        toolbar.navigationIcon?.mutate()?.setTint(look.ink)
        toolbar.overflowIcon = toolbar.overflowIcon?.mutate()?.apply { setTint(look.ink) }
        toolbar.contentInsetStartWithNavigation = 0
        toolbar.titleMarginStart = 0
        toolbar.setPadding((margin - 14 * activity.resources.displayMetrics.density).toInt().coerceAtLeast(0), 0, margin, 0)
        if (!overGame) {
            root.addView(ScreenHead(activity, look, mono), 0, android.widget.LinearLayout.LayoutParams(
                android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.WRAP_CONTENT).apply {
                marginStart = margin
                marginEnd = margin
            })
            ScreenRail.addTo(activity, root, look)
        }
        // "Settings · Reading" for a page of the settings; "Settings" itself and the screens that
        // are no page of them keep their own name. A phone has room for the section alone.
        val narrow = activity.resources.configuration.screenWidthDp < 720
        val prefix = if (narrow || activity.javaClass.simpleName in OWN_HEADER) "" else activity.getString(R.string.reader_title)
        val header = object : android.text.method.TransformationMethod {
            override fun getTransformation(source: CharSequence?, view: View?): CharSequence {
                val name = source?.toString().orEmpty()
                return (if (prefix.isEmpty() || name == prefix || name.isEmpty()) name else "$prefix · $name").uppercase()
            }

            override fun onFocusChanged(view: View?, sourceText: CharSequence?, focused: Boolean, direction: Int, previouslyFocusedRect: android.graphics.Rect?) = Unit
        }
        lateinit var rowsOf: androidx.recyclerview.widget.RecyclerView.OnChildAttachStateChangeListener
        fun dress(view: View, inToolbar: Boolean) {
            if (view is ScreenHead) return
            // A row that scrolls into a list changes no layout above it: styled as it is attached.
            if (view is androidx.recyclerview.widget.RecyclerView && view.getTag(R.id.shelf_dressed) == null) {
                view.setTag(R.id.shelf_dressed, true)
                view.addOnChildAttachStateChangeListener(rowsOf)
            }
            if (view is android.view.ViewGroup) {
                val bar = inToolbar || view === toolbar
                for (i in 0 until view.childCount) dress(view.getChildAt(i), bar)
            }
            if (view !is android.widget.TextView || view.getTag(R.id.shelf_dressed) != null) return
            view.setTag(R.id.shelf_dressed, true)
            when {
                // A button a screen puts in its header (Cores' Core settings) keeps its words:
                // only the title and subtitle take the "Settings · " header.
                inToolbar && view.isClickable -> {
                    view.typeface = mono
                    view.letterSpacing = .1f
                    view.isAllCaps = true
                    view.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 13f)
                }
                // The header: the title in the display face as on the page; the subtitle small tracked capitals, muted.
                inToolbar -> {
                    val subtitle = toolbar.subtitle != null && view.text?.toString() == toolbar.subtitle?.toString()
                    view.typeface = if (subtitle) mono else display
                    view.letterSpacing = if (subtitle) .14f else .04f
                    view.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, if (subtitle) 12f else 15f)
                    // The display face stands low in its line: its capitals are brought level with the arrow.
                    if (!subtitle) view.translationY = -.24f * view.textSize
                    view.transformationMethod = if (subtitle) {
                        android.text.method.SingleLineTransformationMethod.getInstance().let { _ ->
                            object : android.text.method.TransformationMethod by header {
                                override fun getTransformation(source: CharSequence?, v: View?) = source?.toString().orEmpty().uppercase()
                            }
                        }
                    } else header
                }
                // What a row is set to, a slider's value, a key: small tracked capitals.
                view.id == android.R.id.summary || view.id == R.id.reader_stepper -> view.typeface = mono
                view is android.widget.Button && view !is android.widget.CompoundButton -> {
                    view.typeface = mono
                    view.letterSpacing = .1f
                    view.isAllCaps = true
                    view.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 13f)
                }
                view is android.widget.EditText -> view.typeface = text
                else -> view.typeface = text
            }
        }
        rowsOf = object : androidx.recyclerview.widget.RecyclerView.OnChildAttachStateChangeListener {
            override fun onChildViewAttachedToWindow(view: View) = dress(view, false)
            override fun onChildViewDetachedFromWindow(view: View) = Unit
        }
        root.viewTreeObserver.addOnGlobalLayoutListener { dress(root, false) }
        dress(root, false)
    }

    /** The key of the page's theme, and its colours over the reader's own ([dressScreen] has the rest). */
    private val OVERLAYS = mapOf(
        "kon" to R.style.ThemeOverlay_Reader_Kon, "mono" to R.style.ThemeOverlay_Reader_Mono,
        "paper" to R.style.ThemeOverlay_Reader_Paper, "solarized" to R.style.ThemeOverlay_Reader_Solarized,
        "nocturne" to R.style.ThemeOverlay_Reader_Nocturne,
    )

    /** The colours of the home page's theme, to lay over Theme.Reader. */
    fun overlay(context: android.content.Context): Int? = OVERLAYS[io.github.sommepo.furoshiki.ShelfLook.key(context)]

    /**
     * The theme of the reader's own pages ([ReaderScreen]), set before they are made: the
     * reader's, in the colours of the theme the home page has (Kon, Mono, Paper, Solarized).
     */
    fun theme(activity: android.app.Activity) {
        // The backlog is a panel over the game: its window stays see-through round it.
        activity.setTheme(if (activity is ReaderBacklogActivity) R.style.Theme_Reader_OverGame else R.style.Theme_Reader)
        overlay(activity)?.let { activity.theme.applyStyle(it, true) }
    }
}
