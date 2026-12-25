// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.reader.ui

import android.app.Activity
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Typeface
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import io.github.sommepo.furoshiki.Device
import io.github.sommepo.furoshiki.HomeScreen
import io.github.sommepo.furoshiki.R
import io.github.sommepo.furoshiki.ShelfLook

/** The head of a native screen, as the page's (front.css, #head): the network, battery and time over a rule with the accent's mark. */
internal class ScreenHead(activity: Activity, look: ShelfLook.Look, mono: Typeface) : LinearLayout(activity) {
    private val density = resources.displayMetrics.density
    private val rule = Paint().apply { color = look.rule }
    private val mark = Paint().apply { color = look.accent }
    private val status = words(activity, mono, look.muted)
    private val clock = words(activity, mono, look.ink)

    private val changes = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) = say()
    }

    init {
        orientation = HORIZONTAL
        gravity = Gravity.END or Gravity.CENTER_VERTICAL
        minimumHeight = (38 * density).toInt()
        setPadding(0, 0, 0, (2 * density).toInt())
        addView(status)
        addView(clock, LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT).apply { marginStart = (18 * density).toInt() })
        setWillNotDraw(false)
        say()
    }

    private fun words(context: Context, mono: Typeface, colour: Int) = TextView(context).apply {
        typeface = mono
        letterSpacing = .14f
        isAllCaps = true
        setTextColor(colour)
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f)
    }

    private fun say() {
        val now = Device.status(context)
        val narrow = resources.configuration.screenWidthDp < 600
        val battery = now.optInt("battery", -1)
        status.text = listOf(
            if (narrow) "" else context.getString(if (now.optBoolean("wifi")) R.string.head_wifi else if (now.optBoolean("online")) R.string.head_online else R.string.head_no_network),
            if (battery < 0) "" else "$battery%" + if (now.optBoolean("charging") && !narrow) " " + context.getString(R.string.head_charging) else "",
        ).filter { it.isNotEmpty() }.joinToString(" \u00b7 ")
        clock.text = android.text.format.DateFormat.format("H:mm", java.util.Date())
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        // Android sends each of these to every app that listens; nothing else can send them.
        context.registerReceiver(changes, IntentFilter(Intent.ACTION_TIME_TICK).apply {
            addAction(Intent.ACTION_BATTERY_CHANGED)
            addAction(Intent.ACTION_TIME_CHANGED)
        })
        say()
    }

    override fun onDetachedFromWindow() {
        runCatching { context.unregisterReceiver(changes) }
        super.onDetachedFromWindow()
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        canvas.drawRect(0f, height - 1f, width.toFloat(), height.toFloat(), rule)
        canvas.drawRect(0f, height - 2 * density, 56 * density, height.toFloat(), mark)
    }
}

/** The page's places (Library, Statistics, Settings) at the left of a native screen that was opened from it, on a wide screen. */
internal object ScreenRail {
    fun addTo(activity: Activity, root: LinearLayout, look: ShelfLook.Look) {
        if (!activity.intent.getBooleanExtra(ReaderScreen.EXTRA_FROM_PAGE, false)) return
        val density = activity.resources.displayMetrics.density
        val wide = (51 * density).toInt()
        val face = ShelfLook.display(activity)
        val rail = LinearLayout(activity).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(look.ground)
        }
        val places = listOf(
            R.string.place_library to HomeScreen.OPEN_LIBRARY, R.string.place_statistics to HomeScreen.OPEN_STATISTICS,
            R.string.place_settings to HomeScreen.OPEN_SETTINGS,
        )
        // Statistics has its own native page behind the page's; every other screen is a page of Settings.
        val now = if (activity is ReaderStatsActivity || activity is ReaderGamesActivity) HomeScreen.OPEN_STATISTICS else HomeScreen.OPEN_SETTINGS
        for ((name, what) in places) {
            if (rail.childCount > 0) rail.addView(View(activity).apply { setBackgroundColor(look.rule) }, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 1))
            rail.addView(Place(activity, activity.getString(name).uppercase(), face, look, what == now).apply {
                contentDescription = activity.getString(name)
                setOnClickListener { HomeScreen.openPage(activity, what) }
            }, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
        }
        val line = View(activity).apply { setBackgroundColor(look.rule) }
        fun place() {
            val shown = activity.resources.configuration.run { screenWidthDp >= 600 && screenWidthDp > screenHeightDp }
            rail.visibility = if (shown) View.VISIBLE else View.GONE
            line.visibility = rail.visibility
            (root.layoutParams as? ViewGroup.MarginLayoutParams)?.let {
                val start = if (shown) wide else 0
                if (it.leftMargin != start) {
                    it.leftMargin = start
                    root.layoutParams = it
                }
            }
        }
        root.addOnAttachStateChangeListener(object : View.OnAttachStateChangeListener {
            override fun onViewAttachedToWindow(view: View) {
                root.removeOnAttachStateChangeListener(this)
                root.post {
                    val frame = root.parent as? FrameLayout ?: return@post
                    // Beside a camera cutout the rail is wider by it; the screen's own content keeps clear by itself.
                    val cut = root.rootWindowInsets?.displayCutout?.safeInsetLeft ?: 0
                    rail.setPadding(cut, 0, 0, 0)
                    frame.addView(rail, FrameLayout.LayoutParams(wide + cut, ViewGroup.LayoutParams.MATCH_PARENT))
                    frame.addView(line, FrameLayout.LayoutParams(1, ViewGroup.LayoutParams.MATCH_PARENT).apply { leftMargin = wide + cut })
                    place()
                }
            }

            override fun onViewDetachedFromWindow(view: View) = Unit
        })
        root.addOnLayoutChangeListener { _, _, _, _, _, _, _, _, _ -> if (rail.parent != null) root.post { place() } }
    }

    /** One place: its name upright from the foot up, the one shown in the ground's colour on the ink. */
    private class Place(context: Context, private val name: String, face: Typeface, look: ShelfLook.Look, on: Boolean) : View(context) {
        private val words = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            typeface = face
            textSize = 11 * resources.displayMetrics.scaledDensity
            letterSpacing = .2f
            textAlign = Paint.Align.CENTER
            color = if (on) look.ground else look.muted
        }

        init {
            setBackgroundColor(if (on) look.ink else look.ground)
            isClickable = true
            isFocusable = false // a controller leaves with Back; the rows keep its focus
        }

        override fun onDraw(canvas: Canvas) {
            canvas.save()
            canvas.rotate(-90f, width / 2f, height / 2f)
            canvas.drawText(name, width / 2f, height / 2f - (words.ascent() + words.descent()) / 2, words)
            canvas.restore()
        }
    }
}
