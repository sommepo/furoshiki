// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.os.Bundle
import android.widget.LinearLayout
import org.readers.app.R
import org.readers.app.reader.ReaderSession

/** The backlog as a screen of its own ([BacklogView]). */
class ReaderBacklogActivity : ReaderScreen() {
    override val titleRes = R.string.reader_backlog

    private lateinit var backlog: BacklogView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val game = intent.getStringExtra(EXTRA_GAME) ?: ReaderSession.gameKey
        backlog = BacklogView(this, game, textScale = 1.45f, search = intent.getStringExtra(EXTRA_SEARCH).orEmpty(), offerAnkiSetup = { message -> offerAnkiSetup(message) }) {
            startActivity(android.content.Intent(this, DictionaryManagerActivity::class.java))
        }
        content.addView(backlog, LinearLayout.LayoutParams(MATCH, 0, 1f))
        overGame()
        current = this
    }

    /**
     * The screen as a solid panel over the game, the game still seen round it, and a tap outside
     * the panel closes it. No header: the back arrow goes at the start of the search row, so the
     * lines have the height. The window is only see-through where the app's manifest gives this
     * screen a translucent theme.
     */
    private fun overGame() {
        val panel = content.parent as? android.view.ViewGroup ?: return
        val frame = panel.parent as? android.view.ViewGroup ?: return
        val ground = (panel.background as? android.graphics.drawable.ColorDrawable)?.color
            ?: com.google.android.material.color.MaterialColors.getColor(panel, com.google.android.material.R.attr.colorSurface)
        panel.setBackgroundColor(androidx.core.graphics.ColorUtils.setAlphaComponent(ground, 255))
        // The header and the rule under it give their room to the lines.
        for (i in 0 until panel.childCount) panel.getChildAt(i).takeIf { it !== content }?.visibility = android.view.View.GONE
        val arrow = toolbar.navigationIcon
        if (arrow != null) {
            toolbar.navigationIcon = null
            backlog.addLeading(android.widget.ImageButton(this).apply {
                setImageDrawable(arrow)
                background = null
                contentDescription = getString(R.string.reader_back)
                setPadding(dp(8f), dp(8f), dp(8f), dp(8f))
                setOnClickListener { finish() }
            })
        }
        // Taps on the panel stay there; only the space round it closes. Neither takes the focus from the
        // list, or Android would shade the whole window at the first press of the d-pad.
        panel.isClickable = true
        panel.isFocusable = false
        frame.removeView(panel)
        val outside = android.widget.FrameLayout(this).apply {
            setOnClickListener { finish() }
            isFocusable = false
        }
        val wide = resources.displayMetrics.widthPixels > resources.displayMetrics.heightPixels
        outside.addView(panel, android.widget.FrameLayout.LayoutParams(MATCH, MATCH).apply {
            setMargins(dp(if (wide) 32f else 8f), dp(12f), dp(if (wide) 32f else 8f), dp(12f))
        })
        frame.addView(outside, android.view.ViewGroup.LayoutParams(MATCH, MATCH))
        backlog.focusLines()
    }

    /** A card that could not be made because Anki is not set up: the reason, and a button that opens Anki setup. */
    private fun offerAnkiSetup(message: String): Boolean {
        if (isFinishing || isDestroyed) return false
        return runCatching {
            SheetBuilder(this)
                .setTitle(R.string.reader_card_failed_title)
                .setMessage(message)
                .setPositiveButton(R.string.reader_card_open_anki_setup) { _, _ ->
                    startActivity(android.content.Intent(this, AnkiSetupActivity::class.java))
                }
                .setNegativeButton(R.string.reader_card_not_now, null)
                .show()
        }.isSuccess
    }

    override fun onDestroy() {
        if (current === this) current = null
        main.removeCallbacks(edge)
        backlog.release()
        super.onDestroy()
    }

    // ---- Without a finger on it: the d-pad goes by line and word, the stick scrolls, and so does the pointer at an edge ----

    private val main = android.os.Handler(android.os.Looper.getMainLooper())
    private var edgeStep = 0
    private val edge = object : Runnable {
        override fun run() {
            if (edgeStep == 0) return
            backlog.scrollLines(edgeStep, smooth = false)
            main.postDelayed(this, 16)
        }
    }

    override fun dispatchKeyEvent(event: android.view.KeyEvent): Boolean {
        val editing = currentFocus is android.widget.EditText
        if (!editing) {
            // Also over an open popup, as on a computer: Left and Right go on to the next word.
            val step = when (event.keyCode) {
                android.view.KeyEvent.KEYCODE_DPAD_RIGHT -> 1
                android.view.KeyEvent.KEYCODE_DPAD_LEFT -> -1
                else -> 0
            }
            if (step != 0) {
                if (event.action == android.view.KeyEvent.ACTION_DOWN) backlog.stepWord(step)
                return true
            }
            val line = when (event.keyCode) {
                android.view.KeyEvent.KEYCODE_DPAD_DOWN -> 1
                android.view.KeyEvent.KEYCODE_DPAD_UP -> -1
                else -> 0
            }
            if (line != 0) {
                if (event.action == android.view.KeyEvent.ACTION_DOWN) backlog.moveSelection(line)
                return true
            }
        }
        if (!backlog.lookups.isOpen && !editing) {
            val delta = when (event.keyCode) {
                android.view.KeyEvent.KEYCODE_BUTTON_R1, android.view.KeyEvent.KEYCODE_PAGE_DOWN -> 6
                android.view.KeyEvent.KEYCODE_BUTTON_L1, android.view.KeyEvent.KEYCODE_PAGE_UP -> -6
                else -> 0
            }
            if (delta != 0) {
                if (event.action == android.view.KeyEvent.ACTION_DOWN) backlog.moveSelection(delta)
                return true
            }
            if (event.keyCode == android.view.KeyEvent.KEYCODE_BUTTON_A || event.keyCode == android.view.KeyEvent.KEYCODE_ENTER) {
                if (event.action == android.view.KeyEvent.ACTION_DOWN) backlog.lookupSelected()
                return true
            }
            if (event.keyCode == android.view.KeyEvent.KEYCODE_BUTTON_START ||
                event.keyCode == android.view.KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE) {
                if (event.action == android.view.KeyEvent.ACTION_DOWN) backlog.replaySelected()
                return true
            }
            if (event.keyCode == android.view.KeyEvent.KEYCODE_BUTTON_Y) {
                if (event.action == android.view.KeyEvent.ACTION_DOWN) backlog.toggleSelectedCounted()
                return true
            }
            if (event.keyCode == android.view.KeyEvent.KEYCODE_BUTTON_SELECT || event.keyCode == android.view.KeyEvent.KEYCODE_DEL) {
                // It asks first; the same key again within a few seconds deletes (BacklogView).
                if (event.action == android.view.KeyEvent.ACTION_DOWN && event.repeatCount == 0) backlog.clearDuplicates()
                return true
            }
        }
        if (event.keyCode == android.view.KeyEvent.KEYCODE_BUTTON_B && !backlog.lookups.isOpen) {
            if (event.action == android.view.KeyEvent.ACTION_UP) finish()
            return true
        }
        return super.dispatchKeyEvent(event)
    }

    override fun dispatchGenericMotionEvent(event: android.view.MotionEvent): Boolean {
        if (event.isFromSource(android.view.InputDevice.SOURCE_JOYSTICK) && event.action == android.view.MotionEvent.ACTION_MOVE) {
            // The left stick scrolls, faster the further it is pushed.
            val y = event.getAxisValue(android.view.MotionEvent.AXIS_Y)
            edgeStep = if (kotlin.math.abs(y) > 0.25f && !backlog.lookups.isOpen) (y * kotlin.math.abs(y) * 34).toInt() else 0
            main.removeCallbacks(edge)
            if (edgeStep != 0) main.post(edge)
            return true
        }
        if (event.isFromSource(android.view.InputDevice.SOURCE_CLASS_POINTER) &&
            (event.action == android.view.MotionEvent.ACTION_HOVER_MOVE || event.action == android.view.MotionEvent.ACTION_HOVER_EXIT)) {
            // The pointer held near the top or the foot of the lines scrolls them that way.
            val place = IntArray(2).also { backlog.getLocationOnScreen(it) }
            val y = event.rawY - place[1]
            val band = backlog.height * 0.1f
            edgeStep = when {
                event.action == android.view.MotionEvent.ACTION_HOVER_EXIT || backlog.lookups.isOpen -> 0
                y < band -> -((band - y) / band * 26).toInt() - 2
                y > backlog.height - band -> ((y - (backlog.height - band)) / band * 26).toInt() + 2
                else -> 0
            }
            main.removeCallbacks(edge)
            if (edgeStep != 0) main.post(edge)
        }
        return super.dispatchGenericMotionEvent(event)
    }

    @Deprecated("Deprecated in Java")
    override fun onBackPressed() {
        if (backlog.lookups.isOpen) backlog.lookups.close() else super.onBackPressed()
    }

    companion object {
        const val EXTRA_GAME = "game"

        /** What its search field starts with. */
        const val EXTRA_SEARCH = "search"

        /** The backlog screen that is open, for the key that opens it, moves it and closes it. */
        var current: ReaderBacklogActivity? = null
            private set
    }
}
