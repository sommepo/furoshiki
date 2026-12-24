// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.ocr

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.os.Bundle
import android.text.TextUtils
import android.util.TypedValue
import android.view.Gravity
import android.view.Menu
import android.view.View
import android.view.ViewGroup
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.RadioButton
import android.widget.TextView
import androidx.activity.OnBackPressedCallback
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.google.android.material.bottomsheet.BottomSheetDialog
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.google.android.material.materialswitch.MaterialSwitch
import io.github.sommepo.furoshiki.GameScriptsActivity
import io.github.sommepo.furoshiki.Places
import io.github.sommepo.furoshiki.R
import io.github.sommepo.furoshiki.Services
import io.github.sommepo.furoshiki.companion.AppTitles
import io.github.sommepo.furoshiki.reader.ui.ListParts
import io.github.sommepo.furoshiki.reader.ui.ReaderScreen
import java.io.File
import java.util.concurrent.Executors
import org.json.JSONArray

/**
 * Settings › OCR: the games that have an OCR record ([OcrAreas]) with their text areas, each
 * turned on or off, cleared or removed here (areas are drawn over the running game, OcrSetup);
 * and the engines ([OcrSettings]), one of them chosen, with meikiocr's download ([OcrModels],
 * [OcrDownload]). Laid out as Saves and Game scripts: tabs under the header, the games under each
 * console's heading that folds, a tap opens a game's sheet. Runs in the `:game` process, where
 * a game's OCR reads the same files.
 */
class OcrActivity : ReaderScreen() {
    override val titleRes = R.string.furoshiki_ocr

    /** One game of the list: its record joined with what the library knows of it. */
    data class Listed(val id: String, val title: String, val console: String, val game: OcrGame)

    private val worker = Executors.newSingleThreadExecutor()
    private val areas by lazy { OcrAreas(File(filesDir, "ocr-areas.json")) }
    private lateinit var tabs: LinearLayout
    private lateinit var strip: ListParts.Strip
    private lateinit var stripCancel: View
    private lateinit var stripOk: View
    private lateinit var recycler: RecyclerView
    private lateinit var status: TextView
    private lateinit var search: ListParts.Search

    private var tab = GAMES
    private var query = ""
    private var games: List<Listed> = emptyList()
    private val folded = HashSet<String>()

    /** The consoles folded by hand among a search's results, which start open. */
    private val foldedResults = HashSet<String>()
    private var resultsOf = ""

    private fun foldedNow() = if (query.isNotEmpty()) foldedResults else folded

    private sealed class Item {
        data class Head(val key: String, val games: List<Listed>) : Item()
        data class Row(val game: Listed) : Item()
        /** An engine's row; [vocr] is the device's with VOCR6 reading the horizontal lines. */
        data class Engine(val engine: OcrEngine, val vocr: Boolean = false) : Item()
        data class Note(val text: String, val hot: Boolean) : Item()
    }
    private val items = ArrayList<Item>()

    /** Whether the rows were last drawn with a download running: they change as one starts or ends. */
    private var drawnRunning = false

    private val downloadListener: (OcrDownload.Status) -> Unit = {
        showStrip()
        if (it.running != drawnRunning || !it.running) show()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        tab = savedInstanceState?.getInt(EXTRA_TAB) ?: intent.getIntExtra(EXTRA_TAB, GAMES)

        search = ListParts.Search(this, getString(R.string.ocr_search_games), { text ->
            query = text.trim()
            show()
        }) { closeSearch() }
        content.addView(search, LinearLayout.LayoutParams(MATCH, WRAP))

        tabs = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            setPadding(dp(8f), 0, dp(8f), 0)
        }
        content.addView(tabs, LinearLayout.LayoutParams(MATCH, WRAP))
        content.addView(ListParts.hairline(this), LinearLayout.LayoutParams(MATCH, 1))

        strip = ListParts.Strip(this)
        stripCancel = ListParts.flat(this, getString(R.string.ocr_cancel)) { OcrDownload.cancel() }
        stripOk = ListParts.flat(this, getString(R.string.ocr_ok)) {
            OcrDownload.seen()
            showStrip()
        }
        strip.buttons.addView(stripCancel)
        strip.buttons.addView(stripOk)
        content.addView(strip, LinearLayout.LayoutParams(MATCH, WRAP))

        status = note("").apply {
            setPadding(dp(16f), dp(6f), dp(16f), dp(6f))
            visibility = View.GONE
        }
        content.addView(status, LinearLayout.LayoutParams(MATCH, WRAP))

        recycler = RecyclerView(this).apply {
            layoutManager = LinearLayoutManager(this@OcrActivity)
            adapter = rows
            itemAnimator = null
            addItemDecoration(hairlines)
        }
        content.addView(recycler, LinearLayout.LayoutParams(MATCH, 0, 1f))

        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                if (search.isOpen) closeSearch() else finish()
            }
        })
        renderChrome()
        reload()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putInt(EXTRA_TAB, tab)
    }

    override fun onResume() {
        super.onResume()
        OcrDownload.listen(downloadListener)
        showStrip()
        show()
    }

    override fun onPause() {
        OcrDownload.unlisten(downloadListener)
        super.onPause()
    }

    override fun onDestroy() {
        worker.shutdown()
        super.onDestroy()
    }

    private val hairlines = object : RecyclerView.ItemDecoration() {
        private val paint = Paint()
        override fun onDraw(canvas: Canvas, parent: RecyclerView, state: RecyclerView.State) {
            paint.color = (ListParts.ink(parent) and 0x00FFFFFF) or 0x1E000000
            for (i in 0 until parent.childCount) {
                val child = parent.getChildAt(i)
                canvas.drawRect(child.left.toFloat(), child.bottom - 1f, child.right.toFloat(), child.bottom.toFloat(), paint)
            }
        }
    }

    private fun say(text: String) {
        status.text = text
        status.visibility = if (text.isEmpty()) View.GONE else View.VISIBLE
    }

    private fun closeSearch() {
        search.close()
        query = ""
        show()
    }

    private fun renderChrome() {
        val menu = toolbar.menu
        menu.clear()
        fun icon(id: Int) = getDrawable(id)!!.mutate().apply { setTint(ListParts.muted(toolbar)) }
        toolbar.navigationIcon = icon(R.drawable.ic_reader_x_back)
        toolbar.setNavigationContentDescription(R.string.reader_back)
        toolbar.setNavigationOnClickListener { finish() }
        if (tab == GAMES) {
            menu.add(Menu.NONE, MENU_SEARCH, Menu.NONE, getString(R.string.ocr_search_games)).apply {
                setIcon(icon(R.drawable.ic_reader_x_search))
                setShowAsAction(android.view.MenuItem.SHOW_AS_ACTION_ALWAYS)
            }
            menu.add(Menu.NONE, MENU_REFRESH, Menu.NONE, getString(R.string.ocr_refresh))
        }
        toolbar.setOnMenuItemClickListener { item ->
            when (item.itemId) {
                MENU_SEARCH -> search.open()
                MENU_REFRESH -> reload()
            }
            true
        }
        renderTabs()
    }

    /** The tabs: words in small capitals, the one shown in ink over an accent line. */
    private fun renderTabs() {
        tabs.removeAllViews()
        for ((which, said) in listOf(GAMES to getString(R.string.ocr_tab_games), ENGINES to getString(R.string.ocr_tab_engines))) {
            val on = which == tab
            tabs.addView(ListParts.caps(this, said, 12f).apply {
                gravity = Gravity.CENTER
                setPadding(dp(12f), dp(14f), dp(12f), dp(12f))
                setTextColor(if (on) ListParts.ink(this) else ListParts.muted(this))
                if (on) background = android.graphics.drawable.LayerDrawable(arrayOf(
                    android.graphics.drawable.ColorDrawable(ListParts.accent(this)))).apply {
                    setLayerInset(0, 0, dp(44f), 0, 0)
                }
                isClickable = true
                isFocusable = true
                setOnClickListener {
                    if (tab != which) {
                        tab = which
                        if (search.isOpen) search.close()
                        query = ""
                        say("")
                        renderChrome()
                        show()
                    }
                }
            }, LinearLayout.LayoutParams(WRAP, dp(46f)))
        }
    }

    private fun submit(task: () -> Unit) {
        if (!worker.isShutdown && !isDestroyed) runCatching { worker.execute(task) }
    }

    /** The games again: the records, joined with the library's titles and consoles. */
    private fun reload() {
        submit {
            val library = HashMap<String, Pair<String, String>>()
            for (key in Places.CORES.keys) {
                val listed = runCatching { JSONArray(Places.gamesFile(this, key).readText()) }.getOrNull() ?: continue
                for (i in 0 until listed.length()) {
                    val one = listed.optJSONObject(i) ?: continue
                    val id = one.optString("id").trim().uppercase()
                    if (id.isNotEmpty()) library.putIfAbsent(id, one.optString("title").ifEmpty { id } to key)
                }
            }
            val apps = runCatching { AppTitles.list(this) }.getOrDefault(JSONArray())
            for (i in 0 until apps.length()) {
                val one = apps.optJSONObject(i) ?: continue
                val id = one.optString("id").trim().uppercase()
                if (id.isNotEmpty()) library.putIfAbsent(id, one.optString("title").ifEmpty { id } to AppTitles.CONSOLE)
            }
            val records = areas.games().associateWith { areas.of(it) }
            val joined = join(records, library) { GameScriptsActivity.consoleOfId(it) }
            runOnUiThread {
                if (isDestroyed || isFinishing) return@runOnUiThread
                games = joined
                show()
            }
        }
    }

    private fun passes(game: Listed): Boolean {
        val wanted = query.split(' ').filter { it.isNotEmpty() }
        return wanted.all { word -> listOf(game.title, game.id, consoleName(game.console)).any { it.contains(word, ignoreCase = true) } }
    }

    private fun consoleName(key: String): String = when (key) {
        "" -> getString(R.string.ocr_other_games)
        AppTitles.CONSOLE -> AppTitles.SYSTEM
        else -> Places.fullName(key)
    }

    /** The rows again: on Games each console's games under headings that fold, on Engines the engines. */
    private fun show() {
        if (isDestroyed) return
        drawnRunning = OcrDownload.status.running
        items.clear()
        if (tab == GAMES) {
            val narrowed = query.isNotEmpty()
            if (resultsOf != query) {
                resultsOf = query
                foldedResults.clear()
            }
            val listed = games.filter { passes(it) }
            val order = Places.CORES.keys.toList() + AppTitles.CONSOLE + ""
            for (key in order + listed.map { it.console }.distinct().filter { it !in order }) {
                val inside = listed.filter { it.console == key }
                if (inside.isEmpty()) continue
                items += Item.Head(key, inside)
                if (key !in foldedNow()) inside.forEach { items += Item.Row(it) }
            }
            say(when {
                items.isNotEmpty() -> ""
                narrowed -> getString(R.string.ocr_no_match)
                else -> getString(R.string.ocr_no_games)
            })
        } else {
            say("")
            val engines = buildList {
                add(OcrEngine.DEVICE)
                add(OcrEngine.LENS)
                add(OcrEngine.SERVICE)
            }
            for (engine in engines) {
                // meikiocr, the device's default engine, first, then VOCR6.
                items += Item.Engine(engine)
                if (engine == OcrEngine.DEVICE && (OcrModels.vocrFiles(this).isNotEmpty() || OcrModels.vocrDownloaded(this))) {
                    items += Item.Engine(engine, vocr = true)
                }
            }
            if (!OcrDownload.status.running) choiceNote()?.let { items += Item.Note(it, true) }
        }
        rows.notifyDataSetChanged()
    }

    // ---- The engines ----

    private fun serviceNamed(): String = Services.of(this, "furochibi")

    private fun serviceKnown(settings: OcrSettings) = settings.address.isNotEmpty() || serviceNamed().isNotEmpty()

    private fun engineName(engine: OcrEngine): String = getString(when (engine) {
        OcrEngine.DEVICE -> R.string.ocr_engine_device
        OcrEngine.LENS -> R.string.ocr_engine_lens
        OcrEngine.SERVICE -> R.string.ocr_engine_service
    })

    /** What is said under the engines when the one chosen can't read: which one reads instead, or none. */
    private fun choiceNote(): String? {
        val settings = OcrSettings.read(this)
        val known = serviceKnown(settings)
        val wanted = OcrSettings.wanted(settings.engine, OcrSettings.dev, known)
        val using = OcrSettings.choose(settings.engine, OcrSettings.dev, known, OcrSource.deviceAvailable(this))
        return when {
            using == null -> getString(R.string.ocr_none_usable)
            using == wanted -> null
            wanted == OcrEngine.DEVICE -> getString(R.string.ocr_chosen_unusable_device, engineName(using))
            else -> getString(R.string.ocr_chosen_unusable_service, engineName(using))
        }
    }

    private fun choose(engine: OcrEngine, vocr: Boolean = false) {
        val settings = OcrSettings.read(this)
        val reader = when {
            engine != OcrEngine.DEVICE -> settings.reader
            vocr -> OcrSettings.VOCR
            else -> OcrSettings.MEIKIOCR
        }
        if (settings.engine == engine.id && settings.reader == reader) return
        OcrSettings.write(this, settings.copy(engine = engine.id, reader = reader))
        show()
    }

    private fun megabytes(bytes: Long): String = OcrModels.megabytes(bytes)

    /** The strip under the tabs while meikiocr downloads, and what the download came to once it ends. */
    private fun showStrip() {
        if (isDestroyed) return
        val now = OcrDownload.status
        when {
            now.running -> {
                strip.visibility = View.VISIBLE
                strip.head.text = getString(if (now.vocr) R.string.ocr_downloading_vocr else R.string.ocr_downloading)
                strip.name.visibility = View.VISIBLE
                strip.name.text = getString(R.string.ocr_downloading_of, megabytes(now.done).ifEmpty { "0 MB" }, megabytes(now.total))
                strip.bar.visibility = View.VISIBLE
                strip.progress(if (now.total > 0) now.done.toDouble() / now.total else 0.0)
                strip.detail.visibility = View.GONE
                stripCancel.visibility = View.VISIBLE
                stripOk.visibility = View.GONE
            }
            now.result.isNotEmpty() -> {
                strip.visibility = View.VISIBLE
                strip.head.text = when (now.result) {
                    OcrDownload.DONE -> getString(if (now.vocr) R.string.ocr_download_done_vocr else R.string.ocr_download_done)
                    OcrDownload.CANCELLED -> getString(R.string.ocr_download_cancelled)
                    else -> getString(R.string.ocr_download_failed, OcrModels.nameOf(now.vocr), now.result)
                }
                strip.name.visibility = View.GONE
                strip.bar.visibility = View.GONE
                strip.detail.visibility = View.GONE
                stripCancel.visibility = View.GONE
                stripOk.visibility = View.VISIBLE
            }
            else -> strip.visibility = View.GONE
        }
    }

    private fun download(vocr: Boolean = false) {
        OcrDownload.start(this, vocr)
        showStrip()
        show()
    }

    private fun askRemoveModels() {
        val size = megabytes(OcrModels.size(OcrModels.files(this)))
        showDialog(MaterialAlertDialogBuilder(this)
            .setTitle(R.string.ocr_remove_models_title)
            .setMessage(getString(R.string.ocr_remove_models_message, size))
            .setPositiveButton(R.string.ocr_remove) { _, _ ->
                if (OcrDownload.status.running) return@setPositiveButton
                submit {
                    OcrModels.remove(this)
                    runOnUiThread {
                        say("")
                        show()
                        android.widget.Toast.makeText(this, R.string.ocr_removed_models, android.widget.Toast.LENGTH_SHORT).show()
                    }
                }
            }
            .setNegativeButton(android.R.string.cancel, null))
    }

    private fun askRemoveVocr() {
        showDialog(MaterialAlertDialogBuilder(this)
            .setTitle(R.string.ocr_remove_vocr_title)
            .setMessage(R.string.ocr_remove_vocr_message)
            .setPositiveButton(R.string.ocr_remove) { _, _ ->
                if (OcrDownload.status.running) return@setPositiveButton
                submit {
                    OcrModels.removeVocr(this)
                    runOnUiThread {
                        say("")
                        show()
                        android.widget.Toast.makeText(this, R.string.ocr_removed_vocr, android.widget.Toast.LENGTH_SHORT).show()
                    }
                }
            }
            .setNegativeButton(android.R.string.cancel, null))
    }

    /** The OCR service's address and token, typed; left empty, the one the paired home server names. */
    private fun typeAddress() {
        val settings = OcrSettings.read(this)
        val named = serviceNamed()
        val address = EditText(this).apply {
            hint = named.ifEmpty { "http://computer:8794" }
            setText(settings.address)
            inputType = android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_VARIATION_URI
            isSingleLine = true
        }
        val token = EditText(this).apply {
            hint = getString(R.string.ocr_service_token)
            setText(settings.token)
            inputType = android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_VARIATION_PASSWORD
            isSingleLine = true
        }
        val box = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(20f), dp(10f), dp(20f), 0)
            addView(address)
            addView(token)
        }
        showDialog(MaterialAlertDialogBuilder(this)
            .setTitle(R.string.ocr_service_title)
            .setMessage(if (named.isEmpty()) getString(R.string.ocr_service_message) else getString(R.string.ocr_service_message_named, named))
            .setView(box)
            .setPositiveButton(android.R.string.ok) { _, _ ->
                OcrSettings.write(this, OcrSettings.read(this).copy(
                    address = OcrSettings.clean(address.text.toString()), token = token.text.toString().trim()))
                show()
            }
            .setNegativeButton(android.R.string.cancel, null))
    }

    // ---- The games ----

    private fun areasSaid(game: OcrGame): String = describeAreas(game, getString(R.string.ocr_lower_third),
        { n -> resources.getQuantityString(R.plurals.ocr_areas, n, n) },
        { count, asked -> getString(R.string.ocr_areas_asked, count, asked) },
        { count -> getString(R.string.ocr_areas_all_asked, count) })

    private fun setOn(listed: Listed, on: Boolean) {
        areas.set(listed.id, listed.game.copy(on = on))
        reload()
    }

    /** One game in a sheet: its areas, OCR on or off, and what can be done to its record. */
    private fun sheet(listed: Listed) {
        val sheet = BottomSheetDialog(this)
        val column = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(20f), dp(18f), dp(20f), dp(22f))
        }
        column.addView(heading(listed.title))
        column.addView(ListParts.caps(this, listOf(if (listed.console.isNotEmpty()) consoleName(listed.console) else "", listed.id)
            .filter { it.isNotEmpty() }.joinToString(" · ")).apply { setPadding(0, dp(6f), 0, 0) })
        column.addView(spacer(12f))
        fun fact(what: String, value: String) = column.addView(LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            setPadding(0, dp(4f), 0, dp(4f))
            addView(ListParts.caps(context, what), LinearLayout.LayoutParams(dp(104f), WRAP))
            addView(body(value, 14f), LinearLayout.LayoutParams(0, WRAP, 1f))
        })
        fact(getString(R.string.furoshiki_ocr), getString(if (listed.game.on) R.string.ocr_game_on else R.string.ocr_game_off))
        fact(getString(R.string.lower_key_area), areasSaid(listed.game))
        column.addView(note(getString(R.string.ocr_draw_in_game)).apply { setPadding(0, dp(8f), 0, dp(6f)) })
        fun act(said: String, hot: Boolean = false, action: () -> Unit) {
            column.addView(ListParts.flat(this, said) {
                sheet.dismiss()
                action()
            }.apply { if (hot) setTextColor(ListParts.accent(this)) }, LinearLayout.LayoutParams(WRAP, dp(44f)))
        }
        act(getString(if (listed.game.on) R.string.ocr_turn_off else R.string.ocr_turn_on)) { setOn(listed, !listed.game.on) }
        if (listed.game.areas.isNotEmpty()) act(getString(R.string.ocr_clear_areas)) { askClear(listed) }
        act(getString(R.string.ocr_remove_game), hot = true) { askRemove(listed) }
        sheet.setContentView(android.widget.ScrollView(this).apply { addView(column) })
        showDialog(sheet)
    }

    private fun askClear(listed: Listed) {
        showDialog(MaterialAlertDialogBuilder(this)
            .setTitle(getString(R.string.ocr_clear_title, listed.title))
            .setMessage(R.string.ocr_clear_message)
            .setPositiveButton(R.string.ocr_clear) { _, _ ->
                areas.set(listed.id, listed.game.copy(areas = emptyList()))
                reload()
            }
            .setNegativeButton(android.R.string.cancel, null))
    }

    private fun askRemove(listed: Listed) {
        showDialog(MaterialAlertDialogBuilder(this)
            .setTitle(getString(R.string.ocr_remove_title, listed.title))
            .setMessage(R.string.ocr_remove_message)
            .setPositiveButton(R.string.ocr_remove) { _, _ ->
                areas.remove(listed.id)
                reload()
            }
            .setNegativeButton(android.R.string.cancel, null))
    }

    // ---- The list's lines ----

    private class Holder(view: View) : RecyclerView.ViewHolder(view)

    /** A game's row: its title, its ID and text areas in small capitals, and its switch. */
    private class GameRow(context: Context) : LinearLayout(context) {
        val title = TextView(context).apply {
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
            maxLines = 2
            ellipsize = TextUtils.TruncateAt.END
        }
        val line = ListParts.caps(context, "", 11f)
        val use = MaterialSwitch(context)

        init {
            orientation = HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = ListParts.dp(context, 64f)
            val d = { v: Float -> ListParts.dp(context, v) }
            setPadding(d(16f), d(8f), d(12f), d(8f))
            isClickable = true
            isFocusable = true
            layoutParams = RecyclerView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT)
            addView(LinearLayout(context).apply {
                orientation = VERTICAL
                addView(title)
                addView(line, LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { topMargin = d(3f) })
            }, LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
            addView(use, LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { marginStart = d(8f) })
        }
    }

    /** An engine's row: chosen or not, its name, what it does, its state, and its buttons. */
    private class EngineRow(context: Context) : LinearLayout(context) {
        val chosen = RadioButton(context).apply { isClickable = false; isFocusable = false }
        val title = TextView(context).apply { setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f) }
        val about = TextView(context).apply { setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f) }
        val line = ListParts.caps(context, "", 11f)
        val buttons = LinearLayout(context).apply { orientation = HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }

        init {
            orientation = HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = ListParts.dp(context, 72f)
            val d = { v: Float -> ListParts.dp(context, v) }
            setPadding(d(8f), d(10f), d(8f), d(10f))
            isClickable = true
            isFocusable = true
            layoutParams = RecyclerView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT)
            addView(chosen, LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { marginEnd = d(4f) })
            addView(LinearLayout(context).apply {
                orientation = VERTICAL
                addView(title)
                addView(about)
                addView(line, LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { topMargin = d(3f) })
            }, LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
            addView(buttons)
        }
    }

    private val rows = object : RecyclerView.Adapter<Holder>() {
        override fun getItemCount() = items.size
        override fun getItemViewType(position: Int) = when (items[position]) {
            is Item.Head -> 0
            is Item.Row -> 1
            is Item.Engine -> 2
            is Item.Note -> 3
        }

        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): Holder {
            // A line made while the list scrolls gets the page's look at the next layout pass.
            recycler.post { content.requestLayout() }
            return Holder(when (viewType) {
                0 -> ListParts.Heading(this@OcrActivity)
                1 -> GameRow(this@OcrActivity)
                2 -> EngineRow(this@OcrActivity)
                else -> body("", 14f).apply {
                    setPadding(dp(16f), dp(12f), dp(16f), dp(12f))
                    layoutParams = RecyclerView.LayoutParams(MATCH, WRAP)
                }
            })
        }

        override fun onBindViewHolder(holder: Holder, position: Int) {
            when (val item = items[position]) {
                is Item.Head -> bindHead(holder.itemView as ListParts.Heading, item)
                is Item.Row -> bindRow(holder.itemView as GameRow, item.game)
                is Item.Engine -> if (item.vocr) bindVocr(holder.itemView as EngineRow) else bindEngine(holder.itemView as EngineRow, item.engine)
                is Item.Note -> (holder.itemView as TextView).apply {
                    text = item.text
                    setTextColor(if (item.hot) ListParts.accent(this) else ListParts.muted(this))
                }
            }
        }
    }

    private fun bindHead(head: ListParts.Heading, item: Item.Head) {
        head.open(item.key !in foldedNow())
        head.name.text = consoleName(item.key)
        head.contentDescription = consoleName(item.key)
        head.count.text = getString(R.string.ocr_section_on, item.games.count { it.game.on }, item.games.size)
        head.setOnClickListener {
            if (!foldedNow().remove(item.key)) foldedNow().add(item.key)
            show()
        }
    }

    private fun bindRow(row: GameRow, listed: Listed) {
        row.title.text = listed.title
        row.title.setTextColor(if (listed.game.on) ListParts.ink(row) else ListParts.muted(row))
        row.line.text = listOf(listed.id.takeIf { it != listed.title }.orEmpty(), areasSaid(listed.game))
            .filter { it.isNotEmpty() }.joinToString(" · ")
        row.use.setOnCheckedChangeListener(null)
        row.use.isChecked = listed.game.on
        row.use.contentDescription = getString(R.string.ocr_switch_for, listed.title)
        row.use.setOnCheckedChangeListener { _, on -> setOn(listed, on) }
        row.setOnClickListener { sheet(listed) }
    }

    private fun bindEngine(row: EngineRow, engine: OcrEngine) {
        val settings = OcrSettings.read(this)
        val known = serviceKnown(settings)
        row.chosen.isChecked = OcrSettings.wanted(settings.engine, OcrSettings.dev, known) == engine &&
            !(engine == OcrEngine.DEVICE && OcrModels.chosenReader(this, settings.reader) == OcrSettings.VOCR)
        row.title.text = engineName(engine)
        row.title.setTextColor(ListParts.ink(row))
        row.about.setTextColor(ListParts.muted(row))
        row.about.text = getString(when (engine) {
            OcrEngine.DEVICE -> R.string.ocr_engine_device_about
            OcrEngine.LENS -> R.string.ocr_engine_lens_about
            OcrEngine.SERVICE -> R.string.ocr_engine_service_about
        })
        row.buttons.removeAllViews()
        fun button(said: String, hot: Boolean, action: () -> Unit) = row.buttons.addView(
            ListParts.flat(this, said, action).apply { if (hot) setTextColor(ListParts.accent(this)) },
            LinearLayout.LayoutParams(WRAP, dp(48f)))
        row.line.visibility = View.VISIBLE
        when (engine) {
            OcrEngine.DEVICE -> {
                val size = megabytes(OcrModels.size(OcrModels.files(this)))
                val state = OcrModels.state(this)
                val running = OcrDownload.status.running
                row.line.text = when {
                    state == OcrModels.State.BUILT_IN -> getString(R.string.ocr_built_in)
                    state == OcrModels.State.DOWNLOADED -> listOf(getString(R.string.ocr_downloaded), size).filter { it.isNotEmpty() }.joinToString(" · ")
                    running && !OcrDownload.status.vocr -> getString(R.string.ocr_downloading)
                    else -> listOf(getString(R.string.ocr_not_downloaded), size).filter { it.isNotEmpty() }.joinToString(" · ")
                }
                when {
                    state == OcrModels.State.NOT_DOWNLOADED && !running && OcrModels.files(this).isNotEmpty() ->
                        button(getString(R.string.ocr_download), hot = true) { download() }
                    state == OcrModels.State.DOWNLOADED && !running -> button(getString(R.string.ocr_remove), hot = false) { askRemoveModels() }
                }
            }
            OcrEngine.LENS -> row.line.visibility = View.GONE
            OcrEngine.SERVICE -> {
                val named = serviceNamed()
                row.line.text = when {
                    settings.address.isNotEmpty() -> settings.address
                    named.isNotEmpty() -> getString(R.string.ocr_address_named, named)
                    else -> getString(R.string.ocr_address_not_set)
                }
                // The address is said as typed: small capitals would change its letters.
                row.line.isAllCaps = settings.address.isEmpty() && named.isEmpty()
                button(getString(R.string.ocr_address), hot = false) { typeAddress() }
            }
        }
        if (engine != OcrEngine.SERVICE) row.line.isAllCaps = true
        row.setOnClickListener { choose(engine) }
    }

    /** VOCR6, an engine of the device: chosen or not, what it is, its download. */
    private fun bindVocr(row: EngineRow) {
        val settings = OcrSettings.read(this)
        row.chosen.isChecked = OcrSettings.wanted(settings.engine, OcrSettings.dev, serviceKnown(settings)) == OcrEngine.DEVICE &&
            OcrModels.chosenReader(this, settings.reader) == OcrSettings.VOCR
        row.title.text = getString(R.string.ocr_engine_vocr)
        row.title.setTextColor(ListParts.ink(row))
        row.about.setTextColor(ListParts.muted(row))
        row.about.text = getString(R.string.ocr_engine_vocr_about)
        row.buttons.removeAllViews()
        fun button(said: String, hot: Boolean, action: () -> Unit) = row.buttons.addView(
            ListParts.flat(this, said, action).apply { if (hot) setTextColor(ListParts.accent(this)) },
            LinearLayout.LayoutParams(WRAP, dp(48f)))
        row.line.visibility = View.VISIBLE
        row.line.isAllCaps = true
        val here = OcrModels.vocrDownloaded(this)
        val running = OcrDownload.status.running
        val size = megabytes(OcrModels.size(OcrModels.vocrFiles(this)))
        row.line.text = when {
            running && OcrDownload.status.vocr -> getString(R.string.ocr_downloading_vocr)
            here -> listOf(getString(R.string.ocr_downloaded), size).filter { it.isNotEmpty() }.joinToString(" · ")
            else -> listOf(getString(R.string.ocr_not_downloaded), size).filter { it.isNotEmpty() }.joinToString(" · ")
        }
        when {
            running -> Unit
            !here && OcrModels.vocrFiles(this).isNotEmpty() -> button(getString(R.string.ocr_download), hot = true) { download(vocr = true) }
            here -> button(getString(R.string.ocr_remove), hot = false) { askRemoveVocr() }
        }
        row.setOnClickListener { choose(OcrEngine.DEVICE, vocr = true) }
    }

    companion object {
        const val EXTRA_TAB = "tab"
        const val GAMES = 0
        const val ENGINES = 1
        private const val MENU_SEARCH = 1
        private const val MENU_REFRESH = 2

        /**
         * Every game with a record, by its ID: its title and console from [library] (ID in upper
         * case to title and console key), else the ID as its title and the console its ID's form
         * says ([consoleOf]; "" for none). Sorted by title.
         */
        fun join(records: Map<String, OcrGame>, library: Map<String, Pair<String, String>>, consoleOf: (String) -> String): List<Listed> =
            records.map { (id, game) ->
                val upper = id.trim().uppercase()
                val known = library[upper]
                Listed(upper, known?.first?.ifEmpty { upper } ?: upper, known?.second ?: consoleOf(upper), game)
            }.sortedWith(compareBy({ it.title.lowercase() }, { it.id }))

        /**
         * A game's text areas in words: the lower third where none was drawn, else how many, and
         * how many of them are read only on request.
         */
        fun describeAreas(
            game: OcrGame,
            lowerThird: String,
            count: (Int) -> String,
            withAsked: (String, Int) -> String,
            allAsked: (String) -> String,
        ): String {
            if (game.areas.isEmpty()) return lowerThird
            val asked = game.areas.count { it.ask }
            val said = count(game.areas.size)
            return when (asked) {
                0 -> said
                game.areas.size -> allAsked(said)
                else -> withAsked(said, asked)
            }
        }
    }
}
