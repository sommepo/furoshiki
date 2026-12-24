// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.View
import android.widget.LinearLayout
import android.widget.TextView

/**
 * Bottom-edge action toolbar for the secondary display (or single-screen drawer) during gameplay,
 * providing quick touch hotkeys such as pause emulation, pause stats, backlog, line toggle, and
 * guide. Active toggles render filled; the trackpad occupies the space above the bar.
 */
object LowerKeys {
    private const val KEY = "lower_keys"

    /**
     * Toolbar button definition: label text, optional active-state predicate and active label
     * (e.g. "Resume" when paused), accessibility label, and click handler.
     */
    class Key(
        val label: String, val on: (() -> Boolean)? = null, val labelOn: String? = null,
        /** Accessibility description when [label] is abbreviated (e.g. "Menu" -> "Game menu"). */
        val says: String? = null,
        /** Whether the key is shown now; checked again every second while the bar is on screen. */
        val shown: (() -> Boolean)? = null,
        val act: () -> Unit,
    )

    /**
     * Returns whether the in-game toolbar is enabled (Settings › Controls › Toolbar). Stored in
     * shared reader settings for cross-process reads, falling back to the legacy `"game"` prefs key
     * until changed.
     */
    fun wanted(context: Context): Boolean = io.github.sommepo.furoshiki.reader.ReaderSettings.fresh(context)
        .getBoolean(KEY_NOW, context.getSharedPreferences("game", Context.MODE_PRIVATE).getBoolean(KEY, true))

    fun want(context: Context, on: Boolean) =
        io.github.sommepo.furoshiki.reader.ReaderSettings.fresh(context).edit().putBoolean(KEY_NOW, on).commit()

    private const val KEY_NOW = "furoshiki_lower_keys"

    /**
     * The bar with [keys]. With [rows], for a device with one display, the keys take as many rows
     * as their words need ([KeyRows]); a second display has them in one row, their words made smaller.
     */
    fun view(context: Context, keys: List<Key>, rows: Boolean = false): View {
        val density = context.resources.displayMetrics.density
        val main = Handler(Looper.getMainLooper())
        val row = (if (rows) KeyRows(context, (48 * density).toInt(), (6 * density).toInt()) else LinearLayout(context).apply {
            orientation = LinearLayout.HORIZONTAL
            isBaselineAligned = false
        }).apply {
            setBackgroundColor(0xE6101A3A.toInt())
            val pad = (8 * density).toInt()
            setPadding(pad, pad, pad, pad)
        }
        val views = ArrayList<Pair<Key, TextView>>()
        fun paint() {
            for ((key, view) in views) {
                val visible = key.shown?.invoke() != false
                val visibility = if (visible) View.VISIBLE else View.GONE
                if (view.visibility != visibility) view.visibility = visibility
                val on = key.on?.invoke() == true
                // Update label text along with fill state when an active label is provided.
                val word = (if (on) key.labelOn else null) ?: key.label
                if (view.text.toString() != word.uppercase()) view.text = word.uppercase()
                view.contentDescription = key.says ?: word
                view.setTextColor(if (on) 0xFF101A3A.toInt() else 0xFFECE5D3.toInt())
                view.background = GradientDrawable().apply {
                    setColor(if (on) 0xFFD9472B.toInt() else Color.TRANSPARENT)
                    setStroke(1, if (on) 0xFFD9472B.toInt() else 0x66ECE5D3)
                }
            }
        }
        for (key in keys) {
            val view = TextView(context).apply {
                text = key.label.uppercase()
                typeface = Typeface.MONOSPACE
                gravity = Gravity.CENTER
                if (rows) {
                    letterSpacing = .08f
                    textSize = 12f
                    maxLines = 1
                    val pad = (12 * density).toInt()
                    setPadding(pad, 0, pad, 0)
                } else {
                    // Auto-size between 9sp and 12sp so single-word labels stay on one line even on
                    // narrow displays with many buttons.
                    letterSpacing = if (keys.size > 8) .04f else .08f
                    maxLines = if (' ' in key.label || key.labelOn?.contains(' ') == true) 2 else 1
                    setAutoSizeTextTypeUniformWithConfiguration(9, 12, 1, android.util.TypedValue.COMPLEX_UNIT_SP)
                }
                setOnClickListener {
                    key.act()
                    // Repaint immediately and again after a short delay for async state changes (e.g. stats pause).
                    paint()
                    main.postDelayed({ paint() }, 250)
                }
            }
            views += key to view
            if (rows) row.addView(view) else row.addView(view, LinearLayout.LayoutParams(0, (58 * density).toInt(), 1f).apply {
                marginStart = (3 * density).toInt()
                marginEnd = (3 * density).toInt()
            })
        }
        paint()
        // Keys that come and go (OCR's, once the game turns out to have no script) follow the
        // game while the bar is attached.
        if (keys.any { it.shown != null }) {
            val tick = object : Runnable {
                override fun run() {
                    paint()
                    main.postDelayed(this, 1000)
                }
            }
            row.addOnAttachStateChangeListener(object : View.OnAttachStateChangeListener {
                override fun onViewAttachedToWindow(v: View) { main.postDelayed(tick, 1000) }
                override fun onViewDetachedFromWindow(v: View) { main.removeCallbacks(tick) }
            })
        }
        return row
    }
}
