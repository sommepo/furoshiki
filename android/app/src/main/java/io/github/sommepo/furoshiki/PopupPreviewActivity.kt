// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.Activity
import android.app.ActivityManager
import android.content.SharedPreferences
import android.graphics.Color
import android.graphics.Typeface
import android.os.Bundle
import android.view.Gravity
import android.widget.FrameLayout
import android.widget.TextView
import io.github.sommepo.furoshiki.reader.Console
import io.github.sommepo.furoshiki.reader.ReaderSettings
import io.github.sommepo.furoshiki.reader.ui.PopupPage
import io.github.sommepo.furoshiki.reader.ui.ReaderSettingsActivity
import org.json.JSONObject

/**
 * Live dictionary popup preview displayed on the primary screen while popup settings are edited on
 * the secondary screen. Renders a sample word and grammar entry, redraws on preference changes,
 * runs in the `:game` process alongside settings, and closes automatically when settings exit.
 */
class PopupPreviewActivity : Activity(), SharedPreferences.OnSharedPreferenceChangeListener {
    private lateinit var page: PopupPage
    private lateinit var settings: ReaderSettings

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        settings = ReaderSettings(this)
        val density = resources.displayMetrics.density
        val root = FrameLayout(this).apply { setBackgroundColor(0xB3000000.toInt()) }
        val caption = TextView(this).apply {
            text = "POPUP  ·  PREVIEW"
            typeface = Typeface.MONOSPACE
            letterSpacing = .16f
            textSize = 12f
            setTextColor(0xFFECE5D3.toInt())
            // Its own dark ground, so the shelf's header under the veil does not show through it.
            setBackgroundColor(0xF0000000.toInt())
            val pad = (10 * density).toInt()
            setPadding(pad, pad / 2, pad, pad / 2)
        }
        root.addView(caption, FrameLayout.LayoutParams(FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT, Gravity.TOP or Gravity.START).apply {
            setMargins((30 * density).toInt(), (14 * density).toInt(), 0, 0)
        })
        page = PopupPage(this) { message ->
            if (message.optString("type") == "size") {
                val height = PopupPage.pixels(message.optDouble("height", 0.0), density)
                if (height > 0) page.layoutParams = page.layoutParams.also { it.height = height }
            }
        }
        page.setBackgroundColor(Color.TRANSPARENT)
        root.addView(page, FrameLayout.LayoutParams((420 * density).toInt(), (300 * density).toInt(), Gravity.CENTER))
        setContentView(root)
        show()
        watch()
    }

    override fun onResume() {
        super.onResume()
        // Over the shelf, as the shelf is: without Android's bars.
        window.insetsController?.let {
            it.hide(android.view.WindowInsets.Type.systemBars())
            it.systemBarsBehavior = android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
    }

    override fun onStart() {
        super.onStart()
        settings.preferences.registerOnSharedPreferenceChangeListener(this)
    }

    override fun onStop() {
        settings.preferences.unregisterOnSharedPreferenceChangeListener(this)
        super.onStop()
    }

    override fun onSharedPreferenceChanged(prefs: SharedPreferences?, key: String?) {
        if (key == null || key.startsWith("reader_popup") || key == ReaderSettings.KEY_SHELF_THEME || key == ReaderSettings.KEY_CARD_CORNER) show()
    }

    private fun show() {
        val theme = settings.popupTheme
        val css = when (theme) {
            "console", "classic" -> PopupPage.consoleCss(this)
            else -> PopupPage.themeCss(this, theme)
        }
        page.setStyle("theme", css)
        page.setStyle("device", PopupPage.DEVICE_CSS)
        val labels = JSONObject()
            .put("add", getString(R.string.reader_lookup_add))
            .put("addAudio", getString(R.string.reader_lookup_add_audio))
            .put("book", getString(R.string.reader_lookup_in_deck))
            .put("more", getString(R.string.reader_lookup_more))
        val model = PopupPage.model(PopupPage.SAMPLE, null, settings.cardCorner, false, true, settings.popupScale, Console.APP_KEY, "", labels, settings.popupLook)
        page.call("Reader.show($model)")
    }

    /** Polls twice a second and finishes once [ReaderSettingsActivity] is no longer open. */
    private fun watch() {
        val tasks = getSystemService(ActivityManager::class.java)
        val name = ReaderSettingsActivity::class.java.name
        var seen = false
        var waited = 0
        val check = object : Runnable {
            override fun run() {
                if (isFinishing) return
                waited++
                val open = runCatching {
                    tasks.appTasks.any { it.taskInfo.baseActivity?.className == name || it.taskInfo.topActivity?.className == name }
                }.getOrDefault(false)
                if (open) seen = true
                if (open || (!seen && waited < 20)) window.decorView.postDelayed(this, 500) else finish()
            }
        }
        window.decorView.postDelayed(check, 500)
    }
}
