// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.annotation.SuppressLint
import android.app.Dialog
import android.content.Context
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.Typeface
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.Window
import android.webkit.RenderProcessGoneDetail
import android.webkit.WebResourceRequest
import android.webkit.WebView
import android.webkit.WebViewClient
import android.widget.LinearLayout
import android.widget.TextView
import com.google.android.material.color.MaterialColors
import java.util.concurrent.ExecutorService
import org.readers.app.R
import org.readers.app.reader.NativeLogic
import org.readers.app.reader.ReaderSettings
import org.readers.app.reader.anki.AnkiClient
import org.readers.app.reader.anki.CardBuilder
import org.readers.app.reader.anki.CardTypes
import org.readers.app.reader.mining.CardSample

/**
 * The card that a setup makes of a line, over the whole screen: its front and back as the note
 * type's own templates and CSS draw them (shared/anki/card_template.h). Nothing is written to Anki.
 */
class CardPreview(
    private val host: android.app.Activity,
    private val text: Typeface?,
    private val mono: Typeface?,
    private val worker: ExecutorService,
    private val client: AnkiClient,
    private val model: String,
    private val templates: Map<String, String>,
    private val styles: Map<String, String>,
    private val dictionaryTitles: List<String>
) {
    private val dialog = Dialog(host)
    private val root = LinearLayout(host).apply { orientation = LinearLayout.VERTICAL }
    private val said = label("", capitals = false)
    private val typeButton = label("").apply { visibility = View.GONE }
    private val frontHead = label(host.getString(R.string.reader_anki_preview_front))
    private val backHead = label(host.getString(R.string.reader_anki_preview_back))
    private val front = page()
    private val back = page()
    private lateinit var backBox: View

    private var kinds: CardTypes? = null
    private var sample: CardSample? = null
    private var type = 0
    private var busy = false

    private fun dp(value: Float) = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, host.resources.displayMetrics).toInt()
    private fun colour(attribute: Int) = MaterialColors.getColor(host, attribute, Color.GRAY)

    private fun label(words: CharSequence, capitals: Boolean = true) = TextView(host).apply {
        text = if (capitals) words.toString().uppercase() else words
        typeface = if (capitals) mono else this@CardPreview.text
        letterSpacing = if (capitals) .1f else 0f
        setTextSize(TypedValue.COMPLEX_UNIT_SP, if (capitals) 12f else 14f)
        setTextColor(colour(com.google.android.material.R.attr.colorOnSurfaceVariant))
    }

    /** One side of the card: no scripts, no files and no network. */
    @SuppressLint("ClickableViewAccessibility")
    private fun page() = WebView(host).apply {
        settings.javaScriptEnabled = false
        settings.allowFileAccess = false
        settings.allowContentAccess = false
        settings.blockNetworkLoads = true
        webViewClient = object : WebViewClient() {
            override fun shouldOverrideUrlLoading(view: WebView, request: WebResourceRequest) = true

            // Unanswered, the app would end with the page's process.
            override fun onRenderProcessGone(view: WebView, detail: RenderProcessGoneDetail): Boolean {
                dialog.dismiss()
                return true
            }
        }
    }

    private fun button(words: Int, strong: Boolean = false, act: () -> Unit) = label(host.getString(words)).apply {
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
        gravity = Gravity.CENTER
        minimumHeight = dp(48f)
        setPadding(dp(18f), 0, dp(18f), 0)
        setTextColor(colour(if (strong) com.google.android.material.R.attr.colorOnPrimary else com.google.android.material.R.attr.colorOnSurface))
        if (strong) setBackgroundColor(colour(com.google.android.material.R.attr.colorPrimary)) else setBackgroundResource(ripple())
        isFocusable = true
        isClickable = true
        setOnClickListener { act() }
    }

    private fun ripple(): Int = TypedValue().also { host.theme.resolveAttribute(android.R.attr.selectableItemBackground, it, true) }.resourceId

    fun show() {
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE)
        root.setBackgroundColor(colour(com.google.android.material.R.attr.colorSurface))
        root.setPadding(dp(18f), dp(6f), dp(18f), dp(10f))
        val bar = LinearLayout(host).apply {
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = dp(48f)
            addView(label(host.getString(R.string.reader_anki_preview)).apply { androidx.core.view.ViewCompat.setAccessibilityHeading(this, true) })
            addView(typeButton.apply {
                gravity = Gravity.CENTER
                minimumHeight = dp(48f)
                setPadding(dp(18f), 0, dp(18f), 0)
                setTextColor(colour(com.google.android.material.R.attr.colorOnSurface))
                setBackgroundResource(ripple())
                isFocusable = true
                isClickable = true
                setOnClickListener { chooseType() }
            })
            addView(said, LinearLayout.LayoutParams(0, WRAP, 1f).apply { marginStart = dp(14f) })
        }
        root.addView(bar, LinearLayout.LayoutParams(MATCH, WRAP))
        val across = host.resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
        val sides = LinearLayout(host).apply { orientation = if (across) LinearLayout.HORIZONTAL else LinearLayout.VERTICAL }
        fun side(head: View, page: View) = LinearLayout(host).apply {
            orientation = LinearLayout.VERTICAL
            head.setPadding(0, dp(6f), 0, dp(6f))
            addView(head, LinearLayout.LayoutParams(MATCH, WRAP))
            addView(page, LinearLayout.LayoutParams(MATCH, 0, 1f))
        }
        val share = { start: Int -> (if (across) LinearLayout.LayoutParams(0, MATCH, 1f) else LinearLayout.LayoutParams(MATCH, 0, 1f)).apply { if (across) marginStart = start } }
        sides.addView(side(frontHead, front), share(0))
        backBox = side(backHead, back)
        sides.addView(backBox, share(dp(12f)))
        root.addView(sides, LinearLayout.LayoutParams(MATCH, 0, 1f))
        root.addView(LinearLayout(host).apply {
            gravity = Gravity.END
            setPadding(0, dp(10f), 0, 0)
            addView(button(R.string.reader_anki_preview_another) { if (!busy) sample?.let { load(it.line) } })
            addView(button(R.string.reader_anki_preview_close, strong = true) { dialog.dismiss() })
        }, LinearLayout.LayoutParams(MATCH, WRAP))
        dialog.setContentView(root)
        dialog.setOnDismissListener {
            front.destroy()
            back.destroy()
        }
        dialog.window?.apply {
            setLayout(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT)
            setBackgroundDrawable(root.background?.constantState?.newDrawable())
        }
        dialog.show()
        dialog.window?.withoutBarsAs(host)
        load(-1)
    }

    fun dismiss() = dialog.dismiss()

    private fun load(before: Long) {
        busy = true
        said.text = host.getString(R.string.reader_anki_preview_loading)
        worker.execute {
            val found = CardSample.find(host.applicationContext, before)
            val asked = kinds?.let { Result.success(it) } ?: runCatching { client.cardTypes(model) }
            root.post {
                if (!dialog.isShowing) return@post
                busy = false
                sample = found
                kinds = asked.getOrNull()
                draw(asked.exceptionOrNull()?.message)
            }
        }
    }

    private fun draw(problem: String?) {
        val settings = ReaderSettings(host)
        val card = (sample ?: return).card.copy(
            dictionaryKinds = settings.dictionaryKinds, dictionaryCategories = settings.dictionaryCategories, dictionaryTitles = dictionaryTitles
        )
        val made = CardBuilder.build(templates, card, styles - templates.keys.first())
        val fields = templates.keys.flatMap { listOf(it, made[it].orEmpty()) }.toTypedArray()
        val all = kinds?.types.orEmpty()
        val one = all.getOrNull(type)
        typeButton.visibility = if (all.size > 1) View.VISIBLE else View.GONE
        backBox.visibility = if (one == null) View.GONE else View.VISIBLE
        if (one == null) {
            said.text = problem.orEmpty()
            frontHead.text = host.getString(R.string.reader_anki_fields).uppercase()
            load(front, NativeLogic.fieldsPage(fields))
            return
        }
        typeButton.text = one.name
        said.text = if (NativeLogic.cardHasScript(one.front, one.back)) host.getString(R.string.reader_anki_preview_scripts) else ""
        frontHead.text = host.getString(R.string.reader_anki_preview_front).uppercase()
        val css = kinds?.css.orEmpty()
        load(front, NativeLogic.cardPage(one.front, one.back, one.name, css, fields, false))
        load(back, NativeLogic.cardPage(one.front, one.back, one.name, css, fields, true))
    }

    private fun load(view: WebView, html: String) = view.loadDataWithBaseURL(null, html, "text/html", "utf-8", null)

    private fun chooseType() {
        val activity = host as? android.app.Activity ?: return
        val all = kinds?.types.orEmpty()
        val sheet = ReaderSheet(activity, host.getString(R.string.reader_anki_preview_type), text, mono)
        all.forEachIndexed { index, one ->
            sheet.row(one.name, chosen = index == type) {
                type = index
                draw(null)
            }
        }
        sheet.show()
    }

    private companion object {
        const val MATCH = ViewGroup.LayoutParams.MATCH_PARENT
        const val WRAP = ViewGroup.LayoutParams.WRAP_CONTENT
    }
}
