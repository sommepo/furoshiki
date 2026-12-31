package io.github.sommepo.furoshiki

import android.app.Activity
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.os.Handler
import android.os.Looper
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import io.github.sommepo.furoshiki.reader.ReaderSettings
import org.json.JSONObject
import java.net.URLEncoder
import kotlin.concurrent.thread

/**
 * The guide's next step over the game, in its top left corner (the desktop's GuideOverlay): the
 * first step not ticked yet of the section the checklist stands at, its note, how far the section
 * is. Shown and hidden from the menu over the game or with Select and L1; Select and R1, or a long
 * press on the card, ticks the step shown. The guide is VN Guide's ([VnGuides]), and a tap on the
 * card opens its menu, or the paired service's list of steps ([onTap]).
 */
class GuideCard(private val activity: Activity, private val gameId: String) {
    private val main = Handler(Looper.getMainLooper())
    private val density = activity.resources.displayMetrics.density
    private var service: String? = null
    private var slug = ""
    private var stepId = ""
    private var asking = false

    /** VN Guide's guide of the game, where it has one and no guide service is set up. */
    val own: VnGuides? = if (paired()) null else VnGuides(activity, gameId).takeIf { it.offered }

    /** A tap on the card. */
    var onTap: () -> Unit = {}

    /** Called when VN Guide's guide has changed, after the card. */
    var onChanged: () -> Unit = {}

    private val head = text(11f, MUTED, bold = true)
    private val step = text(16f, INK, bold = false)
    private val note = text(12.5f, MUTED, bold = false)
    private val foot = text(10.5f, MUTED, bold = false)

    val view: LinearLayout = LinearLayout(activity).apply {
        orientation = LinearLayout.VERTICAL
        val pad = (14 * density).toInt()
        setPadding(pad + (4 * density).toInt(), pad, pad, pad)
        background = GradientDrawable().apply {
            cornerRadius = 10 * density
            setColor(GROUND)
        }
        addView(head)
        addView(step, LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT).apply {
            topMargin = (6 * density).toInt()
        })
        addView(note)
        addView(foot, LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT).apply {
            topMargin = (8 * density).toInt()
        })
        visibility = View.GONE
        // A long press ticks the step shown; a tap opens the menu or the steps.
        setOnLongClickListener { done(); true }
        setOnClickListener { onTap() }
    }

    private val again = object : Runnable {
        override fun run() {
            ask()
            main.postDelayed(this, 30_000)
        }
    }

    /** Adds the card to the game's frame, over the picture, in the top left corner. */
    fun addTo(frame: FrameLayout) {
        val width = (activity.resources.displayMetrics.widthPixels * .34f).toInt().coerceIn((300 * density).toInt(), (520 * density).toInt())
        frame.addView(view, FrameLayout.LayoutParams(width, FrameLayout.LayoutParams.WRAP_CONTENT, Gravity.TOP or Gravity.START).apply {
            leftMargin = (16 * density).toInt()
            topMargin = (16 * density).toInt()
        })
    }

    val shown: Boolean get() = view.visibility == View.VISIBLE

    init {
        own?.changed = {
            if (shown) showOwn()
            onChanged()
        }
    }

    /** Whether there is a guide to show. */
    fun offered(): Boolean = own != null || paired()

    /**
     * Whether Select with L1 (1) or R1 (2) is the guide's. With VN Guide's guide they are the game's
     * until its guide was opened, and Select and R1 while it is hidden.
     */
    fun takesChord(shoulder: Int): Boolean = if (own != null) shown || shoulder == 1 && own.begun else paired()

    /** Whether a guide service can be asked on this device: the dev line's. */
    private fun paired(): Boolean =
        false

    fun toggle() {
        if (shown) {
            hide()
            return
        }
        view.visibility = View.VISIBLE
        if (own != null) {
            own.open()
            showOwn()
            return
        }
        if (slug.isEmpty()) say(activity.getString(R.string.guide_asking))
        main.removeCallbacks(again)
        main.post(again)
    }

    fun hide() {
        view.visibility = View.GONE
        main.removeCallbacks(again)
    }

    private fun showOwn() {
        val guide = own ?: return
        if (guide.steps.isEmpty()) {
            say(activity.getString(if (guide.failed) R.string.guide_not_downloaded else R.string.guide_asking))
            return
        }
        val next = guide.steps.getOrNull(guide.done)
        head.text = guide.routeTitle.uppercase()
        step.setTextColor(if (next != null) INK else MUTED)
        step.text = next?.text ?: activity.getString(R.string.guide_route_done)
        note.text = next?.note.orEmpty()
        note.visibility = if (next?.note.isNullOrEmpty()) View.GONE else View.VISIBLE
        foot.text = "${guide.done} / ${guide.steps.size}"
    }

    private fun say(text: String) {
        head.text = activity.getString(R.string.guide_head)
        step.text = text
        step.setTextColor(MUTED)
        note.visibility = View.GONE
        foot.text = ""
    }

    /** Said where no guide service is known. A published build asks for no guide ([offered]). */
    private fun noGuide(): Int =
        R.string.guide_no_answer

    /** Every step of the paired service's guide, by section; [given] has none where it cannot be had, and then says why. */
    class Whole(val slug: String, val title: String, val at: Int, val steps: List<ShelfMenu.Check>, val said: String)

    fun askWhole(given: (Whole) -> Unit) {
        thread(name = "GuideSteps") {
            val whole = runCatching {
                val at = serviceAt() ?: return@runCatching Whole("", "", 0, emptyList(), activity.getString(noGuide()))
                val json = JSONObject(Http.get("$at/api/guide?all=1&game_id=" + URLEncoder.encode(gameId, "UTF-8")))
                read(json).let { if (it.slug.isEmpty()) Whole("", "", 0, emptyList(), activity.getString(R.string.guide_none)) else it }
            }.getOrElse {
                android.util.Log.w("GuideCard", "the guide service did not answer", it)
                Whole("", "", 0, emptyList(), activity.getString(R.string.guide_no_answer))
            }
            main.post { given(whole) }
        }
    }

    private val ticks by lazy { java.util.concurrent.Executors.newSingleThreadExecutor { Thread(it, "GuideTick").apply { isDaemon = true } } }

    /** Keeps a step at the paired service, in the order they were pressed; [kept] says whether it was. */
    fun keep(slug: String, id: String, done: Boolean, kept: (Boolean) -> Unit) = ticks.execute {
        val ok = runCatching { tick(serviceAt()!!, slug, id, done) }.isSuccess
        main.post {
            if (shown) ask()
            kept(ok)
        }
    }

    private fun tick(at: String, slug: String, id: String, done: Boolean) {
        Http.post("$at/api/guide/" + URLEncoder.encode(slug, "UTF-8") + "/tick", JSONObject().put("id", id).put("done", done).toString())
    }

    private fun serviceAt(): String? = service ?: (Services.of(activity, "furochibi").ifEmpty { null } ?: findService()).also { service = it }

    private fun ask() {
        if (asking) return
        asking = true
        thread(name = "Guide") {
            val answer = runCatching {
                val at = serviceAt() ?: return@runCatching null to activity.getString(noGuide())
                val json = JSONObject(Http.get("$at/api/guide?game_id=" + URLEncoder.encode(gameId, "UTF-8")))
                json to ""
            }.getOrElse {
                android.util.Log.w("GuideCard", "the guide service did not answer", it)
                null to activity.getString(R.string.guide_no_answer)
            }
            main.post {
                asking = false
                val json = answer.first
                if (json == null || json.optString("slug").isEmpty()) {
                    slug = ""
                    say(answer.second.ifEmpty { activity.getString(R.string.guide_none) })
                } else {
                    show(json)
                }
            }
        }
    }

    private fun show(json: JSONObject) {
        slug = json.optString("slug")
        val section = json.optJSONObject("section")
        val title = section?.optString("title").orEmpty()
        val sub = section?.optString("sub").orEmpty()
        head.text = (if (sub.isEmpty()) title else "$title · $sub").uppercase()
        val steps = json.optJSONArray("steps")
        var next: JSONObject? = null
        for (i in 0 until (steps?.length() ?: 0)) {
            val each = steps!!.getJSONObject(i)
            if (!each.optBoolean("done")) {
                next = each
                break
            }
        }
        stepId = next?.optString("id").orEmpty()
        step.setTextColor(if (next != null) INK else MUTED)
        step.text = next?.optString("text")?.trim() ?: activity.getString(R.string.guide_section_done)
        val noteText = next?.optString("note")?.trim().orEmpty()
        note.text = noteText
        note.visibility = if (noteText.isEmpty()) View.GONE else View.VISIBLE
        val done = json.optInt("done")
        val total = json.optInt("total")
        foot.text = if (total > 0) "$done / $total" else ""
    }

    /** Ticks the step shown and asks for where the checklist stands now. */
    fun done() {
        if (own != null) {
            if (shown) own.move(1)
            return
        }
        val at = service ?: return
        if (!shown || slug.isEmpty() || stepId.isEmpty()) return
        val id = stepId
        stepId = ""
        step.setTextColor(MUTED)
        thread(name = "GuideTick") {
            runCatching { tick(at, slug, id, true) }
            main.post { ask() }
        }
    }

    /** Goes back to the step before. */
    fun back() {
        if (shown) own?.move(-1)
    }

    /** Furochibi's address, as the paired save sync service names it. */
    private fun findService(): String? {
        return null
    }

    private fun text(size: Float, colour: Int, bold: Boolean) = TextView(activity).apply {
        setTextSize(TypedValue.COMPLEX_UNIT_SP, size)
        setTextColor(colour)
        if (bold) {
            typeface = Typeface.DEFAULT_BOLD
            letterSpacing = .08f
        }
    }

    companion object {
        /** The service's answer as steps under their sections' titles; the section it stands at where it gives no others. */
        internal fun read(json: JSONObject): Whole {
            fun name(of: JSONObject?): String {
                val sub = of?.optString("sub").orEmpty()
                return of?.optString("title").orEmpty() + if (sub.isEmpty()) "" else " · $sub"
            }
            val here = json.optJSONObject("section")
            val all = json.optJSONArray("sections")
            val steps = ArrayList<ShelfMenu.Check>()
            var at = 0
            fun add(from: JSONObject) {
                val list = from.optJSONArray("steps") ?: return
                for (i in 0 until list.length()) {
                    val each = list.getJSONObject(i)
                    val id = each.optString("id")
                    if (id.isNotEmpty()) steps += ShelfMenu.Check(id, each.optString("text").trim(), each.optString("note").trim(), each.optBoolean("done"))
                }
            }
            if (all == null) add(json)
            else for (i in 0 until all.length()) {
                val section = all.getJSONObject(i)
                if ((section.optJSONArray("steps")?.length() ?: 0) == 0) continue
                if (section.optString("id") == here?.optString("id")) at = steps.size
                steps += ShelfMenu.Check("", name(section), "", false)
                add(section)
            }
            return Whole(json.optString("slug"), if (all == null) name(here) else json.optString("title"), at, steps, "")
        }

        // Furoshiki's Kon: indigo glass, cream type.
        private val GROUND = Color.argb(225, 16, 26, 58)
        private val INK = Color.rgb(236, 229, 211)
        private val MUTED = Color.rgb(138, 147, 181)
    }
}
