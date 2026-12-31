// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.content.SharedPreferences
import android.graphics.drawable.ColorDrawable
import android.graphics.drawable.StateListDrawable
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.View
import android.widget.TextView
import io.github.sommepo.furoshiki.reader.ReaderSettings

/**
 * Draws a game's keys as they are drawn wherever they are: along the foot of a second display, in the
 * drawer over a game on one display, behind the icon in a corner of a console's lower screen and on
 * the companion's page. In the page's theme ([ShelfLook]): cells between hairlines on its ground, a
 * key that is switched on filled with its ink. They take one row where their words fit it, else as
 * many as they need ([KeyRows]).
 */
object LowerKeys {
    private const val KEY = "lower_keys"

    /** A key: what it says, whether it is on now and what it says then, and what it does. */
    class Key(
        val label: String, val on: (() -> Boolean)? = null, val labelOn: String? = null,
        /** Said to a screen reader in place of a shortened [label] ("Menu" for "Game menu"). */
        val says: String? = null,
        /** Whether the key is shown now; asked again every second while the bar is on screen. */
        val shown: (() -> Boolean)? = null,
        val act: () -> Unit,
    )

    /**
     * Returns whether the in-game toolbar is enabled (Settings › Controls › Toolbar). Stored in
     * shared reader settings for cross-process reads, falling back to the legacy `"game"` prefs key
     * until changed.
     */
    fun wanted(context: Context): Boolean = ReaderSettings.fresh(context)
        .getBoolean(KEY_NOW, context.getSharedPreferences("game", Context.MODE_PRIVATE).getBoolean(KEY, true))

    fun want(context: Context, on: Boolean) = ReaderSettings.fresh(context).edit().putBoolean(KEY_NOW, on).commit()

    private const val KEY_NOW = "furoshiki_lower_keys"

    /** The bars on screen, each by what paints it. */
    private val bars = ArrayList<() -> Unit>()

    /** What a key says or whether it is on has changed by something other than a press of it. */
    fun repaint() = bars.toList().forEach { it() }

    /** The bar with [keys]. */
    fun view(context: Context, keys: List<Key>): View {
        val density = context.resources.displayMetrics.density
        val look = ShelfLook.of(context)
        val face = ShelfLook.mono(context)
        val main = Handler(Looper.getMainLooper())
        val rule = maxOf(1, (density / 2).toInt())
        // The hairlines are the bar's own ground, seen between the keys.
        val bar = KeyRows(context, (KEY_DP * density).toInt(), rule).apply {
            setBackgroundColor(ShelfLook.over(look.rule, look.ground))
            setPadding(0, rule, 0, 0)
        }
        val views = ArrayList<Pair<Key, TextView>>()
        fun paint() {
            for ((key, view) in views) {
                val visibility = if (key.shown?.invoke() != false) View.VISIBLE else View.GONE
                if (view.visibility != visibility) view.visibility = visibility
                val on = key.on?.invoke() == true
                val word = (if (on) key.labelOn else null) ?: key.label
                if (view.text.toString() != word.uppercase()) view.text = word.uppercase()
                view.contentDescription = key.says ?: word
                if (view.isActivated != on || view.background == null) {
                    view.isActivated = on
                    view.setTextColor(if (on) look.ground else look.ink)
                    view.background = StateListDrawable().apply {
                        if (!on) addState(intArrayOf(android.R.attr.state_pressed), ColorDrawable(look.raised))
                        addState(intArrayOf(), ColorDrawable(if (on) look.ink else look.ground))
                    }
                }
            }
        }
        for (key in keys) {
            val view = TextView(context).apply {
                typeface = face
                gravity = Gravity.CENTER
                letterSpacing = .08f
                textSize = 12f
                maxLines = 1
                val pad = (10 * density).toInt()
                setPadding(pad, 0, pad, 0)
                setOnClickListener {
                    key.act()
                    // Again after a moment: some changes (the stats' pause) come a little later.
                    paint()
                    main.postDelayed({ paint() }, 250)
                }
            }
            views += key to view
            bar.addView(view)
        }
        paint()
        val again: () -> Unit = { paint() }
        val settings = ReaderSettings(context).preferences
        val changed = SharedPreferences.OnSharedPreferenceChangeListener { _, _ -> paint() }
        // Keys that come and go (OCR's, once the game turns out to have no script) follow the
        // game while the bar is attached.
        val tick = object : Runnable {
            override fun run() {
                paint()
                main.postDelayed(this, 1000)
            }
        }
        bar.addOnAttachStateChangeListener(object : View.OnAttachStateChangeListener {
            override fun onViewAttachedToWindow(v: View) {
                bars += again
                settings.registerOnSharedPreferenceChangeListener(changed)
                if (keys.any { it.shown != null }) main.postDelayed(tick, 1000)
            }

            override fun onViewDetachedFromWindow(v: View) {
                bars -= again
                settings.unregisterOnSharedPreferenceChangeListener(changed)
                main.removeCallbacks(tick)
            }
        })
        return bar
    }

    /** A key's height: a thumb finds it without looking. */
    private const val KEY_DP = 56
}
