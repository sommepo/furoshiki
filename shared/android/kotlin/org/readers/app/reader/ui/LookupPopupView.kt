// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.animation.ValueAnimator
import android.annotation.SuppressLint
import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.ColorFilter
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PixelFormat
import android.graphics.RectF
import android.graphics.Typeface
import android.graphics.drawable.Drawable
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.InsetDrawable
import android.graphics.drawable.StateListDrawable
import android.text.SpannableStringBuilder
import android.text.Spanned
import android.text.style.AbsoluteSizeSpan
import android.text.style.ForegroundColorSpan
import android.text.style.ReplacementSpan
import android.text.style.StyleSpan
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.animation.LinearInterpolator
import android.widget.FrameLayout
import android.widget.ImageButton
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import java.util.IdentityHashMap
import org.readers.app.R
import org.readers.app.reader.dict.GlossaryRenderer
import org.readers.app.reader.dict.LookupResult
import org.readers.app.reader.dict.TermEntry
import org.readers.app.reader.store.LookupHistory
import org.readers.app.reader.Console
import org.readers.app.reader.ReaderLog
import org.json.JSONArray
import org.json.JSONObject

/**
 * The dictionary popup: for words found always as wide as it may be (a message only as wide
 * as what it says), and only as tall as what it says. Per headword there is one line with the word, its reading and how it was inflected,
 * then one line per sense with its glosses run together. In a corner of each headword's part
 * (the bottom left unless the settings choose another, [cardCorner]) sits a boxed button: a
 * plus to make a card, or an open book when Anki has the word already (a turning ring while
 * that is not known yet). Where a headword's part
 * runs on past what the popup shows, its box waits at the popup's own edge on that side, so it
 * can be pressed without scrolling.
 */
@SuppressLint("ViewConstructor")
class LookupPopupView(context: Context) : FrameLayout(context) {
    /** What the box at the foot of a headword offers. */
    enum class CardState {
        /** Not in Anki, as far as is known: a plus that makes a card. */
        ADD,

        /** A card is being made. */
        WORKING,

        /** Anki has the word: an open book that shows its notes. */
        IN_DECK,

        /** Not known yet: a turning ring, which makes a card all the same. */
        CHECKING,

        /** Anki did not answer: a plus with a grey dot, which tries all the same. */
        AWAY
    }

    /** A card of [result]: [audio] with the line's audio (true), without (false), or as the settings say (null). */
    var onAdd: ((result: LookupResult, audio: Boolean?, chosen: List<Int>) -> Unit)? = null
    var onShowNotes: ((result: LookupResult) -> Unit)? = null
    var onOpenDictionaries: (() -> Unit)? = null

    /** Keep offering the plus beside the book for a word Anki already has. */
    var allowDuplicates = false

    /** A word not in Anki gets a soft tint behind its headword. */
    var markUnknown = true

    /** Custom dictionary tab kinds keyed by dictionary title (ReaderSettings.dictionaryKinds). */
    var dictionaryKinds: Map<String, String> = emptyMap()

    /** Its card buttons are for the thumbs: bigger than beside a game's text, where they would cover it. */
    var thumbs = false
        set(value) {
            if (field == value) return
            field = value
            page?.setStyle("device", deviceCss())
        }

    private fun deviceCss() = if (thumbs) PopupPage.DEVICE_CSS + PopupPage.THUMB_CSS else PopupPage.DEVICE_CSS

    /**
     * A controller is the input: the page marks its buttons (L and R by the tabs, the top and the
     * left button on the card buttons), by the names the controller in the hand has (PadNames).
     * Never on touch.
     */
    var pad = false
        set(value) {
            if (field == value) return
            field = value
            page?.call(if (value) "Reader.setPad(true, ${padKeys()})" else "Reader.setPad(false)")
        }

    /** The names of the buttons for the page's marks: the controller's, or the console's over a game. */
    private fun padKeys(): String =
        PadNames.popupKeys(PadNames.overGame(context), org.readers.app.reader.cursor.ReadMode.active).toString()

    /** The controller went into the popup, or back to the text: the page outlines the popup while in it. */
    fun insideChanged(inside: Boolean) {
        page?.call("Reader.setInside($inside)")
    }

    /** The controller's buttons are called otherwise now: the marks shown say so. */
    fun padNamesChanged() {
        if (pad) page?.call("Reader.setPad(true, ${padKeys()})")
    }

    /** The definition in hand to the clipboard, else the word: a controller's R3. */
    fun copyChosen() {
        val page = page ?: return
        if (scroll.visibility == GONE) page.call("Reader.copy()")
    }

    /** The next tab of the page (1) or the one before (-1): a controller's R1 and L1. */
    fun tab(step: Int) {
        val page = page ?: return
        if (scroll.visibility == GONE) page.call("Reader.tab(${if (step < 0) -1 else 1})")
    }

    /** The look's own settings as the page takes them (ReaderSettings.popupLook); the classic popup has none. */
    var look: JSONObject? = null
        set(value) {
            // Set on every lookup (LookupLayer), mostly to the same settings.
            if (field?.toString() == value?.toString()) return
            field = value
            refreshBlur()
        }

    /**
     * The popup's look: "classic" (drawn by these views, as before) or a theme of the popup page
     * ("console": the console's colours, "furoshiki", "yomitan-dark", "paper", "paper-dark"), drawn by a
     * [PopupPage] where a WebView can be had; else classic. Set before [showResults].
     */
    var theme = "classic"
        set(value) {
            // Set on every lookup (LookupLayer): the same theme is not read and sent to the page again,
            // which would also make the page measure its see-through ground anew (popup.js, styleEpoch).
            if (field == value) return
            field = value
            if (value == "classic" || !PopupPage.available) dropPage() else page?.setStyle("theme", PopupPage.themeCss(context, value))
            refreshBlur()
        }

    /** Custom popup CSS applied after the active theme stylesheet. */
    var userCss = ""
        set(value) {
            if (field == value) return
            field = value
            page?.setStyle("user", value)
        }

    /** The question about a card's audio, answered in the page. */
    var onListen: (() -> Unit)? = null

    /** Custom per-dictionary CSS keyed by dictionary title (ReaderSettings.dictionaryCss). */
    var dictionaryCss: Map<String, String> = emptyMap()

    /** The speaker by a word was pressed: the word, and its place in the popup for [said]. */
    var onSay: ((Int, LookupResult) -> Unit)? = null

    /** The answer to [onSay]: the recording as a data: address, or "" where there is none. */
    fun said(index: Int, address: String) {
        page()?.call("Reader.said($index, ${JSONObject.quote(address)})")
    }

    /** A word in a meaning was tapped: its text from there on, and whether it is a link's whole text. */
    var onLookInside: ((String, Boolean) -> Unit)? = null

    /** Back to an earlier word of [trail] (its index), or to the last one (-1). */
    var onBack: ((Int) -> Unit)? = null

    /** The words that led to the one shown, looked up one inside the other; [here] is the one shown. */
    var trail: List<String> = emptyList()
    var here = ""
    var onKeep: (() -> Unit)? = null
    var onDrop: (() -> Unit)? = null

    /**
     * Puts the question about a card's audio in the page, in the place of [result]'s buttons;
     * false where the page does not draw the popup (the question then has its own view).
     */
    fun askOnPage(result: LookupResult): Boolean {
        val page = page ?: return false
        if (scroll.visibility != GONE) return false
        val index = shownResults.indexOf(result)
        if (index < 0) return false
        page.call("Reader.ask($index)")
        return true
    }

    fun askPlaying(playing: Boolean) = page?.call("Reader.askPlaying($playing)")

    fun askDone() = page?.call("Reader.askDone()")

    /** The page laid the popup out anew: it may be another height now. */
    var onLayoutChanged: (() -> Unit)? = null

    /** Text of the popup to copy, and a dictionary's address on the web to open: without them the page offers neither. */
    var onCopy: ((String) -> Unit)? = null
    var onOpenAddress: ((String) -> Unit)? = null

    private var page: PopupPage? = null
    private var pageHeight = 0

    /** From the page: the height that shows the entry in hand whole, and the least that shows its definition. */
    private var pageFit = 0
    private var fitEase: ValueAnimator? = null
    private var fitTarget = 0
    /** Visual height during an easeFit animation (-1 when at rest); avoids resizing the WebView each frame. */
    private var animatedHeight = -1
    /** True when the popup is placed above the text (bottom edge stays anchored while height eases). */
    var anchorAbove = false

    private fun updateEaseTranslation(layoutHeight: Int) {
        translationY = if (anchorAbove && animatedHeight >= 0) {
            (layoutHeight - animatedHeight).coerceAtLeast(0).toFloat()
        } else {
            0f
        }
    }

    private fun cancelEase() {
        fitEase?.cancel()
        fitEase = null
        animatedHeight = -1
        translationY = 0f
    }

    /** The entry's height reached in a fifth of a second, without resizing the WebView on each frame. */
    private fun easeFit(to: Int) {
        val clampedTo = minOf(to, pageHeight, maxHeight).coerceAtLeast(1)
        val currentVisual = if (animatedHeight >= 0) animatedHeight
            else height.takeIf { it > 0 } ?: minOf(pageFit, pageHeight, maxHeight).coerceAtLeast(1)
        if (fitEase?.isRunning == true && fitTarget == clampedTo) return
        fitEase?.cancel()
        fitTarget = clampedTo
        if (Math.abs(clampedTo - currentVisual) < 2) {
            animatedHeight = -1
            translationY = 0f
            if (pageFit != to) {
                pageFit = to
                requestLayout()
                onLayoutChanged?.invoke()
            }
            invalidate()
            return
        }
        val layoutHeight = maxOf(currentVisual, clampedTo)
        // Lay out the WebView once at the larger height; clip + translate on each frame, then
        // shrink once on end if needed. Zero WebView relayouts during the animation.
        if (pageFit != layoutHeight) {
            pageFit = layoutHeight
            requestLayout()
            onLayoutChanged?.invoke()
        }
        animatedHeight = currentVisual
        updateEaseTranslation(height.takeIf { it > 0 } ?: layoutHeight)
        fitEase = ValueAnimator.ofInt(currentVisual, clampedTo).apply {
            duration = if (MarkGlide.animationsOn(context)) 200 else 0
            interpolator = android.view.animation.DecelerateInterpolator(1.6f)
            addUpdateListener {
                animatedHeight = it.animatedValue as Int
                updateEaseTranslation(height.takeIf { h -> h > 0 } ?: layoutHeight)
                invalidate()
            }
            addListener(object : android.animation.AnimatorListenerAdapter() {
                private var cancelled = false
                override fun onAnimationCancel(animation: android.animation.Animator) {
                    cancelled = true
                }
                override fun onAnimationEnd(animation: android.animation.Animator) {
                    if (cancelled) return
                    animatedHeight = -1
                    translationY = 0f
                    if (pageFit != to) {
                        pageFit = to
                        requestLayout()
                        onLayoutChanged?.invoke()
                    } else {
                        invalidate()
                    }
                }
            })
            start()
        }
    }

    private fun takeFit(to: Int) {
        val clampedTo = minOf(to, pageHeight, maxHeight).coerceAtLeast(1)
        // A report while it eases to the same height lets it go on.
        if (fitEase?.isRunning == true && fitTarget == clampedTo) return
        cancelEase()
        pageFit = to
    }
    private var pageNeed = 0

    /** As tall as the entry in hand instead of all the content (ReaderSettings.popupFitEntry). */
    var fitEntry = false
        set(value) {
            if (field != value) {
                field = value
                requestLayout()
            }
        }

    /** The least height that still shows where the definition begins; 0 when not known. */
    val needHeight get() = if (page != null) pageNeed else 0

    /** The popup is the web page (the classic popup has no entry heights to fit to). */
    val isPage get() = page != null && scroll.visibility == GONE
    /** Where the page says each result's plus is, in this view's pixels. */
    private val pageBoxes = HashMap<Int, android.graphics.Rect>()

    /** Where [result]'s plus is, in this view's pixels, or null when it shows none. */
    fun addBoxOf(result: LookupResult): android.graphics.Rect? {
        if (page != null && scroll.visibility == GONE) return pageBoxes[shownResults.indexOf(result)]
        val add = entries[result]?.add?.takeIf { it.isShown } ?: return null
        val at = IntArray(2).also { add.getLocationInWindow(it) }
        val me = IntArray(2).also { getLocationInWindow(it) }
        return android.graphics.Rect(at[0] - me[0], at[1] - me[1], at[0] - me[0] + add.width, at[1] - me[1] + add.height)
    }
    /** The words the popup shows, in their order. */
    var shownResults: List<LookupResult> = emptyList()
        private set
    private var shownHistory: List<LookupHistory> = emptyList()
    private var shownWithWhere = false
    /** The native entries were made without their definitions: the page drew them. */
    private var leanEntries = false
    /** What the page has been given since it last loaded: pictures (by key) and stylesheets. */
    private val pagePictures = HashSet<String>()
    /** Raised each time [pagePictures] is cleared (under its lock): a model prepared before is stale. */
    private var picturesEpoch = 0
    private var pageStyles: Map<String, String>? = null

    /** The page that draws the popup, made when a theme first wants it. */
    private fun page(): PopupPage? {
        if (theme == "classic" || !PopupPage.available) return null
        page?.let { return it }
        return runCatching { PopupPage(context, ::onPageMessage) }.getOrElse {
            ReaderLog.warning("[Reader] No WebView for the popup: ${it.message}")
            null
        }?.also {
            // Clear the square native fallback background and elevation so the WebView's own
            // rounded corners (.popup border-radius) are never backed by sharp corners.
            background = null
            elevation = 0f
            addView(it, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))
            it.setStyle("console", PopupPage.consoleCss(context))
            it.setStyle("theme", PopupPage.themeCss(context, theme))
            it.setStyle("device", deviceCss())
            if (userCss.isNotEmpty()) it.setStyle("user", userCss)
            forgetSentPictures()
            pageStyles = null
            it.onGone = { if (page === it) dropPage() }
            page = it
        }
    }

    private fun dropPage() {
        cancelEase()
        page?.let {
            removeView(it)
            it.destroy()
        }
        page = null
        hasOpened = false
        background = ConsoleLook.ground(resources.displayMetrics.density)
        elevation = dp(6f)
        scroll.visibility = VISIBLE
        alpha = 1f
        // Its native entries were skipped while the page drew them: make them now.
        if (leanEntries && shownResults.isNotEmpty()) showAgain()
    }

    private var forgetPictures = false

    /** The page has none of the pictures sent before; the lookup worker reads the set under the same lock. */
    private fun forgetSentPictures() {
        synchronized(pagePictures) {
            pagePictures.clear()
            picturesEpoch++
        }
    }

    private fun showOnPage(entries: JSONArray, message: JSONObject?) = showOnPage(entries.toString(), JSONObject(), message)

    /** [entries] as JSON text already; [pictures] those they name that the page was not given. */
    private fun showOnPage(entries: String, pictures: JSONObject, message: JSONObject?, styles: Map<String, String>? = null) {
        val page = page() ?: return
        scroll.visibility = GONE
        // Seen once the page has said how tall it is.
        alpha = 0f
        val labels = JSONObject()
            .put("add", context.getString(R.string.reader_lookup_add))
            .put("pick", context.getString(R.string.reader_lookup_pick))
            .put("picked", context.getString(R.string.reader_lookup_picked))
            .put("addAudio", context.getString(R.string.reader_lookup_add_audio))
            .put("book", context.getString(R.string.reader_lookup_in_deck))
            .put("dictionaries", context.getString(R.string.reader_lookup_open_dictionaries))
            .put("more", context.getString(R.string.reader_lookup_more))
            .put("rank", context.getString(R.string.reader_lookup_rank))
            .put("recall", context.getString(R.string.reader_lookup_recall))
            .put("listen", context.getString(R.string.reader_audio_listen))
            .put("stop", context.getString(R.string.reader_audio_stop))
            .put("keep", context.getString(R.string.reader_audio_keep))
            .put("drop", context.getString(R.string.reader_audio_drop))
            .put("back", context.getString(R.string.reader_lookup_back))
            .put("say", context.getString(R.string.reader_lookup_say))
            .put("noAudio", context.getString(R.string.reader_lookup_no_audio))
            .put("copy", context.getString(android.R.string.copy))
        val model = PopupPage.model(
            JSONArray(), message, cardCorner.name.lowercase(), allowDuplicates, markUnknown, textScale,
            Console.APP_KEY, org.readers.app.reader.ReaderSession.gameKey, labels, look, still = !MarkGlide.animationsOn(context)
        )
        model.remove("entries")
        model.put("pad", pad)
        model.put("inside", org.readers.app.reader.cursor.ReadMode.inPopup)
        model.put("keys", org.json.JSONObject(padKeys()))
        if (pictures.length() > 0) model.put("pictures", pictures)
        if (forgetPictures) {
            model.put("forgetPictures", true)
            forgetPictures = false
        }
        // The dictionaries' own stylesheets (styles.css), each for its own senses: only when they
        // are not what the page has (it keeps them, scoped, between lookups).
        (styles ?: runCatching { org.readers.app.reader.dict.DictionaryStore.get(context).database.styles() }.getOrNull())
            ?.let { own ->
                // Append custom per-dictionary CSS after the dictionary's bundled stylesheet.
                if (dictionaryCss.isEmpty()) own else HashMap(own).also { all ->
                    for ((title, css) in dictionaryCss) all[title] = (all[title]?.let { it + "\n" } ?: "") + css
                }
            }
            ?.let { styles ->
                if (styles != pageStyles) {
                    model.put("styles", JSONObject(styles))
                    pageStyles = styles
                }
            }
        // The d-pad goes from entry to entry, as on a computer (Reader.entry).
        model.put("choose", pad)
        model.put("copy", onCopy != null)
        model.put("links", onOpenAddress != null)
        if (trail.isNotEmpty()) model.put("trail", JSONArray(trail)).put("here", here)
        val head = model.toString()
        partBefore = false
        partAfter = false
        page.call("Reader.show(" + head.substring(0, head.length - 1) + ",\"entries\":" + entries + "})")
    }

    private fun onPageMessage(message: JSONObject) {
        val index = message.optInt("index", -1)
        if (message.optString("type") == "ready") {
            // A page (loaded again) has none of what was sent before.
            forgetSentPictures()
            pageStyles = null
            partBefore = false
            partAfter = false
            hasOpened = false
        }
        when (message.optString("type")) {
            "timing" -> ReaderLog.info("[Reader] popup page: ${message.optInt("entries")} entries drawn in " +
                "${message.optInt("draw")} ms (marks ${message.optInt("marks")}, report ${message.optInt("report")}), " +
                "on screen after ${message.optInt("shown")} ms")
            "size" -> {
                val density = resources.displayMetrics.density
                val prevWanted = if (fitEntry && pageFit > 0) minOf(pageFit, pageHeight) else pageHeight
                val prevNeed = pageNeed
                val prevRadius = blurRadius
                val prevBox = blurBox
                val wasHidden = alpha < 1f
                pageHeight = PopupPage.pixels(message.optDouble("height", 0.0), density)
                val fit = PopupPage.pixels(message.optDouble("fit", message.optDouble("height", 0.0)), density)
                val easing = message.optBoolean("ease") && fitEntry && pageFit > 0 && isShown && !wasHidden
                // A step to another entry (the d-pad, or the height following the scroll) eases the
                // height to it; anything else takes it at once.
                if (easing) easeFit(fit) else takeFit(fit)
                pageNeed = PopupPage.pixels(message.optDouble("need", 0.0), density)
                pageBoxes.clear()
                message.optJSONArray("boxes")?.let { boxes ->
                    for (i in 0 until boxes.length()) {
                        val box = boxes.getJSONObject(i)
                        if (box.optString("kind") != "add") continue
                        val x = (box.optDouble("x") * density).toInt()
                        val y = (box.optDouble("y") * density).toInt()
                        pageBoxes[box.optInt("index")] = android.graphics.Rect(
                            x, y, x + (box.optDouble("w") * density).toInt(), y + (box.optDouble("h") * density).toInt()
                        )
                    }
                }
                blurRadius = (message.optDouble("radius", 0.0) * density).toFloat()
                blurBox = (message.optDouble("box", 0.0) * density).toFloat()
                alpha = 1f
                val newWanted = if (fitEntry && pageFit > 0) minOf(pageFit, pageHeight) else pageHeight
                val layoutNeeded = wasHidden || (!easing && newWanted != prevWanted) || pageNeed != prevNeed
                if (layoutNeeded) {
                    requestLayout()
                    onLayoutChanged?.invoke()
                } else if (blurRadius != prevRadius || blurBox != prevBox) {
                    invalidate()
                }
                if (blurBitmap == null) refreshBlur()
            }

            "add" -> shownResults.getOrNull(index)?.let { result ->
                // The page's two pluses say which: with the line's audio or without.
                val audio = if (message.has("audio")) message.optBoolean("audio") else null
                if (cardState(result) != CardState.WORKING) {
                    val chosen = message.optJSONArray("entries")
                    onAdd?.invoke(result, audio, List(chosen?.length() ?: 0) { chosen!!.getInt(it) })
                }
            }

            "parts" -> {
                partBefore = message.optBoolean("before")
                partAfter = message.optBoolean("after")
            }
            "opened" -> hasOpened = message.optBoolean("on")

            // A tick in the hand: a card landed, or the d-pad stepped to another entry (ReaderHaptics).
            "feedback" -> ReaderHaptics.tick(context, message.optString("kind"))
            "book" -> shownResults.getOrNull(index)?.let { onShowNotes?.invoke(it) }
            "dictionaries" -> onOpenDictionaries?.invoke()
            "listen" -> onListen?.invoke()
            "say" -> shownResults.getOrNull(index)?.let { onSay?.invoke(index, it) }
            "lookup" -> message.optString("text").takeIf { it.isNotEmpty() }
                ?.let { onLookInside?.invoke(it, message.optBoolean("whole")) }
            "back" -> onBack?.invoke(message.optInt("to", -1))
            "keep" -> onKeep?.invoke()
            "drop" -> onDrop?.invoke()
            "copy" -> message.optString("text").takeIf { it.isNotEmpty() }?.let { onCopy?.invoke(it) }
            "open" -> message.optString("address").takeIf { it.startsWith("https://") || it.startsWith("http://") }?.let { onOpenAddress?.invoke(it) }
        }
    }

    /** The corner of a headword's part where its boxes stand. */
    enum class Corner(val top: Boolean, val left: Boolean) {
        TOP_LEFT(true, true),
        TOP_RIGHT(true, false),
        BOTTOM_LEFT(false, true),
        BOTTOM_RIGHT(false, false);

        companion object {
            /** From the setting's value ("top_right" and so on); the top right otherwise. */
            fun of(value: String?): Corner = values().firstOrNull { it.name.equals(value, ignoreCase = true) } ?: TOP_RIGHT
        }
    }

    /** Where the boxes stand: set before [showResults]. */
    var cardCorner = Corner.TOP_RIGHT

    /** The popup grows with its content up to these, then wraps and scrolls. */
    var maxWidth: Int = Int.MAX_VALUE
        set(value) {
            if (field != value) {
                field = value
                requestLayout()
            }
        }
    var maxHeight: Int = Int.MAX_VALUE
        set(value) {
            if (field != value) {
                field = value
                requestLayout()
            }
        }

    /** Size of the popup's text relative to its normal size, in percent. */
    var textScale: Int = 100
        set(value) {
            field = value.coerceIn(50, 250)
        }

    /**
     * When true (dictionary results), uses the full [maxWidth] so popup width stays consistent
     * across consecutive lookups regardless of entry length. Status messages wrap to content width.
     */
    private var uniform = false
        set(value) {
            field = value
            val width = if (value) LayoutParams.MATCH_PARENT else LayoutParams.WRAP_CONTENT
            scroll.layoutParams = scroll.layoutParams.also { it.width = width }
            list.layoutParams = list.layoutParams.also { it.width = width }
        }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val width = limit(widthMeasureSpec, maxWidth)
        if (page != null && scroll.visibility == GONE) {
            // As wide as it may be, as tall as the page said its content is.
            val wanted = if (fitEntry && pageFit > 0) minOf(pageFit, pageHeight) else pageHeight
            val tall = minOf(wanted.coerceAtLeast(1), MeasureSpec.getSize(limit(heightMeasureSpec, maxHeight)))
            super.onMeasure(
                MeasureSpec.makeMeasureSpec(MeasureSpec.getSize(width), MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(tall, MeasureSpec.EXACTLY)
            )
            return
        }
        super.onMeasure(
            if (uniform) MeasureSpec.makeMeasureSpec(MeasureSpec.getSize(width), MeasureSpec.EXACTLY) else width,
            limit(heightMeasureSpec, maxHeight)
        )
    }

    /** At most [max], and never more than the parent allows. */
    private fun limit(spec: Int, max: Int): Int {
        val allowed = if (MeasureSpec.getMode(spec) == MeasureSpec.UNSPECIFIED) {
            Int.MAX_VALUE
        } else {
            MeasureSpec.getSize(spec)
        }
        return MeasureSpec.makeMeasureSpec(minOf(allowed, max).coerceAtMost(1 shl 29), MeasureSpec.AT_MOST)
    }

    private val scroll = ScrollView(context)

    // The lines between headwords are the layout's own dividers: a divider view would have to
    // say how wide it is, and "as wide as the popup" makes the popup as wide as it may be.
    private val list = LinearLayout(context).apply {
        orientation = LinearLayout.VERTICAL
        showDividers = LinearLayout.SHOW_DIVIDER_MIDDLE
        dividerDrawable = ConsoleLook.rule(resources.displayMetrics.density)
    }

    /** One headword's part of the popup. */
    private class Entry(
        val result: LookupResult,
        val column: View,
        val headline: TextView,
        var headlineText: CharSequence,
        val last: TextView,
        var lastText: CharSequence,
        val add: ImageButton,
        val book: ImageButton,
        val actions: View
    ) {
        var state = CardState.ADD

        /** Not in Anki, as far as is known: the headword is marked. */
        var unknown = false
        lateinit var view: View
    }

    /** Lightweight state for results when the WebView page draws them (no native views created). */
    private class PageState(var state: CardState = CardState.ADD, var unknown: Boolean = false)

    private val entries = IdentityHashMap<LookupResult, Entry>()
    private val pageStates = IdentityHashMap<LookupResult, PageState>()

    init {
        background = ConsoleLook.ground(resources.displayMetrics.density)
        elevation = dp(6f)
        isClickable = true // taps inside never fall through to the game
        scroll.setPadding(dp(7f).toInt(), dp(5f).toInt(), dp(5f).toInt(), dp(4f).toInt())
        scroll.isVerticalScrollBarEnabled = true
        // The frame around the first entry (ConsoleLook.entry), where a console's look has one, is
        // a little wider than the entry.
        list.clipChildren = false
        scroll.clipChildren = false
        scroll.clipToPadding = false
        scroll.setOnScrollChangeListener { _, _, _, _, _ -> placeBoxes() }
        scroll.addView(list, LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT))
        addView(scroll, LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT))
    }

    override fun onLayout(changed: Boolean, left: Int, top: Int, right: Int, bottom: Int) {
        super.onLayout(changed, left, top, right, bottom)
        if (!leanEntries) placeBoxes()
        if (animatedHeight >= 0) updateEaseTranslation(bottom - top)
    }

    // The game blurred behind a see-through popup (PopupBlur): a small copy of the game's picture
    // is blurred once off the main thread, and dispatchDraw draws the sub-rect under the popup
    // with zero per-frame or per-resize CPU blur work.
    private var blurBitmap: Bitmap? = null
    private var blurSurface: PopupBlur.Box? = null
    private var blurRadius = 0f
    // How tall the page has drawn the popup: the view is taller for a moment as it grows, and
    // the blur is not drawn where the page has no ground over it yet.
    private var blurBox = 0f
    private var blurAsked = false
    private var blurGeneration = 0
    private val blurPaint = Paint(Paint.FILTER_BITMAP_FLAG)
    private val blurBlackPaint = Paint().apply { color = 0xff000000.toInt() }
    private val blurClip = Path()
    private val blurPlace = RectF()
    private val blurSrc = android.graphics.Rect()
    private val blurDst = RectF()
    private val screenLoc = IntArray(2)
    private val blurAgain = Runnable { refreshBlur() }
    private var blurCopies = 0
    private var blurCopyMs = 0L
    private var blurCutMs = 0L

    private val blurWanted: Boolean
        get() = isPage && isShown && PopupBlur.on(theme, look?.optInt("opacity", 100) ?: 100)

    /** Takes the game's picture once per word and blurs it off the main thread; else lets it go. */
    private fun refreshBlur() {
        removeCallbacks(blurAgain)
        val surface = PopupBlur.surface?.get()
        // A game on another display (a handheld's second screen) is not behind this popup.
        if (!blurWanted || surface == null || !surface.isShown || surface.display?.displayId != display?.displayId) {
            blurGeneration++
            if (blurBitmap != null) {
                blurBitmap = null
                blurSurface = null
                invalidate()
            }
            return
        }
        if (blurBitmap != null) return
        if (blurAsked) return
        blurAsked = true
        val maxWidth = maxOf(1, surface.width / PopupBlur.SHRINK)
        val copyFrom = android.os.SystemClock.elapsedRealtime()
        val generation = blurGeneration
        ReaderHost.copyFrame(surface, maxWidth) { copy ->
            blurAsked = false
            blurCopies++
            blurCopyMs += android.os.SystemClock.elapsedRealtime() - copyFrom
            if (copy != null && blurWanted && generation == blurGeneration) {
                val at = IntArray(2).also { surface.getLocationOnScreen(it) }
                val surfaceBox = PopupBlur.Box(at[0], at[1], at[0] + surface.width, at[1] + surface.height)
                val density = resources.displayMetrics.density
                val shrink = surface.width.toFloat() / copy.width
                blurWorker.execute {
                    val blurFrom = android.os.SystemClock.elapsedRealtime()
                    val w = copy.width
                    val h = copy.height
                    val pixels = IntArray(w * h)
                    copy.getPixels(pixels, 0, w, 0, 0, w, h)
                    copy.recycle()
                    val picture = PopupBlur.Picture(w, h, pixels)
                    PopupBlur.blur(picture, PopupBlur.reach(density, shrink))
                    val blurred = Bitmap.createBitmap(picture.pixels, w, h, Bitmap.Config.ARGB_8888)
                    val elapsed = android.os.SystemClock.elapsedRealtime() - blurFrom
                    post {
                        blurCutMs += elapsed
                        if (blurCopies % 20 == 0) {
                            ReaderLog.info("[Reader] popup blur: $blurCopies copies, ${blurCopyMs / blurCopies} ms a copy, ${blurCutMs / blurCopies} ms a blur")
                        }
                        if (generation == blurGeneration && blurWanted) {
                            blurBitmap = blurred
                            blurSurface = surfaceBox
                            invalidate()
                        } else {
                            blurred.recycle()
                        }
                    }
                }
            } else {
                copy?.recycle()
                // A copy for the word before (forgetBlur since then): the word shown now could not
                // ask for its own while this one was out (blurAsked), so it asks now.
                if (generation != blurGeneration && blurWanted) post(blurAgain)
            }
        }
    }

    /** A new word: the next blur is made from a new copy of the game's picture. */
    fun forgetBlur() {
        blurGeneration++
        blurBitmap = null
        blurSurface = null
    }

    override fun dispatchDraw(canvas: Canvas) {
        val visibleHeight = if (animatedHeight >= 0 && animatedHeight < height) animatedHeight.toFloat() else height.toFloat()
        val picture = blurBitmap
        val surface = blurSurface
        if (picture != null && surface != null && isPage && width > 0 && visibleHeight > 0f) {
            val save = canvas.save()
            val drawn = if (blurBox > 0f && blurBox < visibleHeight) Math.ceil(blurBox.toDouble()).toFloat() else visibleHeight
            blurPlace.set(0f, 0f, width.toFloat(), drawn)
            if (blurRadius > 0f) {
                blurClip.rewind()
                blurClip.addRoundRect(blurPlace, blurRadius, blurRadius, Path.Direction.CW)
                canvas.clipPath(blurClip)
            } else {
                canvas.clipRect(blurPlace)
            }
            getLocationOnScreen(screenLoc)
            val popL = screenLoc[0]
            val popT = screenLoc[1]
            val popR = popL + width
            val popB = popT + drawn.toInt()
            if (popL < surface.left || popT < surface.top || popR > surface.right || popB > surface.bottom) {
                canvas.drawRect(blurPlace, blurBlackPaint)
            }
            val interL = maxOf(popL, surface.left)
            val interT = maxOf(popT, surface.top)
            val interR = minOf(popR, surface.right)
            val interB = minOf(popB, surface.bottom)
            if (interR > interL && interB > interT && surface.width > 0 && surface.height > 0) {
                val scaleX = picture.width.toFloat() / surface.width
                val scaleY = picture.height.toFloat() / surface.height
                blurSrc.set(
                    Math.floor(((interL - surface.left) * scaleX).toDouble()).toInt().coerceIn(0, picture.width - 1),
                    Math.floor(((interT - surface.top) * scaleY).toDouble()).toInt().coerceIn(0, picture.height - 1),
                    Math.ceil(((interR - surface.left) * scaleX).toDouble()).toInt().coerceIn(1, picture.width),
                    Math.ceil(((interB - surface.top) * scaleY).toDouble()).toInt().coerceIn(1, picture.height)
                )
                blurDst.set(
                    (interL - popL).toFloat(),
                    (interT - popT).toFloat(),
                    (interR - popL).toFloat(),
                    (interB - popT).toFloat()
                )
                canvas.drawBitmap(picture, blurSrc, blurDst, blurPaint)
            }
            canvas.restoreToCount(save)
        }
        if (animatedHeight >= 0 && animatedHeight < height && isPage) {
            val save = canvas.save()
            blurPlace.set(0f, 0f, width.toFloat(), visibleHeight)
            if (blurRadius > 0f) {
                blurClip.rewind()
                blurClip.addRoundRect(blurPlace, blurRadius, blurRadius, Path.Direction.CW)
                canvas.clipPath(blurClip)
            } else {
                canvas.clipRect(blurPlace)
            }
            super.dispatchDraw(canvas)
            canvas.restoreToCount(save)
        } else {
            super.dispatchDraw(canvas)
        }
    }

    override fun onVisibilityChanged(changedView: View, visibility: Int) {
        super.onVisibilityChanged(changedView, visibility)
        if (visibility != VISIBLE) cancelEase()
        post { refreshBlur() }
    }

    override fun onDetachedFromWindow() {
        cancelEase()
        removeCallbacks(blurAgain)
        blurGeneration++
        blurBitmap = null
        blurSurface = null
        super.onDetachedFromWindow()
    }

    /**
     * Keeps every box in reach: one whose headword runs on below what is shown (above it, for a
     * box in a top corner) is moved to that edge of what is shown, as long as that keeps it
     * within its headword's part.
     */
    private fun placeBoxes() {
        val shownFrom = scroll.scrollY
        val shownTo = scroll.scrollY + scroll.height - scroll.paddingTop - scroll.paddingBottom
        for (entry in entries.values) {
            val most = (entry.view.height - entry.actions.height).coerceAtLeast(0)
            entry.actions.translationY = if (cardCorner.top) {
                (shownFrom - entry.view.top).coerceIn(0, most).toFloat()
            } else {
                -(entry.view.bottom - shownTo).coerceIn(0, most).toFloat()
            }
        }
    }

    /** How far the list is scrolled, for tests and for callers that want to scroll it. */
    val scrolled: Int get() = scroll.scrollY

    fun scrollTo(y: Int) = scroll.scrollTo(0, y)

    /** A step through the popup, the page's or the views' (a controller's stick). */
    /** The next entry (1) or the one before (-1) for the d-pad; the classic popup scrolls a step. */
    fun entry(step: Int, fallback: Int) {
        val page = page
        if (page != null && scroll.visibility == GONE) page.call("Reader.entry($step)") else scroll.scrollBy(0, fallback)
    }

    fun scrollBy(dy: Int) {
        val page = page
        if (page != null && scroll.visibility == GONE) page.call("Reader.scrollBy($dy)") else scroll.scrollBy(0, dy)
    }

    /** Makes the shown words' entries again; what Anki said about each stays. */
    private fun showAgain() {
        val states = shownResults.map { StateUpdate(it, cardState(it), isUnknown(it)) }
        showResults(shownResults, shownHistory, shownWithWhere)
        setAnkiStates(states)
    }

    /**
     * The words shown, again, once the definitions read after them are in (DictionaryLookup
     * .fillIn): the page keeps its tab, its scroll and the entry in hand.
     */
    fun fillIn(prepared: Prepared? = null) {
        val page = page()
        if (page == null || !leanEntries) {
            if (shownResults.isNotEmpty()) showAgain()
            return
        }
        if (prepared != null && !prepared.forget && delivered(prepared)) {
            page.call("Reader.fill({\"entries\":" + prepared.entries + ",\"pictures\":" + prepared.pictures + "})")
            return
        }
        val pictures = JSONObject()
        page.call("Reader.fill({\"entries\":" + modelText(shownResults, shownHistory, shownWithWhere, pictures) +
            ",\"pictures\":" + pictures + "})")
    }

    /** The page's entries as JSON text: the words, then the first one's kanji. */
    private fun modelText(results: List<LookupResult>, history: List<LookupHistory>, withWhere: Boolean, pictures: JSONObject,
                          kinds: Map<String, String> = dictionaryKinds, sent: MutableSet<String> = pagePictures): String {
        val model = StringBuilder("[")
        for ((index, result) in results.withIndex()) {
            if (index > 0) model.append(',')
            synchronized(pagePictures) {
                model.append(PopupModel.entryText(result, history.getOrNull(index)?.takeIf { it.count > 0 }?.let { historyLine(it, withWhere) }, kinds, sent, pictures))
            }
        }
        // Every unique kanji of the looked-up word, from both kanji-bank and term-based kanji dictionaries: on the Kanji tab.
        val first = results.firstOrNull()
        val characters = PopupModel.kanjiListOf(first?.matchedText.orEmpty())
            .ifEmpty { PopupModel.kanjiListOf(first?.expression.orEmpty()) }
        if (characters.isNotEmpty()) {
            val database = runCatching { org.readers.app.reader.dict.DictionaryStore.get(context).database }.getOrNull()
            if (database != null) {
                val coveredTermKanji = HashSet<String>()
                for (r in results) {
                    if (r.entries.any { org.readers.app.reader.dict.DictionaryKinds.of(it, kinds) == org.readers.app.reader.dict.DictionaryKinds.KANJI }) {
                        coveredTermKanji.add(r.expression)
                    }
                }
                for (character in characters) {
                    runCatching {
                        PopupModel.kanjiText(database.findKanji(character), database.findKanjiMeta(character))
                    }.getOrNull()?.takeIf { it.isNotEmpty() }?.let {
                        model.append(if (model.length > 1) "," else "").append(it)
                    }
                    if (character !in coveredTermKanji) {
                        val termKanji = runCatching {
                            database.findTerms(listOf(character), withGlossaries = true)
                                .filter { it.expression == character && org.readers.app.reader.dict.DictionaryKinds.of(it, kinds) == org.readers.app.reader.dict.DictionaryKinds.KANJI }
                        }.getOrDefault(emptyList())
                        if (termKanji.isNotEmpty()) {
                            val extra = LookupResult(
                                expression = character,
                                reading = termKanji.first().reading,
                                matchedText = character,
                                reasons = emptyList(),
                                entries = termKanji,
                                frequencies = emptyList(),
                                pitches = emptyList()
                            )
                            synchronized(pagePictures) {
                                val text = PopupModel.entryText(extra, null, kinds, sent, pictures)
                                if (text.isNotEmpty()) model.append(if (model.length > 1) "," else "").append(text)
                            }
                        }
                    }
                }
            }
        }
        return model.append(']').toString()
    }

    /**
     * Pre-built popup model for [results], constructed on the lookup worker thread (including
     * kanji lookups and dictionary stylesheet reads) so the main thread only dispatches it.
     */
    class Prepared(val results: List<LookupResult>, val entries: String, val pictures: JSONObject, val styles: Map<String, String>?,
                   internal val epoch: Int = 0, internal val forget: Boolean = false)

    /**
     * The worker marks pictures as sent in a copy of [pagePictures]: a model that is dropped (the
     * cursor went on to another word) leaves the page's set as it was, else the next lookup would
     * send only the key of a picture the page never got (and draw its alt text). [delivered]
     * records them once the model goes to the page.
     */
    fun prepare(results: List<LookupResult>, history: List<LookupHistory>, withWhere: Boolean, kinds: Map<String, String>): Prepared? {
        if (!PopupPage.available || theme == "classic") return null
        val pictures = JSONObject()
        var forget = false
        var epoch = 0
        val sent: MutableSet<String> = synchronized(pagePictures) {
            epoch = picturesEpoch
            forget = pagePictures.size > 4000
            if (forget) HashSet() else HashSet(pagePictures)
        }
        val text = modelText(results, history, withWhere, pictures, kinds, sent)
        val styles = runCatching { org.readers.app.reader.dict.DictionaryStore.get(context).database.styles() }.getOrNull()
        return Prepared(results, text, pictures, styles, epoch, forget)
    }

    /**
     * [prepared] is about to go to the page: its pictures are recorded as sent. False when the
     * page's set was cleared since it was prepared (a page loaded again), and it is made anew.
     */
    private fun delivered(prepared: Prepared): Boolean {
        synchronized(pagePictures) {
            if (prepared.epoch != picturesEpoch) return false
            if (prepared.forget) {
                pagePictures.clear()
                picturesEpoch++
                forgetPictures = true
            }
            prepared.pictures.keys().forEach { pagePictures.add(it) }
        }
        return true
    }

    /**
     * Shows the words found. With [history] (one per result, from the reader database), a quiet
     * line under each headword says how often it was looked up before; [withWhere] adds when
     * and in which game first.
     */
    fun showResults(results: List<LookupResult>, history: List<LookupHistory> = emptyList(), withWhere: Boolean = false,
                    prepared: Prepared? = null) {
        cancelEase()
        forgetBlur()
        uniform = true
        if (list.childCount > 0) list.removeAllViews()
        entries.clear()
        pageStates.clear()
        scroll.scrollTo(0, 0)
        shownResults = results
        shownHistory = history
        shownWithWhere = withWhere
        val onPage = page() != null
        if (onPage) {
            if (prepared != null && prepared.results === results && delivered(prepared)) {
                showOnPage(prepared.entries, prepared.pictures, null, prepared.styles)
            } else {
                // As JSON text: the glossaries go as they are stored, each headword's kept
                // (PopupModel.entryText), each picture sent once.
                synchronized(pagePictures) {
                    if (pagePictures.size > 4000) {
                        pagePictures.clear()
                        picturesEpoch++
                        forgetPictures = true
                    }
                }
                val pictures = JSONObject()
                showOnPage(modelText(results, history, withWhere, pictures), pictures, null)
            }
            leanEntries = true
            // When the WebView page draws the popup, keep only lightweight state (no native views).
            for (result in results) pageStates[result] = PageState()
            return
        }
        leanEntries = false
        for ((index, result) in results.withIndex()) {
            // As wide as the popup, so that every button box sits at its right edge.
            list.addView(
                resultView(result, history.getOrNull(index)?.takeIf { it.count > 0 }?.let { historyLine(it, withWhere) }, lean = false),
                LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT)
            )
        }
    }

    fun showMessage(message: String, offerDictionaries: Boolean) {
        cancelEase()
        uniform = false
        shownResults = emptyList()
        if (list.childCount > 0) list.removeAllViews()
        entries.clear()
        pageStates.clear()
        if (page() != null) {
            leanEntries = true
            showOnPage(JSONArray(), JSONObject().put("text", message).put("dictionaries", offerDictionaries))
            return
        }
        leanEntries = false
        list.addView(label(message, SENSE_SP, ReaderStyle.POPUP_TEXT).apply { setPadding(0, 0, dp(4f).toInt(), 0) })
        if (offerDictionaries) {
            list.addView(
                label(context.getString(R.string.reader_lookup_open_dictionaries), SENSE_SP, ReaderStyle.POPUP_ACCENT).apply {
                    setPadding(0, dp(8f).toInt(), dp(4f).toInt(), dp(4f).toInt())
                    setOnClickListener { onOpenDictionaries?.invoke() }
                }
            )
        }
    }

    /** Marks [result]'s headword as not in Anki, or takes the mark away. */
    fun setUnknown(result: LookupResult, unknown: Boolean) {
        if (leanEntries) {
            val ps = pageStates[result] ?: return
            if (ps.unknown == unknown) return
            ps.unknown = unknown
            page?.call("Reader.setUnknown(${shownResults.indexOf(result)}, $unknown)")
            return
        }
        val entry = entries[result] ?: return
        if (entry.unknown == unknown) return
        entry.unknown = unknown
        page?.call("Reader.setUnknown(${shownResults.indexOf(result)}, $unknown)")
        if (entry.last === entry.headline) entry.lastText = headline(result, unknown)
        else entry.headlineText = headline(result, unknown)
        apply(entry)
    }

    /** Whether [result]'s headword is marked as not in Anki. For tests. */
    fun isUnknown(result: LookupResult): Boolean =
        if (leanEntries) pageStates[result]?.unknown == true else entries[result]?.unknown == true

    private fun historyLine(history: LookupHistory, withWhere: Boolean): String {
        val count = if (history.count == 1) {
            context.getString(R.string.reader_lookup_history_once)
        } else {
            context.getString(R.string.reader_lookup_history_times, history.count)
        }
        if (!withWhere || history.firstTs <= 0) return count
        val day = java.text.SimpleDateFormat("yyyy/MM/dd", java.util.Locale.ROOT).format(java.util.Date(history.firstTs))
        val where = history.firstTitle.ifEmpty { history.firstGame }
        return if (where.isEmpty()) {
            context.getString(R.string.reader_lookup_history_first, count, day)
        } else {
            context.getString(R.string.reader_lookup_history_first_in, count, day, where)
        }
    }

    /** What the box of [result] offers, or null when the popup no longer shows it. */
    fun cardState(result: LookupResult): CardState? =
        if (leanEntries) pageStates[result]?.state else entries[result]?.state

    /** Batched Anki state update for [LookupLayer.askAnki]: one JS bridge call instead of 2*N. */
    class StateUpdate(val result: LookupResult, val state: CardState? = null, val unknown: Boolean? = null)

    fun setAnkiStates(updates: List<StateUpdate>) {
        if (updates.isEmpty()) return
        if (!leanEntries) {
            for (u in updates) {
                u.unknown?.let { setUnknown(u.result, it) }
                u.state?.let { setCardState(u.result, it) }
            }
            return
        }
        val arr = JSONArray()
        for (u in updates) {
            val ps = pageStates[u.result] ?: continue
            var changed = false
            val obj = JSONObject()
            if (u.unknown != null && ps.unknown != u.unknown) {
                ps.unknown = u.unknown
                obj.put("unknown", u.unknown)
                changed = true
            }
            if (u.state != null && ps.state != u.state) {
                ps.state = u.state
                obj.put("state", PopupModel.stateName(u.state))
                changed = true
            }
            if (changed) {
                obj.put("index", shownResults.indexOf(u.result))
                arr.put(obj)
            }
        }
        if (arr.length() > 0) page?.call("Reader.setStates($arr)")
    }

    /** Cycles characters on the Kanji tab (d-pad Left / Right on a controller). */
    fun kanjiStep(step: Int) {
        page?.call("Reader.kanjiStep(${if (step < 0) -1 else 1})")
    }

    private var stickX = 0f
    private var stickY = 0f

    /** Where the right stick is: from word to word of the meanings, which the page repeats while it is held. */
    fun stick(x: Float, y: Float) {
        if (kotlin.math.abs(x - stickX) < 0.05f && kotlin.math.abs(y - stickY) < 0.05f) return
        stickX = x
        stickY = y
        page?.call("Reader.stick($x, $y)")
    }

    /** The definition the controller is at, put on the card or taken off it. */
    fun pick() {
        page?.call("Reader.pick()")
    }

    /** Says the chosen entry's word, as its speaker does (a controller's L3, P on a keyboard). */
    fun sayChosen() {
        val page = page ?: return
        if (scroll.visibility == GONE) page.call("Reader.sayChosen()")
    }

    /** Opens or closes the chosen entry's "more" (a controller's east): a grammar entry's, for one. */
    fun toggleMore() {
        val page = page ?: return
        if (scroll.visibility == GONE) page.call("Reader.toggleMore()")
    }

    /** The same button pressed ([down]) and let go: the page tells a tap from a hold (popup.js, morePress). */
    fun more(down: Boolean) {
        val page = page ?: return
        if (scroll.visibility == GONE) page.call(if (down) "Reader.morePress()" else "Reader.moreRelease()")
    }

    // Whether an inflected word's parts are open with one before or after the one in hand ("parts").
    private var partBefore = false
    private var partAfter = false

    /** The part before (-1) or after (1); false when L1 and R1 are not the parts'. */
    fun part(step: Int): Boolean {
        val page = page ?: return false
        if (if (step < 0) !partBefore else !partAfter) return false
        page.call("Reader.part(${if (step < 0) -1 else 1})")
        return true
    }

    /** Whether the chosen entry has something open that was opened by hand ("opened"). */
    private var hasOpened = false

    /** Collapses what was opened last in the chosen entry; false when nothing is. */
    fun collapse(): Boolean {
        val page = page ?: return false
        if (!hasOpened) return false
        page.call("Reader.collapse()")
        return true
    }

    /** Presses the chosen entry's card button ([audio]: with the line's audio) through the page. */
    fun addChosen(audio: Boolean): Boolean {
        val p = page ?: return false
        p.call("Reader.addChosen($audio)")
        return true
    }

    /** Changes what the box of [result] offers. Does nothing when it is no longer shown. */
    fun setCardState(result: LookupResult, state: CardState) {
        if (leanEntries) {
            val ps = pageStates[result] ?: return
            if (ps.state == state) return
            ps.state = state
            page?.call("Reader.setBox(${shownResults.indexOf(result)}, ${JSONObject.quote(PopupModel.stateName(state))})")
            return
        }
        val entry = entries[result] ?: return
        entry.state = state
        page?.call("Reader.setBox(${shownResults.indexOf(result)}, ${JSONObject.quote(PopupModel.stateName(state))})")
        apply(entry)
    }

    private fun resultView(result: LookupResult, history: String?, lean: Boolean = false): View {
        val column = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(0, dp(3f).toInt(), 0, bottomRoom())
        }
        val corner = cardCorner
        val headline = label("", HEAD_SP, ReaderStyle.POPUP_TEXT)
        column.addView(headline, LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT))
        if (history != null) {
            column.addView(
                label(history, SMALL_SP, ReaderStyle.POPUP_DIM),
                LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT)
            )
        }
        val senses: CharSequence = if (lean) "" else senses(result)
        val last: TextView
        val lastText: CharSequence
        if (senses.isNotEmpty()) {
            headline.text = headline(result)
            last = label("", SENSE_SP, ReaderStyle.POPUP_TEXT).apply { setLineSpacing(0f, 1.08f) }
            lastText = senses
            column.addView(last, LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT))
        } else {
            last = headline
            lastText = headline(result)
        }

        val add = box(R.drawable.ic_reader_add, R.string.reader_lookup_add, ReaderStyle.POPUP_SIGN, corner)
        add.setOnClickListener { onAdd?.invoke(result, null, emptyList()) }
        val book = box(R.drawable.ic_reader_open_book, R.string.reader_lookup_in_deck, ReaderStyle.POPUP_BOOK_SIGN, corner)
        book.setOnClickListener { onShowNotes?.invoke(result) }
        val actions = LinearLayout(context).apply { orientation = LinearLayout.HORIZONTAL }
        val size = LinearLayout.LayoutParams(boxSize() + slopLeft(), boxSize() + slopTop())
        // The plus is the one nearer the corner, the book beside it.
        for (box in if (corner.left) listOf(add, book) else listOf(book, add)) {
            actions.addView(box, LinearLayout.LayoutParams(size))
        }

        val entry = Entry(result, column, headline, if (senses.isNotEmpty()) headline.text else lastText, last, lastText, add, book, actions)
        entries[result] = entry
        apply(entry)
        entry.view = FrameLayout(context).apply {
            background = ConsoleLook.entry(resources.displayMetrics.density, entries.size == 1, headline)
            addView(column, LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT))
            addView(
                actions,
                LayoutParams(
                    LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT,
                    (if (corner.top) Gravity.TOP else Gravity.BOTTOM) or (if (corner.left) Gravity.START else Gravity.END)
                )
            )
        }
        return entry.view
    }

    /** Shows the boxes [entry]'s state calls for and keeps the text clear of them. */
    private fun apply(entry: Entry) {
        val inDeck = entry.state == CardState.IN_DECK
        val working = entry.state == CardState.WORKING
        entry.book.visibility = if (inDeck) VISIBLE else GONE
        entry.add.visibility = if (inDeck && !allowDuplicates) GONE else VISIBLE
        entry.add.isEnabled = !working
        entry.add.alpha = if (working) 0.4f else 1f
        (entry.add.drawable as? Ring)?.stop()
        when (entry.state) {
            CardState.CHECKING -> entry.add.setImageDrawable(Ring(ReaderStyle.POPUP_SIGN).also { it.start() })
            CardState.AWAY -> entry.add.setImageDrawable(
                Away(context.getDrawable(R.drawable.ic_reader_add)!!.mutate(), ReaderStyle.POPUP_SIGN)
            )
            else -> if (entry.add.drawable is Ring || entry.add.drawable is Away) {
                entry.add.setImageResource(R.drawable.ic_reader_add)
            }
        }
        val boxes = (if (entry.book.visibility == VISIBLE) 1 else 0) + (if (entry.add.visibility == VISIBLE) 1 else 0)
        val room = boxes * (boxSize() + slopLeft())
        val corner = cardCorner
        // The text keeps clear of the boxes. Bottom right: a blank as wide as them ends the
        // text, so the last line stops short of them (or the blank takes a line of its own).
        // Top left: such a blank begins the headline. Top right: the headline stops short of
        // them. Bottom left: they have a row of their own under the text.
        fun withRoom(text: CharSequence, before: Boolean, after: Boolean) = SpannableStringBuilder().apply {
            if (before && room > 0) {
                append("￼", Room(room), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
                append(' ')
            }
            append(text)
            if (after && room > 0) {
                append(' ')
                append("￼", Room(room), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
            }
        }
        val first = corner == Corner.TOP_LEFT
        val end = corner == Corner.BOTTOM_RIGHT
        if (entry.last === entry.headline) {
            entry.last.text = withRoom(entry.lastText, first, end)
        } else {
            entry.headline.text = withRoom(entry.headlineText, first, false)
            entry.last.text = withRoom(entry.lastText, false, end)
        }
        entry.headline.setPadding(0, 0, if (corner == Corner.TOP_RIGHT) room else 0, 0)
        entry.column.setPadding(
            0, dp(3f).toInt(), 0,
            bottomRoom() + if (corner == Corner.BOTTOM_LEFT && boxes > 0) boxSize() + dp(2f).toInt() else 0
        )
    }

    /**
     * The turning ring of a box whose word is still being looked for in Anki: a faint circle
     * and three quarters of it turning. It stands still where the system's animations are off.
     */
    private class Ring(private val colour: Int) : Drawable() {
        private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.STROKE
            strokeCap = Paint.Cap.ROUND
        }
        private var turned = 0f
        private val animator = ValueAnimator.ofFloat(0f, 360f).apply {
            duration = 900
            repeatCount = ValueAnimator.INFINITE
            interpolator = LinearInterpolator()
            addUpdateListener {
                turned = it.animatedValue as Float
                invalidateSelf()
            }
        }

        fun start() = animator.start()

        fun stop() = animator.cancel()

        override fun draw(canvas: Canvas) {
            val box = bounds
            val stroke = maxOf(1.6f, box.width() / 9f)
            paint.strokeWidth = stroke
            val oval = RectF(box).apply { inset(stroke, stroke) }
            paint.color = (colour and 0x00FFFFFF) or 0x50000000
            canvas.drawOval(oval, paint)
            paint.color = colour
            canvas.drawArc(oval, turned - 90f, 270f, false, paint)
        }

        override fun getIntrinsicWidth() = 24

        override fun getIntrinsicHeight() = 24

        override fun setAlpha(alpha: Int) {
            paint.alpha = alpha
        }

        override fun setColorFilter(colorFilter: ColorFilter?) = Unit

        @Deprecated("Deprecated in Java")
        override fun getOpacity() = PixelFormat.TRANSLUCENT
    }

    /** The plus of a box whose Anki did not answer: dimmed, with a grey dot in its corner. */
    private class Away(private val plus: Drawable, colour: Int) : Drawable() {
        private val dot = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = 0xFF8A8AA0.toInt() }

        init {
            plus.setTint(colour)
            plus.alpha = 150
        }

        override fun draw(canvas: Canvas) {
            plus.bounds = bounds
            plus.draw(canvas)
            val radius = bounds.width() * 0.17f
            canvas.drawCircle(bounds.right - radius, bounds.top + radius, radius, dot)
        }

        override fun getIntrinsicWidth() = plus.intrinsicWidth

        override fun getIntrinsicHeight() = plus.intrinsicHeight

        override fun setAlpha(alpha: Int) = Unit

        override fun setColorFilter(colorFilter: ColorFilter?) = Unit

        @Deprecated("Deprecated in Java")
        override fun getOpacity() = PixelFormat.TRANSLUCENT
    }

    /** A soft tint behind a headword not in Anki, and a line under it. */
    private class UnknownMark(private val colour: Int, private val radius: Float) : ReplacementSpan() {
        override fun getSize(paint: Paint, text: CharSequence?, start: Int, end: Int, fm: Paint.FontMetricsInt?): Int {
            fm?.let { paint.getFontMetricsInt(it) }
            return paint.measureText(text, start, end).toInt() + (2 * radius).toInt()
        }

        override fun draw(
            canvas: Canvas,
            text: CharSequence?,
            start: Int,
            end: Int,
            x: Float,
            top: Int,
            y: Int,
            bottom: Int,
            paint: Paint
        ) {
            val width = paint.measureText(text, start, end) + 2 * radius
            val textColour = paint.color
            val style = paint.style
            paint.style = Paint.Style.FILL
            paint.color = (colour and 0x00FFFFFF) or 0x30000000
            canvas.drawRoundRect(x, top.toFloat(), x + width, bottom.toFloat(), radius, radius, paint)
            paint.color = (colour and 0x00FFFFFF) or 0xA0000000.toInt()
            val line = maxOf(2f, radius / 2)
            canvas.drawRoundRect(x + radius / 2, bottom - line, x + width - radius / 2, bottom.toFloat(), line / 2, line / 2, paint)
            paint.color = textColour
            paint.style = style
            canvas.drawText(text ?: return, start, end, x + radius, y.toFloat(), paint)
        }
    }

    /** Space at the end of a text for what is drawn over that corner. */
    private class Room(val width: Int) : ReplacementSpan() {
        override fun getSize(paint: Paint, text: CharSequence?, start: Int, end: Int, fm: Paint.FontMetricsInt?) =
            width

        override fun draw(
            canvas: Canvas,
            text: CharSequence?,
            start: Int,
            end: Int,
            x: Float,
            top: Int,
            y: Int,
            bottom: Int,
            paint: Paint
        ) = Unit
    }

    // The box is a little taller than a line of senses. It stands on the bottom edge of its
    // headword's part, and that part's text ends [bottomRoom] above the edge, so the box
    // reaches no higher than the last line does.
    private fun boxSize() = dp(BOX_DP * textScale / 100f).toInt()

    private fun bottomRoom() = dp(BOTTOM_DP * textScale / 100f).toInt()

    // The button takes touches a little beyond the box it shows, towards the middle of the popup.
    private fun slopLeft() = dp(8f).toInt()

    private fun slopTop() = dp(10f).toInt()

    private fun box(icon: Int, description: Int, colour: Int, corner: Corner) = ImageButton(context).apply {
        setImageResource(icon)
        imageTintList = ColorStateList.valueOf(colour)
        scaleType = ImageView.ScaleType.FIT_CENTER
        contentDescription = context.getString(description)
        val left = if (corner.left) 0 else slopLeft()
        val right = if (corner.left) slopLeft() else 0
        val top = if (corner.top) 0 else slopTop()
        val bottom = if (corner.top) slopTop() else 0
        background = InsetDrawable(boxBackground(colour), left, top, right, bottom)
        val inset = (boxSize() * 0.17f).toInt()
        setPadding(left + inset, top + inset, right + inset, bottom + inset)
    }

    // Filled, not see-through: a box that waits in the popup's corner has text passing under it.
    private fun boxBackground(colour: Int): Drawable {
        fun shape(fill: Int) = GradientDrawable().apply {
            setColor(fill)
            cornerRadius = dp(4f)
            setStroke(dp(1f).toInt().coerceAtLeast(1), (colour and 0x00FFFFFF) or 0xA0000000.toInt())
        }
        return StateListDrawable().apply {
            addState(intArrayOf(android.R.attr.state_pressed), shape(ReaderStyle.POPUP_BOX_PRESSED))
            addState(intArrayOf(), shape(ReaderStyle.POPUP_BOX))
        }
    }

    /** The word, its reading, how it was inflected, and what frequency and pitch lists say. */
    private fun headline(result: LookupResult, unknown: Boolean = false): CharSequence = SpannableStringBuilder().apply {
        append(result.expression, StyleSpan(Typeface.BOLD), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
        if (unknown && markUnknown) {
            setSpan(UnknownMark(ReaderStyle.POPUP_ACCENT, dp(4f)), 0, length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
        }
        val small = (px(SMALL_SP)).toInt()
        fun addSmall(text: String, colour: Int) {
            val start = length
            append("  ").append(text)
            setSpan(AbsoluteSizeSpan(small), start, length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
            setSpan(ForegroundColorSpan(colour), start, length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
        }
        if (result.displayReading.isNotEmpty()) addSmall(result.displayReading, ReaderStyle.POPUP_DIM)
        if (result.reasons.isNotEmpty()) addSmall("« " + result.reasons.joinToString(" « "), ReaderStyle.POPUP_ACCENT)
        for (pitch in result.pitches) addSmall(pitch.positions.joinToString(",", "[", "]"), ReaderStyle.POPUP_ACCENT)
        for (frequency in result.frequencies) {
            addSmall("${frequency.dictionary} ${frequency.display}", ReaderStyle.POPUP_DIM)
        }
    }

    /**
     * One line per sense: its number, its tags where they differ from the sense before, its
     * glosses run together, and the dictionary's notes on it. With entries from several
     * dictionaries, each dictionary's senses are headed by its name.
     */
    private fun senses(result: LookupResult): CharSequence = SpannableStringBuilder().apply {
        val small = px(SMALL_SP).toInt()
        fun dim(text: String) {
            val start = length
            append(text)
            setSpan(AbsoluteSizeSpan(small), start, length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
            setSpan(ForegroundColorSpan(ReaderStyle.POPUP_DIM), start, length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
        }
        val entries = result.entries.filterNot(::isFormsList)
        val several = entries.map { it.dictionary }.distinct().size > 1
        var dictionary: String? = null
        var number = 0
        var lastTags = ""
        for (entry in entries) {
            val definitions = GlossaryRenderer.compact(entry.glossaryJson)
            if (definitions.isEmpty()) continue
            if (isNotEmpty()) append('\n')
            if (entry.dictionary != dictionary) {
                dictionary = entry.dictionary
                number = 0
                lastTags = ""
                if (several) {
                    dim(entry.dictionary)
                    append('\n')
                }
            }
            number++
            // Numbers among the tags only repeat the order of the senses.
            val tags = entry.definitionTags.split(' ').filter { it.isNotBlank() && it.toIntOrNull() == null }
                .joinToString(",")
            dim("$number ")
            if (tags.isNotEmpty() && tags != lastTags) dim("$tags ")
            lastTags = tags
            append(definitions.joinToString(" | ") { it.glosses })
            val notes = definitions.map { it.notes }.filter { it.isNotEmpty() }.joinToString("; ")
            if (notes.isNotEmpty()) dim(" ($notes)")
        }
    }

    /** JMdict lists a word's other spellings as an entry of its own; that is not a sense. */
    private fun isFormsList(entry: TermEntry): Boolean =
        entry.definitionTags.split(' ').any { it == "forms" }

    private fun label(text: String, sizeSp: Float, color: Int) = TextView(context).apply {
        this.text = text
        setTextSize(TypedValue.COMPLEX_UNIT_PX, px(sizeSp))
        setTextColor(color)
        includeFontPadding = false
    }

    /** A text size in pixels, with the popup's own scale applied. */
    private fun px(sizeSp: Float): Float =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, sizeSp, resources.displayMetrics) * textScale / 100f

    private fun dp(value: Float) =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, resources.displayMetrics)

    private companion object {
        const val HEAD_SP = 17f
        const val SENSE_SP = 13f
        const val SMALL_SP = 11f
        const val BOX_DP = 24f
        const val BOTTOM_DP = 8f
        val blurWorker: java.util.concurrent.ExecutorService =
            java.util.concurrent.Executors.newSingleThreadExecutor { r -> Thread(r, "ReaderBlur") }
    }
}
