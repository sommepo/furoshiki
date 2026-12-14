// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.content.Intent
import android.graphics.Canvas
import android.graphics.Paint
import android.net.Uri
import android.os.Bundle
import android.provider.OpenableColumns
import android.text.TextUtils
import android.util.TypedValue
import android.view.Gravity
import android.view.Menu
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.CheckBox
import android.widget.LinearLayout
import android.widget.TextView
import androidx.activity.OnBackPressedCallback
import androidx.activity.result.contract.ActivityResultContracts
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.google.android.material.bottomsheet.BottomSheetDialog
import com.google.android.material.chip.Chip
import com.google.android.material.chip.ChipGroup
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import io.github.sommepo.furoshiki.reader.ReaderCatalog
import io.github.sommepo.furoshiki.reader.ReaderNative
import io.github.sommepo.furoshiki.reader.ReaderSession
import io.github.sommepo.furoshiki.reader.ScriptStore
import io.github.sommepo.furoshiki.reader.dict.DictionaryStore
import io.github.sommepo.furoshiki.reader.dict.NamesDictionaries
import io.github.sommepo.furoshiki.reader.ui.ListParts
import io.github.sommepo.furoshiki.reader.ui.ReaderScreen
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import org.json.JSONArray
import org.json.JSONObject

/**
 * Settings › Game scripts, laid out for a phone held upright: the games in the library first,
 * with one button that gets each of them what it lacks (script, names, box art); then every other
 * game a script list has, by console under headings that fold (folded at first, but for the
 * console the screen was opened for). Each console's published script index, custom and bundled
 * scripts and the scanned library are merged as the desktop's `home/src/scripts_panel.*` does.
 *
 * A tap opens a game's sheet; a long press marks it, and with games marked the foot offers
 * Scripts, Names, Box art and the rest under ⋮. Search and a filter (console, state) are in the
 * header. A job shows in a strip under the header, with what came of it at the end. Runs in the
 * `:game` process alongside reader settings and dictionaries.
 */
class GameScriptsActivity : ReaderScreen() {
    override val titleRes = R.string.reader_games

    private val worker = Executors.newSingleThreadExecutor()
    private val cancelled = AtomicBoolean(false)
    private lateinit var folder: ScriptStore.Folder
    private lateinit var recycler: RecyclerView
    private lateinit var status: TextView
    private lateinit var search: ListParts.Search
    private lateinit var strip: ListParts.Strip
    private lateinit var stripCancel: Button
    private lateinit var stripOk: Button
    private lateinit var foot: ListParts.Foot
    private enum class Script(val said: String) {
        NONE("No script"), NOT_INSTALLED("Not installed"), INSTALLED("Installed"), BUILT_IN("Built-in"),
        UPDATE("Update"), OWN("Custom"), TOO_NEW("Update app")
    }
    /**
     * A game's names dictionary: none published, published but not on this device yet (AVAILABLE),
     * on this device but not imported into the dictionaries (READY), or imported.
     */
    private enum class Names(val said: String) {
        NONE("No names"), AVAILABLE("Names not downloaded"), READY("Names not installed"), INSTALLED("Names installed")
    }

    /**
     * What a row says about a game: only what wants doing. A script update or a script too new for
     * this app on any game; for a game in the library also a missing script, names or box art.
     * Normal states (installed, built-in, custom, names installed, art present) say nothing.
     */
    private fun needsOf(game: Game): List<String> {
        val needs = ArrayList<String>()
        when (game.script) {
            Script.UPDATE -> needs += "Update available"
            Script.TOO_NEW -> needs += "Update Furoshiki"
            Script.NONE -> if (game.inLibrary) needs += "No script"
            Script.NOT_INSTALLED -> if (game.inLibrary) needs += "Script not installed"
            else -> {}
        }
        if (game.inLibrary) {
            if (game.names == Names.AVAILABLE || game.names == Names.READY) needs += game.names.said
            when {
                !game.cover && !game.spine -> needs += "No box art"
                !game.cover -> needs += "No cover"
                !game.spine -> needs += "No spine art"
            }
        }
        return needs
    }
    private enum class Filter(val said: String) {
        ANY("All"), LIBRARY("In library"), NOT_LIBRARY("Not in library"), NO_SCRIPT("Script missing"),
        NO_NAMES("Names missing"), NO_ART("Box art missing"), UPDATES("Updates")
    }

    private data class Game(
        val id: String,
        val title: String,
        val console: String,
        val script: Script,
        val names: Names,
        val cover: Boolean,
        val spine: Boolean,
        val inLibrary: Boolean,
        val entry: ScriptStore.Entry?,
        val path: String,
        val reads: String,
        /** All disc IDs belonging to this multi-disc game, merged into a single row. */
        val ids: List<String> = listOf(id),
        val english: String = "",
    )

    private val lists = HashMap<String, List<ScriptStore.Entry>>()
    private var games: List<Game> = emptyList()
    private var shown: List<Game> = emptyList()
    private val marked = LinkedHashSet<String>()
    private var console = ""
    private var filter = Filter.ANY
    private var query = ""
    private var busy = false
    /** The consoles whose sections are open (the library's is open unless folded by hand). */
    private val opened = HashSet<String>()
    private var libraryFolded = false

    /** A line of the list: a heading, the library's setup button, or a game. */
    private sealed class Item {
        data class Head(val key: String) : Item()
        object Setup : Item()
        data class Row(val game: Game) : Item()
    }
    private val items = ArrayList<Item>()

    private val pick = registerForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { uris ->
        if (uris.isNotEmpty()) installChosen(uris)
    }

    override fun onConfigurationChanged(newConfig: android.content.res.Configuration) {
        super.onConfigurationChanged(newConfig)
        // A foldable opened or shut, or a second display that came or went.
        ListParts.uprightOnPhone(this)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        ListParts.uprightOnPhone(this)
        console = intent.getStringExtra(EXTRA_CONSOLE).orEmpty()
        if (console.isNotEmpty()) opened.add(console)
        folder = ScriptStore.Folder(File(getExternalFilesDir(null), ReaderNative.PROFILE_USER_DIR))

        search = ListParts.Search(this, "Search games", { text ->
            query = text.trim()
            show()
        }) { closeSearch() }
        content.addView(search, LinearLayout.LayoutParams(MATCH, WRAP))

        strip = ListParts.Strip(this)
        stripCancel = ListParts.flat(this, "Cancel") { cancelled.set(true) }.apply { visibility = View.GONE }
        stripOk = ListParts.flat(this, "OK") { strip.visibility = View.GONE }.apply { visibility = View.GONE }
        strip.buttons.addView(stripCancel)
        strip.buttons.addView(stripOk)
        content.addView(strip, LinearLayout.LayoutParams(MATCH, WRAP))

        status = note("").apply {
            setPadding(dp(16f), dp(6f), dp(16f), dp(6f))
            visibility = View.GONE
        }
        content.addView(status, LinearLayout.LayoutParams(MATCH, WRAP))

        recycler = RecyclerView(this).apply {
            layoutManager = LinearLayoutManager(this@GameScriptsActivity)
            adapter = rows
            itemAnimator = null
            addItemDecoration(hairlines)
        }
        content.addView(recycler, LinearLayout.LayoutParams(MATCH, 0, 1f))

        foot = ListParts.Foot(this)
        content.addView(foot, LinearLayout.LayoutParams(MATCH, WRAP))

        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                when {
                    marked.isNotEmpty() -> { marked.clear(); show() }
                    search.isOpen -> closeSearch()
                    else -> finish()
                }
            }
        })
        renderChrome()
        build()
        fetchLists()
    }

    override fun onDestroy() {
        cancelled.set(true)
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

    /** The header: search, filter and the menu; with games marked, how many and an X that unmarks them. */
    private fun renderChrome() {
        val menu = toolbar.menu
        menu.clear()
        fun icon(id: Int) = getDrawable(id)!!.mutate().apply { setTint(ListParts.muted(toolbar)) }
        if (marked.isNotEmpty()) {
            toolbar.navigationIcon = icon(R.drawable.ic_reader_x_close)
            toolbar.navigationContentDescription = "Deselect all"
            toolbar.setNavigationOnClickListener { marked.clear(); show() }
            toolbar.subtitle = "${marked.size} selected"
            menu.add(Menu.NONE, MENU_ALL, Menu.NONE, "Select all").apply {
                setIcon(icon(R.drawable.ic_reader_x_select_all))
                setShowAsAction(android.view.MenuItem.SHOW_AS_ACTION_ALWAYS)
            }
        } else {
            toolbar.navigationIcon = icon(R.drawable.ic_reader_x_back)
            toolbar.setNavigationContentDescription(R.string.reader_back)
            toolbar.setNavigationOnClickListener { finish() }
            val narrowed = listOfNotNull(console.takeIf { it.isNotEmpty() }?.let { Places.shortName(it) },
                filter.takeIf { it != Filter.ANY }?.said)
            toolbar.subtitle = narrowed.joinToString(" · ").ifEmpty { null }
            menu.add(Menu.NONE, MENU_SEARCH, Menu.NONE, "Search games").apply {
                setIcon(icon(R.drawable.ic_reader_x_search))
                setShowAsAction(android.view.MenuItem.SHOW_AS_ACTION_ALWAYS)
            }
            menu.add(Menu.NONE, MENU_FILTER, Menu.NONE, "Filter").apply {
                setIcon(getDrawable(R.drawable.ic_reader_x_filter)!!.mutate().apply {
                    setTint(if (narrowed.isEmpty()) ListParts.muted(toolbar) else ListParts.accent(toolbar))
                })
                setShowAsAction(android.view.MenuItem.SHOW_AS_ACTION_ALWAYS)
            }
            menu.add(Menu.NONE, MENU_UPDATE_ALL, Menu.NONE, "Update all").isEnabled = !busy
            menu.add(Menu.NONE, MENU_FILE, Menu.NONE, "From file…").isEnabled = !busy
            menu.add(Menu.NONE, MENU_REFRESH, Menu.NONE, "Refresh").isEnabled = !busy
        }
        toolbar.setOnMenuItemClickListener { item ->
            when (item.itemId) {
                MENU_ALL -> markAll()
                MENU_SEARCH -> search.open()
                MENU_FILTER -> chooseFilter()
                MENU_UPDATE_ALL -> installAll()
                MENU_FILE -> pick.launch(arrayOf("*/*"))
                MENU_REFRESH -> fetchLists()
            }
            true
        }
    }

    private fun submit(task: () -> Unit) {
        if (!worker.isShutdown && !isDestroyed) runCatching { worker.execute(task) }
    }

    /** Every console's list, one after the other, then the rows again. */
    private fun fetchLists() {
        if (busy) return
        busy = true
        renderChrome()
        say("Loading script lists…")
        submit {
            val problems = ArrayList<String>()
            for ((key, folderName) in LISTS) {
                runCatching {
                    val address = "$ROOT/$folderName/index.json"
                    val list = ScriptStore.fetcher(address)
                    ScriptStore.installEngines(list, address, folder, ReaderNative::bundledScript)
                    ScriptStore.parseIndex(list)
                }
                    .onSuccess { lists[key] = it }
                    .onFailure {
                        // A PC engine's list that the scripts repository does not have yet: no scripts.
                        if (it is ScriptStore.NotThere && Places.isPcEngine(key)) lists.remove(key)
                        else problems.add("${Places.shortName(key)}: ${it.message ?: it.javaClass.simpleName}")
                    }
            }
            runOnUiThread {
                if (isDestroyed || isFinishing) return@runOnUiThread
                busy = false
                say(if (problems.isEmpty()) "" else {
                    val count = if (problems.size == 1) "1 script list" else "${problems.size} script lists"
                    "Couldn't load $count: " + problems.joinToString("; ")
                })
                renderChrome()
                build()
            }
        }
    }
    private fun bundledScript(id: String): ByteArray? = try {
        assets.open("${ReaderNative.PROFILE_ASSET_DIR}/$id.lua").use { it.readBytes() }
    } catch (_: Exception) {
        null
    }

    /** Reads everything again and lays the rows out. */
    private fun build() {
        submit {
            val built = runCatching { JSONObject(assets.open("front/titles.json").bufferedReader().use { it.readText() }) }.getOrDefault(JSONObject())
            val packs = NamesDictionaries.find(NamesDictionaries.folders(applicationContext, folder.dir))
            val inDictionaries = runCatching {
                DictionaryStore.get(applicationContext).database.dictionaries().flatMap { it.scope }.map { it.uppercase() }.toSet()
            }.getOrDefault(emptySet())
            val library = HashMap<String, Triple<String, String, String>>() // UPPER_ID -> (originalId, console, path)
            val libraryTitles = HashMap<String, String>()
            for (key in Places.CORES.keys) {
                val listed = runCatching { JSONArray(Places.gamesFile(this, key).readText()) }.getOrNull() ?: continue
                for (i in 0 until listed.length()) {
                    val one = listed.optJSONObject(i) ?: continue
                    val rawId = one.optString("id")
                    val upper = rawId.uppercase()
                    library[upper] = Triple(rawId, key, one.optString("path"))
                    libraryTitles[upper] = one.optString("title")
                }
            }
            fun names(id: String, listed: Boolean) = when {
                id.uppercase() in inDictionaries -> Names.INSTALLED
                NamesDictionaries.forGame(id.uppercase(), packs) != null -> Names.READY
                listed -> Names.AVAILABLE
                else -> Names.NONE
            }
            fun art(id: String, key: String): Pair<Boolean, Boolean> {
                val safe = Covers.safeId(id)
                val record = built.optJSONObject(id)
                val cover = !record?.optString("cover").isNullOrEmpty() ||
                    TYPES.any { File(Places.console(this, key, "covers"), "$safe.$it").isFile } ||
                    library[id.uppercase()]?.third?.takeIf { it.isNotEmpty() }?.let { Covers.of(this, key, id, File(it)) } != null
                val spine = !record?.optString("spine").isNullOrEmpty() || Covers.spineOf(this, key, id) != null
                return cover to spine
            }
            val byId = LinkedHashMap<String, Game>()
            for ((key, entries) in lists) {
                for (entry in entries) {
                    val upper = entry.id.uppercase()
                    val user = folder.script(entry.id)
                    val bundled = bundledScript(entry.id)
                    val script = when (ScriptStore.stateOf(entry, user, bundled, folder.recorded(entry.id))) {
                        ScriptStore.State.NOT_INSTALLED -> Script.NOT_INSTALLED
                        ScriptStore.State.INSTALLED -> if (user != null) Script.INSTALLED else Script.BUILT_IN
                        ScriptStore.State.UPDATE -> Script.UPDATE
                        ScriptStore.State.OWN -> Script.OWN
                        ScriptStore.State.TOO_NEW -> Script.TOO_NEW
                    }
                    val (cover, spine) = art(entry.id, key)
                    byId[upper] = Game(entry.id, entry.title, key, script, names(entry.id, entry.names != null), cover, spine,
                        upper in library, entry, library[upper]?.third.orEmpty(), entry.reads)
                }
            }
            for (game in ReaderCatalog.games(applicationContext)) {
                val upper = game.titleId.uppercase()
                if (upper in byId) continue
                val key = library[upper]?.second ?: game.console.ifEmpty { consoleOfId(game.titleId) }
                val (cover, spine) = art(game.titleId, key)
                byId[upper] = Game(game.titleId, game.title, key, if (game.own) Script.OWN else Script.BUILT_IN,
                    names(game.titleId, false), cover, spine, upper in library, null, library[upper]?.third.orEmpty(), game.reads)
            }
            for ((upper, where) in library) {
                if (upper in byId) continue
                val (rawId, key, path) = where
                val (cover, spine) = art(rawId, key)
                byId[upper] = Game(rawId, libraryTitles[upper].orEmpty().ifEmpty { rawId }, key, Script.NONE, names(rawId, false),
                    cover, spine, true, null, path, "")
            }
            val order = Places.CORES.keys.toList()
            val each = byId.values.map { it.copy(english = built.optJSONObject(it.id)?.optString("english").orEmpty()) }
            val merged = mergeDiscs(each)
            val sorted = merged.sortedWith(compareBy<Game>({ order.indexOf(it.console).let { at -> if (at < 0) 99 else at } }, { it.title.lowercase() }))
            runOnUiThread {
                if (isDestroyed || isFinishing) return@runOnUiThread
                discGames = each.associateBy { it.id }
                games = sorted
                marked.retainAll(games.map { it.id }.toSet())
                show()
            }
        }
    }

    /**
     * A game of several discs as one row: the same title on the same console once "(Disc 2)" or
     * "ディスク2" is set aside. The row's state is what wants doing first; its art the library disc's,
     * else the first disc's that has some.
     */
    private fun mergeDiscs(games: List<Game>): List<Game> {
        val rank = listOf(Script.UPDATE, Script.NOT_INSTALLED, Script.OWN, Script.INSTALLED, Script.BUILT_IN, Script.TOO_NEW, Script.NONE)
        val namesRank = listOf(Names.AVAILABLE, Names.READY, Names.INSTALLED, Names.NONE)
        return games.groupBy {
            val base = it.title.replace(DISC_END, "").trim().ifEmpty { it.id }
            it.console + "|" + base.lowercase()
        }.values.map { discs ->
            if (discs.size == 1) return@map discs[0]
            val sorted = discs.sortedBy { it.id }
            val face = sorted.firstOrNull { it.inLibrary } ?: sorted.firstOrNull { it.cover } ?: sorted[0]
            face.copy(
                title = face.title.replace(DISC_END, "").trim().ifEmpty { face.title },
                script = discs.minByOrNull { rank.indexOf(it.script) }!!.script,
                names = discs.minByOrNull { namesRank.indexOf(it.names) }!!.names,
                cover = face.cover,
                spine = face.spine,
                inLibrary = discs.any { it.inLibrary },
                ids = sorted.map { it.id },
            )
        }
    }

    private fun passes(game: Game): Boolean {
        val wanted = query.split(' ').filter { it.isNotEmpty() }
        return (console.isEmpty() || game.console == console) &&
            when (filter) {
                Filter.ANY -> true
                Filter.LIBRARY -> game.inLibrary
                Filter.NOT_LIBRARY -> !game.inLibrary
                Filter.NO_SCRIPT -> game.script == Script.NONE || game.script == Script.NOT_INSTALLED || game.script == Script.TOO_NEW
                Filter.NO_NAMES -> game.names == Names.AVAILABLE || game.names == Names.READY
                Filter.NO_ART -> !game.cover || !game.spine
                Filter.UPDATES -> game.script == Script.UPDATE
            } &&
            wanted.all { word -> listOf(game.title, game.english, game.reads, game.script.said, *game.ids.toTypedArray()).any { it.contains(word, ignoreCase = true) } }
    }

    /** The games in the library that want something done. */
    private fun needingSetup() = games.filter { it.inLibrary && needsOf(it).isNotEmpty() }

    /** The lines again: the library's games, then each console's, as the filters and folds let them through. */
    private fun show() {
        val narrowed = query.isNotEmpty() || filter != Filter.ANY
        shown = games.filter { passes(it) }
        items.clear()
        val library = shown.filter { it.inLibrary }
        if (library.isNotEmpty()) {
            items += Item.Head(LIBRARY)
            if (narrowed || !libraryFolded) {
                if (needingSetup().isNotEmpty() && !narrowed) items += Item.Setup
                library.forEach { items += Item.Row(it) }
            }
        }
        for (key in shown.map { it.console }.distinct()) {
            val others = shown.filter { !it.inLibrary && it.console == key }
            if (others.isEmpty()) continue
            items += Item.Head(key)
            if (narrowed || key in opened) others.forEach { items += Item.Row(it) }
        }
        rows.notifyDataSetChanged()
        renderChrome()
        renderFoot()
        if (games.isNotEmpty() && shown.isEmpty()) say("No matching games") else if (status.text == "No matching games") say("")
    }

    private fun renderFoot() {
        if (marked.isEmpty()) return foot.hide()
        foot.show(null, listOf(
            Triple("Scripts", false) { install(markedIds()) },
            Triple("Names", false) { names(markedIds()) },
            Triple("Box art", false) { art(markedIds()) },
        )) {
            val said = listOf("Remove scripts…", "Select all")
            showDialog(MaterialAlertDialogBuilder(this).setItems(said.toTypedArray()) { _, at ->
                if (at == 0) remove(markedIds()) else markAll()
            })
        }
    }

    private fun markedIds() = games.filter { it.id in marked }.map { it.id }

    private class Holder(view: View) : RecyclerView.ViewHolder(view)

    /** A game's row: its mark while marking, its title, how it reads, and its ID and what it wants. */
    private class GameRow(context: Context) : LinearLayout(context) {
        val check = CheckBox(context).apply { isClickable = false; isFocusable = false }
        val title = TextView(context).apply {
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
            maxLines = 2
            ellipsize = TextUtils.TruncateAt.END
        }
        val reads = TextView(context).apply {
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
            maxLines = 1
            ellipsize = TextUtils.TruncateAt.END
        }
        val line = ListParts.caps(context, "", 11f)

        init {
            orientation = HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = ListParts.dp(context, 64f)
            val d = { v: Float -> ListParts.dp(context, v) }
            setPadding(d(16f), d(8f), d(16f), d(8f))
            isClickable = true
            isFocusable = true
            layoutParams = RecyclerView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT)
            addView(check, LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { marginEnd = d(8f) })
            addView(LinearLayout(context).apply {
                orientation = VERTICAL
                addView(title)
                addView(reads)
                addView(line, LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { topMargin = d(3f) })
            }, LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        }
    }

    private val rows = object : RecyclerView.Adapter<Holder>() {
        override fun getItemCount() = items.size
        override fun getItemViewType(position: Int) = when (items[position]) {
            is Item.Head -> 0
            Item.Setup -> 1
            is Item.Row -> 2
        }

        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): Holder = made(when (viewType) {
            0 -> ListParts.Heading(this@GameScriptsActivity)
            1 -> LinearLayout(this@GameScriptsActivity).apply {
                setPadding(dp(16f), dp(4f), dp(16f), dp(10f))
                layoutParams = RecyclerView.LayoutParams(MATCH, WRAP)
                addView(Button(context).apply { isAllCaps = true }, LinearLayout.LayoutParams(MATCH, WRAP))
            }
            else -> GameRow(this@GameScriptsActivity)
        })

        /**
         * A line made while the list scrolls gets the page's look at the next layout pass, which a
         * scroll alone does not start: one is asked for.
         */
        private fun made(view: View): Holder {
            recycler.post { content.requestLayout() }
            return Holder(view)
        }

        override fun onBindViewHolder(holder: Holder, position: Int) {
            when (val item = items[position]) {
                is Item.Head -> bindHead(holder.itemView as ListParts.Heading, item.key)
                Item.Setup -> ((holder.itemView as LinearLayout).getChildAt(0) as Button).apply {
                    val n = needingSetup().size
                    text = if (n == 1) "Set up 1 game" else "Set up $n games"
                    isEnabled = !busy
                    setOnClickListener { setUp() }
                }
                is Item.Row -> bindRow(holder.itemView as GameRow, item.game)
            }
        }
    }

    private fun bindHead(head: ListParts.Heading, key: String) {
        val narrowed = query.isNotEmpty() || filter != Filter.ANY
        val library = key == LIBRARY
        val its = shown.filter { if (library) it.inLibrary else !it.inLibrary && it.console == key }
        val open = narrowed || if (library) !libraryFolded else key in opened
        head.open(open)
        head.name.text = when {
            library -> "Your games"
            key.isEmpty() -> "Other"
            else -> Places.shortName(key)
        }
        head.contentDescription = "Expand or collapse ${head.name.text}"
        val updates = its.count { it.script == Script.UPDATE }
        val wanting = if (library) its.count { needsOf(it).isNotEmpty() } else 0
        // What wants doing, else how many: the heading's name keeps its room on a phone.
        head.count.text = listOfNotNull(
            wanting.takeIf { it > 0 }?.let { "$it to set up" },
            updates.takeIf { it > 0 }?.let { if (it == 1) "1 update" else "$it updates" },
        ).joinToString(" · ").ifEmpty { if (its.size == 1) "1 game" else "${its.size} games" }
        head.count.setTextColor(if (updates > 0 || wanting > 0) ListParts.accent(head) else ListParts.muted(head))
        // While marking: Mark all for the section.
        head.action.visibility = if (marked.isNotEmpty() && open) View.VISIBLE else View.GONE
        head.action.text = "Select all"
        head.action.setOnClickListener {
            val ids = its.map { it.id }
            if (ids.all { it in marked }) marked.removeAll(ids.toSet()) else marked.addAll(ids)
            show()
        }
        head.setOnClickListener {
            if (narrowed) return@setOnClickListener
            if (library) libraryFolded = !libraryFolded else if (!opened.remove(key)) opened.add(key)
            show()
        }
    }

    private fun bindRow(row: GameRow, game: Game) {
        row.check.visibility = if (marked.isNotEmpty()) View.VISIBLE else View.GONE
        row.check.isChecked = game.id in marked
        row.title.text = game.title
        row.title.setTextColor(if (game.script == Script.NONE || game.script == Script.NOT_INSTALLED) ListParts.muted(row) else ListParts.ink(row))
        row.reads.text = game.reads
        row.reads.setTextColor(ListParts.muted(row))
        row.reads.visibility = if (game.reads.isNotEmpty()) View.VISIBLE else View.GONE
        val needs = needsOf(game)
        row.line.text = listOf(
            if (game.inLibrary) Places.shortName(game.console) else "",
            if (game.ids.size > 1) "${game.id} +${game.ids.size - 1}" else game.id,
            *needs.toTypedArray(),
        ).filter { it.isNotEmpty() }.joinToString(" · ")
        row.line.setTextColor(if (needs.isNotEmpty()) ListParts.accent(row) else ListParts.muted(row))
        row.setBackgroundColor(if (game.id in marked) ListParts.raised(row) else 0)
        row.setOnClickListener { if (marked.isNotEmpty()) toggle(game.id) else sheet(game) }
        row.setOnLongClickListener { toggle(game.id); true }
    }

    /** One game: what it is, what it has, and what can be done to it. */
    private fun sheet(game: Game) {
        val sheet = BottomSheetDialog(this)
        val column = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(20f), dp(18f), dp(20f), dp(22f))
        }
        column.addView(heading(game.title))
        if (game.reads.isNotEmpty()) column.addView(note(game.reads))
        if (game.english.isNotEmpty() && game.english != game.title) column.addView(note(game.english))
        column.addView(ListParts.caps(this, listOf(Places.shortName(game.console), game.ids.joinToString(" · ")).joinToString(" · ")).apply {
            setPadding(0, dp(6f), 0, 0)
        })
        column.addView(spacer(12f))
        val has = listOf(
            "Script" to game.script.said,
            "Names" to game.names.said,
            "Box art" to when {
                game.cover && game.spine -> "Cover and spine"
                game.cover -> "Cover, no spine"
                game.spine -> "Spine, no cover"
                else -> "None"
            },
        )
        val needs = needsOf(game)
        for ((what, state) in has) column.addView(LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            setPadding(0, dp(4f), 0, dp(4f))
            addView(ListParts.caps(context, what), LinearLayout.LayoutParams(dp(96f), WRAP))
            addView(body(state, 14f).apply {
                if (needs.any { it.contains(state, ignoreCase = true) || state.contains(it, ignoreCase = true) }) setTextColor(ListParts.accent(this))
            }, LinearLayout.LayoutParams(0, WRAP, 1f))
        })
        column.addView(spacer(10f))
        val ids = listOf(game.id)
        fun act(said: String, enabled: Boolean, hot: Boolean = false, action: () -> Unit) {
            if (!enabled) return
            column.addView(ListParts.flat(this, said) {
                sheet.dismiss()
                action()
            }.apply { if (hot) setTextColor(ListParts.accent(this)) }, LinearLayout.LayoutParams(WRAP, dp(44f)))
        }
        act(if (game.script == Script.UPDATE) "Update script" else "Install script",
            game.entry != null && game.script in listOf(Script.NOT_INSTALLED, Script.UPDATE)) { install(ids) }
        act("Install names", game.names == Names.AVAILABLE || game.names == Names.READY) { names(ids) }
        act("Find box art", !game.cover || !game.spine) { art(ids) }
        act(if (game.id in marked) "Deselect" else "Select", true) { toggle(game.id) }
        act("Remove script…", game.script in listOf(Script.INSTALLED, Script.OWN, Script.UPDATE), hot = true) { remove(ids) }
        sheet.setContentView(android.widget.ScrollView(this).apply { addView(column) })
        showDialog(sheet)
    }

    /** Console and state: which games are listed. */
    private fun chooseFilter() {
        val sheet = BottomSheetDialog(this)
        val column = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(20f), dp(18f), dp(20f), dp(22f))
        }
        fun group(label: String, names: List<String>, chosen: Int, pick: (Int) -> Unit) {
            column.addView(ListParts.caps(this, label).apply { setPadding(0, dp(10f), 0, dp(4f)) })
            val chips = ChipGroup(this).apply { isSingleSelection = true; isSelectionRequired = true }
            names.forEachIndexed { at, name ->
                chips.addView(Chip(this).apply {
                    text = name
                    isCheckable = true
                    isChecked = at == chosen
                    setOnClickListener { pick(at); show() }
                })
            }
            column.addView(chips)
        }
        val keys = listOf("") + Places.CORES.keys.filter { key -> games.any { it.console == key } || key == console }
        group("Console", keys.map { if (it.isEmpty()) "All" else Places.shortName(it) }, keys.indexOf(console)) { console = keys[it] }
        val filters = Filter.values().toList()
        group("Show", filters.map { it.said }, filters.indexOf(filter)) { filter = filters[it] }
        sheet.setContentView(android.widget.ScrollView(this).apply { addView(column) })
        showDialog(sheet)
    }

    private fun toggle(id: String) {
        if (!marked.remove(id)) marked.add(id)
        show()
    }

    /** Every game the list shows, or none if all of them are marked already. */
    private fun markAll() {
        val listed = items.filterIsInstance<Item.Row>().map { it.game.id }.ifEmpty { shown.map { it.id } }
        if (listed.all { it in marked }) marked.removeAll(listed.toSet()) else marked.addAll(listed)
        show()
    }

    /** The rows of [ids]; [discs] expands each to its discs' own rows (scripts and names are each disc's). */
    private fun gamesOf(ids: List<String>) = games.filter { it.id in ids }

    private fun discsOf(ids: List<String>): List<Game> = gamesOf(ids).flatMap { row ->
        if (row.ids.size == 1) listOf(row) else row.ids.map { id -> discGames[id] ?: row.copy(id = id) }
    }

    /** Each disc's own row, before discs were made one row. */
    private var discGames: Map<String, Game> = emptyMap()

    private fun install(ids: List<String>) {
        val wanted = discsOf(ids).filter { it.entry != null && it.script != Script.TOO_NEW }
        if (wanted.isEmpty()) {
            say("No downloadable scripts for the selected games")
            return
        }
        runWork("Installing scripts", wanted) { installOne(it) }
    }

    private fun installOne(game: Game) {
        val entry = game.entry!!
        val base = "$ROOT/${LISTS.getValue(game.console)}/index.json"
        val files = (listOf(entry.script) + entry.data).associate { it.file to ScriptStore.fetcher(ScriptStore.urlOf(it.file, base)) }.toMutableMap()
        entry.names?.let { names ->
            runCatching { ScriptStore.fetcher(ScriptStore.urlOf(names.file, base)) }.getOrNull()?.let { files[names.file] = it }
        }
        folder.install(entry, files)
    }

    /**
     * Set up: every library game that wants something gets it in one pass, each disc's script
     * and names, then the game's box art.
     */
    private fun setUp() {
        val wanted = needingSetup()
        if (wanted.isEmpty()) return
        val fetchedNames = HashSet<String>()
        var importedAny = false
        runWork(
            "Setting up",
            wanted,
            after = { if (importedAny) runCatching { DictionaryStore.get(applicationContext).database.compact() } }
        ) { game ->
            for (disc in discsOf(listOf(game.id))) {
                if (disc.entry != null && disc.script in listOf(Script.NOT_INSTALLED, Script.UPDATE)) installOne(disc)
                if (disc.names == Names.AVAILABLE || disc.names == Names.READY) {
                    if (namesOne(disc, fetchedNames)) importedAny = true
                }
            }
            if (!game.cover || !game.spine) artOne(game)
        }
    }

    private fun installAll() {
        install(games.filter { it.script == Script.UPDATE }.map { it.id }.ifEmpty {
            say("No updates")
            return
        })
    }

    private fun names(ids: List<String>) {
        val wanted = discsOf(ids).filter { it.names == Names.AVAILABLE || it.names == Names.READY }
        if (wanted.isEmpty()) {
            say("No names dictionaries to install for the selected games")
            return
        }
        val fetchedNames = HashSet<String>()
        var importedAny = false
        runWork(
            "Installing names",
            wanted,
            after = { if (importedAny) runCatching { DictionaryStore.get(applicationContext).database.compact() } }
        ) { game -> if (namesOne(game, fetchedNames)) importedAny = true }
    }

    /** A game's names dictionary downloaded (once per file) and imported; true if one was imported. */
    private fun namesOne(game: Game, fetchedNames: MutableSet<String>): Boolean {
        game.entry?.takeIf { it.names != null && folder.needsNames(it) }?.let { entry ->
            val namesFile = entry.names!!.file
            if (fetchedNames.add(namesFile)) {
                val base = "$ROOT/${LISTS.getValue(game.console)}/index.json"
                folder.installNames(entry, ScriptStore.fetcher(ScriptStore.urlOf(namesFile, base)))
            }
        }
        val packs = NamesDictionaries.find(NamesDictionaries.folders(applicationContext, folder.dir))
        return NamesDictionaries.forGame(game.id.uppercase(), packs)?.let {
            NamesDictionaries.ensure(DictionaryStore.get(applicationContext).database, it)
        } ?: false
    }

    private fun art(ids: List<String>) {
        val wanted = gamesOf(ids).filter { !it.cover || !it.spine }
        if (wanted.isEmpty()) {
            say("Selected games already have box art")
            return
        }
        var found = 0
        runWork("Finding box art", wanted, done = { "Box art found for $found of ${wanted.size}" }) { game ->
            if (artOne(game)) found++
        }
    }

    /** A game's missing cover or spine looked for; true if one was found. */
    private fun artOne(game: Game): Boolean {
        val wantCover = !game.cover
        val wantSpine = !game.spine
        val cover = Covers.fetch(this, game.console, game.id, File(game.path.ifEmpty { "/" + game.id }), game.title,
            wantCover = wantCover, wantSpine = wantSpine)
        val spine = if (wantSpine) Covers.spineOf(this, game.console, game.id) else null
        // The library's list says what was found, so that the shelf shows it without a scan.
        if (game.inLibrary) relist(game.console, game.id, cover, spine)
        return (wantCover && cover != null) || (wantSpine && spine != null)
    }

    /** A game's cover and spine written into its console's list (ScanService's file). */
    private fun relist(key: String, id: String, cover: File?, spine: File?) {
        val file = Places.gamesFile(this, key)
        val listed = runCatching { JSONArray(file.readText()) }.getOrNull() ?: return
        for (i in 0 until listed.length()) {
            val one = listed.optJSONObject(i) ?: continue
            if (one.optString("id") != id) continue
            cover?.let { one.put("cover", it.path) }
            spine?.let { one.put("spine", it.path) }
        }
        val partial = File(file.path + ".new")
        partial.writeText(listed.toString())
        if (!partial.renameTo(file)) partial.delete()
        sendBroadcast(Intent(Places.SCANNED).setPackage(packageName).putExtra(ScanService.EXTRA_LISTED, true))
    }

    private fun remove(ids: List<String>) {
        val own = discsOf(ids).filter { it.script == Script.INSTALLED || it.script == Script.OWN || it.script == Script.UPDATE }
        if (own.isEmpty()) {
            say("Only installed or custom scripts can be removed")
            return
        }
        showDialog(MaterialAlertDialogBuilder(this)
            .setMessage(if (own.size == 1) "Remove script for ${own[0].title}?" else "Remove ${own.size} scripts?")
            .setPositiveButton("Remove") { _, _ -> runWork("Removing scripts", own) { folder.remove(it.id) } }
            .setNegativeButton("Cancel", null))
    }

    private fun installChosen(uris: List<Uri>) {
        submit {
            val files = uris.mapNotNull { uri ->
                runCatching {
                    val name = contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use {
                        if (it.moveToFirst()) it.getString(0) else null
                    } ?: uri.lastPathSegment.orEmpty().substringAfterLast('/')
                    name to (contentResolver.openInputStream(uri)?.use { it.readBytes() } ?: ByteArray(0))
                }.getOrNull()
            }
            val (ids, problems) = folder.installFiles(files)
            runOnUiThread {
                if (isDestroyed || isFinishing) return@runOnUiThread
                val summary = if (ids.size == 1) "Installed 1 custom script" else "Installed ${ids.size} custom scripts"
                finishStrip(summary, problems)
                changed(ids)
            }
        }
    }

    /** One thing done to each game in turn, in the background, shown on the strip with what came of it. */
    private fun runWork(doing: String, wanted: List<Game>, done: (() -> String)? = null, after: (() -> Unit)? = null, each: (Game) -> Unit) {
        if (busy) return
        busy = true
        cancelled.set(false)
        marked.clear()
        say("")
        strip.visibility = View.VISIBLE
        strip.detail.visibility = View.GONE
        strip.bar.visibility = View.VISIBLE
        stripOk.visibility = View.GONE
        stripCancel.visibility = View.VISIBLE
        strip.progress(0.0)
        show()
        submit {
            val problems = ArrayList<String>()
            var finished = 0
            for ((i, game) in wanted.withIndex()) {
                if (cancelled.get()) break
                runOnUiThread {
                    if (isDestroyed || isFinishing) return@runOnUiThread
                    strip.head.text = "$doing · ${i + 1} of ${wanted.size}"
                    strip.name.text = game.title
                    strip.progress(i.toDouble() / wanted.size)
                }
                runCatching { each(game) }.onFailure { problems.add("${game.title}: ${it.message ?: it.javaClass.simpleName}") }
                finished++
            }
            after?.let { runCatching(it) }
            runOnUiThread {
                if (isDestroyed || isFinishing) return@runOnUiThread
                busy = false
                val summary = done?.invoke() ?: "$doing: ${finished - problems.size} of ${wanted.size} done"
                finishStrip(if (finished < wanted.size) "$summary · stopped" else summary, problems)
                changed(wanted.map { it.id })
            }
        }
    }

    /** The strip's end: what came of the job, each problem in full, and OK. */
    private fun finishStrip(summary: String, problems: List<String>) {
        strip.visibility = View.VISIBLE
        strip.head.text = summary
        strip.name.text = ""
        strip.name.visibility = View.GONE
        strip.bar.visibility = View.GONE
        strip.detail.text = problems.joinToString("\n")
        strip.detail.visibility = if (problems.isEmpty()) View.GONE else View.VISIBLE
        stripCancel.visibility = View.GONE
        stripOk.visibility = View.VISIBLE
        strip.post { strip.name.visibility = View.VISIBLE }
        renderChrome()
    }


    /** After a change: the game list's badges, the running game's script at once, the rows again. */
    private fun changed(ids: List<String>) {
        ReaderCatalog.forget()
        if (ReaderSession.isActive && ReaderSession.gameKey in ids) runCatching { ReaderNative.reloadProfile() }
        build()
    }

    companion object {
        const val EXTRA_CONSOLE = "console"
        /** The library's section, before the consoles'. */
        private const val LIBRARY = "library:"
        private const val MENU_ALL = 1
        private const val MENU_SEARCH = 2
        private const val MENU_FILTER = 3
        private const val MENU_UPDATE_ALL = 4
        private const val MENU_FILE = 5
        private const val MENU_REFRESH = 6
        private const val ROOT = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts"
        private val TYPES = listOf("png", "jpg", "jpeg")
        private val DISC_END = Regex("\\s*[(（\\[]?\\s*(?:disc|disk|ディスク)\\s*\\d+\\s*[)）\\]]?\\s*$", RegexOption.IGNORE_CASE)
        /** The scripts repository's folder of each console the app plays. */
        private val LISTS = linkedMapOf(
            "psp" to "psp", "dc" to "dreamcast", "3ds" to "3ds", "nds" to "nds", "ps1" to "ps1", "ps2" to "ps2", "psvita" to "vita",
            "system4" to "system4", "bgi" to "bgi",
        )

        /** The console a game's ID is of, where neither a list nor the library says. */
        fun consoleOfId(id: String): String {
            val i = id.uppercase()
            return when {
                Regex("^(ULJ|NPJ|UCJ|ULA)").containsMatchIn(i) -> "psp"
                i.startsWith("PCS") -> "psvita"
                Regex("^0004[0-9A-F]{12}$").matches(i) -> "3ds"
                Regex("^(SLPS-?2|SLPM-?[5-7]|SCPS-?[15-7]|SLPS-?7)").containsMatchIn(i) -> "ps2"
                Regex("^(SLPS-?[0189]|SLPM-?8|SCPS-?[14]0)").containsMatchIn(i) -> "ps1"
                Regex("^(T-?\\d|HDR-|MK-)").containsMatchIn(i) || Regex("^\\d{7}$").matches(i) -> "dc"
                Regex("^[A-Z0-9]{4}$").matches(i) -> "nds"
                else -> ""
            }
        }
    }
}