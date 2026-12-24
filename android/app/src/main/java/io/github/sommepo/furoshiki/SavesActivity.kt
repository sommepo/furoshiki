// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.content.Intent
import android.graphics.Canvas
import android.graphics.Paint
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.provider.DocumentsContract
import android.text.TextUtils
import android.text.format.DateUtils
import android.util.TypedValue
import android.view.Gravity
import android.view.Menu
import android.view.View
import android.view.ViewGroup
import android.widget.LinearLayout
import android.widget.TextView
import androidx.activity.OnBackPressedCallback
import androidx.activity.result.contract.ActivityResultContracts
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.google.android.material.bottomsheet.BottomSheetDialog
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import io.github.sommepo.furoshiki.reader.NativeLogic
import io.github.sommepo.furoshiki.reader.ui.ListParts
import io.github.sommepo.furoshiki.reader.ui.ReaderScreen
import java.io.File
import java.text.SimpleDateFormat
import java.util.Calendar
import java.util.Date
import java.util.Locale
import java.util.concurrent.Executors
import org.json.JSONArray

/**
 * Settings › Saves: every console's savestates (Save states), the games' own saves (Game saves) and,
 * on the dev line, what save sync knows of them and the conflicts to answer (Sync). Laid out as the
 * Game scripts screen: tabs under the header, the games under each console's heading that folds, a
 * tap opens a game's sheet. What is on the disk is read by shared/saves through GameNative; save
 * sync's notes come from the hosts this process started (FuroshikiApp). The desktop's page is
 * home/src/saves_panel.*. Runs in the `:game` process.
 */
class SavesActivity : ReaderScreen() {
    override val titleRes = R.string.furoshiki_saves

    private val worker = Executors.newSingleThreadExecutor()
    private lateinit var tabs: LinearLayout
    private lateinit var recycler: RecyclerView
    private lateinit var status: TextView
    private lateinit var notice: LinearLayout
    private lateinit var search: ListParts.Search

    private data class Slot(val file: String, val slot: Int, val saved: Long, val bytes: Long)

    private enum class Sync(val said: String) { NONE(""), NOT_SYNCED("Not synced"), SYNCED("Synced"), TWO("Save conflict"), ELSEWHERE("Not on this device") }

    /** One game in the tab it is on. */
    private data class Game(
        val console: String,
        val game: String,
        val title: String,
        val id: String,
        val path: String,
        val slots: List<Slot> = emptyList(),
        /** For a state named after a file alone: how many library games have a file of that name, when more than one. */
        val sameName: Int = 0,
        val kind: String = "",
        val paths: List<String> = emptyList(),
        val files: Int = 0,
        val bytes: Long = 0,
        val saved: Long = 0,
        val sync: Sync = Sync.NONE,
        val syncTitle: String = "",
        val message: String = "",
        val backups: List<String> = emptyList(),
    )

    private var tab = STATES
    private var query = ""
    private var states: List<Game> = emptyList()
    private var saves: List<Game> = emptyList()
    private var synced: List<Game> = emptyList()
    private val opened = HashSet<String>()
    private val folded = HashSet<String>()

    /** The headings folded by hand among a search's results, which start open. */
    private val foldedResults = HashSet<String>()
    private var resultsOf = ""
    private var generation = -1L

    /** The consoles with saves in the app's own folder, which Android deletes with the app. */
    private var inApp: List<String> = emptyList()

    private sealed class Item {
        data class Head(val key: String, val games: List<Game>) : Item()
        data class Row(val game: Game) : Item()
    }
    private val items = ArrayList<Item>()

    private val hasSync: Boolean
        get() {
            return false
        }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        foldersFor = savedInstanceState?.getString(STATE_FOLDERS_FOR)
        tab = intent.getIntExtra(EXTRA_TAB, STATES).let { if (it == SYNC && !hasSync) GAME_SAVES else it }

        search = ListParts.Search(this, "Search games", { text ->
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

        status = note("").apply {
            setPadding(dp(16f), dp(6f), dp(16f), dp(6f))
            visibility = View.GONE
        }
        content.addView(status, LinearLayout.LayoutParams(MATCH, WRAP))

        notice = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(16f), dp(10f), dp(16f), dp(4f))
            visibility = View.GONE
        }
        content.addView(notice, LinearLayout.LayoutParams(MATCH, WRAP))

        recycler = RecyclerView(this).apply {
            layoutManager = LinearLayoutManager(this@SavesActivity)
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
        SaveFolders.cutOffSaid(filesDir)?.let { tell(it) }
        followCopy()
        reload()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        // The folder picker's answer may come to a screen that Android made again.
        outState.putString(STATE_FOLDERS_FOR, foldersFor)
    }

    override fun onResume() {
        super.onResume()
        if (hasSync) recycler.postDelayed(watch, WATCH_MS)
        openLower()
    }

    override fun onPause() {
        recycler.removeCallbacks(watch)
        closeLower()
        super.onPause()
    }

    override fun onDestroy() {
        recycler.removeCallbacks(copyWatch)
        worker.shutdown()
        super.onDestroy()
    }

    /** Save sync answers in the background: the rows are read again when it says something changed. */
    private val watch = object : Runnable {
        override fun run() {
            recycler.postDelayed(this, WATCH_MS)
        }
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
        menu.add(Menu.NONE, MENU_SEARCH, Menu.NONE, "Search games").apply {
            setIcon(icon(R.drawable.ic_reader_x_search))
            setShowAsAction(android.view.MenuItem.SHOW_AS_ACTION_ALWAYS)
        }
        if (tab == SYNC) {
            menu.add(Menu.NONE, MENU_SYNC_NOW, Menu.NONE, "Sync now")
            menu.add(Menu.NONE, MENU_SERVICE, Menu.NONE, "Sync settings…")
        }
        if (tab == GAME_SAVES) menu.add(Menu.NONE, MENU_FOLDERS, Menu.NONE, "Save folders…")
        menu.add(Menu.NONE, MENU_REFRESH, Menu.NONE, "Refresh")
        toolbar.setOnMenuItemClickListener { item ->
            when (item.itemId) {
                MENU_SEARCH -> search.open()
                MENU_FOLDERS -> chooseConsoleFolder()
                MENU_REFRESH -> reload()
            }
            true
        }
        renderTabs()
    }

    /** The tabs: words in small capitals, the one shown in ink over an accent line. */
    private fun renderTabs() {
        tabs.removeAllViews()
        val two = synced.count { it.sync == Sync.TWO }
        val names = buildList {
            add(STATES to "Save states")
            add(GAME_SAVES to "Game saves")
            if (hasSync) add(SYNC to if (two > 0) "Sync · $two" else "Sync")
        }
        for ((which, said) in names) {
            val on = which == tab
            tabs.addView(ListParts.caps(this, said, 12f).apply {
                gravity = Gravity.CENTER
                setPadding(dp(12f), dp(14f), dp(12f), dp(12f))
                setTextColor(if (on) ListParts.ink(this) else if (which == SYNC && two > 0) ListParts.accent(this) else ListParts.muted(this))
                if (on) background = android.graphics.drawable.LayerDrawable(arrayOf(
                    android.graphics.drawable.ColorDrawable(ListParts.accent(this)))).apply {
                    setLayerInset(0, 0, dp(44f), 0, 0)
                }
                isClickable = true
                isFocusable = true
                setOnClickListener {
                    if (tab != which) {
                        tab = which
                        chosen = null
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

    /** Reads every console's folders and save sync's notes again, then the rows. */
    private fun reload() {
        submit {
            val library = HashMap<String, Triple<String, String, String>>() // console|UPPER name -> (title, id, path)
            val sameFile = HashMap<String, HashSet<String>>() // console|UPPER file name -> the games' paths
            for (key in Places.CORES.keys) {
                val listed = runCatching { JSONArray(Places.gamesFile(this, key).readText()) }.getOrNull() ?: continue
                for (i in 0 until listed.length()) {
                    val one = listed.optJSONObject(i) ?: continue
                    val id = one.optString("id")
                    val path = one.optString("path")
                    val said = Triple(one.optString("title").ifEmpty { id }, id, path)
                    if (id.isNotEmpty()) library["$key|${id.uppercase()}"] = said
                    if (path.isNotEmpty()) {
                        val file = "$key|${File(path).name.uppercase()}"
                        library[file] = said
                        sameFile.getOrPut(file) { HashSet() } += path
                    }
                }
            }
            fun of(key: String, name: String) = library["$key|${name.uppercase()}"]
            // A state's game: the one whose ID the state names; else the one whose serial or file
            // its name is. A file's name alone says which game only when one game of the console
            // has a file of that name: with several, the state is listed without a game.
            fun ofState(key: String, name: String, id: String): Triple<String, String, String>? {
                if (id.isNotEmpty()) library["$key|${id.uppercase()}"]?.let { return it }
                if ((sameFile["$key|${name.uppercase()}"]?.size ?: 0) > 1) return null
                return of(key, name)
            }
            val readStates = ArrayList<Game>()
            val readSaves = ArrayList<Game>()
            for (key in Places.CORES.keys) {
                val found = runCatching { JSONArray(String(GameNative.listStates(Places.console(this, key, "states")), Charsets.UTF_8)) }.getOrNull()
                // A row a game: its file's name with the ID the state names and a PS2 disc's
                // checksum, so that two games of one file name, or two revisions, are never one row.
                val byGame = LinkedHashMap<Triple<String, String, String>, MutableList<Slot>>()
                for (i in 0 until (found?.length() ?: 0)) {
                    val one = found!!.getJSONObject(i)
                    byGame.getOrPut(Triple(one.optString("game"), one.optString("id"), one.optString("edition"))) { ArrayList() } +=
                        Slot(one.optString("file"), one.optInt("slot"), one.optLong("saved_ms"), one.optLong("bytes"))
                }
                val revisions = byGame.keys.groupingBy { it.first }.eachCount()
                for ((named, slots) in byGame) {
                    val (name, id, edition) = named
                    val known = ofState(key, name, id)
                    val title = (known?.first ?: name) + if (edition.isNotEmpty() && (revisions[name] ?: 0) > 1) " ($edition)" else ""
                    readStates += Game(key, name, title, known?.second ?: id, known?.third.orEmpty(),
                        slots = slots.sortedByDescending { it.saved }, bytes = slots.sumOf { it.bytes }, saved = slots.maxOf { it.saved },
                        sameName = if (known == null) sameFile["$key|${name.uppercase()}"]?.size ?: 0 else 0)
                }
                val kept = runCatching { JSONArray(String(GameNative.listSaves(key, Places.savedata(this, key)), Charsets.UTF_8)) }.getOrNull()
                for (i in 0 until (kept?.length() ?: 0)) {
                    val one = kept!!.getJSONObject(i)
                    val name = one.optString("game")
                    val known = of(key, name)
                    val paths = one.optJSONArray("paths")
                    readSaves += Game(key, name, known?.first ?: name, known?.second.orEmpty(), known?.third.orEmpty(),
                        kind = one.optString("kind"), paths = (0 until (paths?.length() ?: 0)).map { paths!!.getString(it) },
                        files = one.optInt("files"), bytes = one.optLong("bytes"), saved = one.optLong("saved_ms"))
                }
            }
            var readSynced: List<Game> = emptyList()
            var readGeneration = -1L
            val repaired = Places.takePspRepair()
            runOnUiThread {
                if (isDestroyed || isFinishing) return@runOnUiThread
                repaired?.let { tell(it) }
                states = readStates.sortedByDescending { it.saved }
                saves = readSaves.sortedByDescending { it.saved }
                synced = readSynced
                generation = readGeneration
                inApp = readSaves.map { it.console }.distinct().filter { Places.chosenSaves(this, it) == null }
                renderTabs()
                show()
            }
        }
    }

    private fun passes(game: Game): Boolean {
        val wanted = query.split(' ').filter { it.isNotEmpty() }
        return wanted.all { word -> listOf(game.title, game.game, game.id, game.kind).any { it.contains(word, ignoreCase = true) } }
    }

    /** The rows again: each console's games, or on Sync each state's, under headings that fold. */
    private fun show() {
        items.clear()
        val narrowed = query.isNotEmpty()
        if (resultsOf != query) {
            resultsOf = query
            foldedResults.clear()
        }
        val listed = (if (tab == STATES) states else if (tab == GAME_SAVES) saves else synced).filter { passes(it) }
        val groups: List<Pair<String, List<Game>>> = if (tab == SYNC) {
            listOf(Sync.TWO, Sync.NOT_SYNCED, Sync.SYNCED, Sync.ELSEWHERE).map { s -> s.name to listed.filter { it.sync == s } }
        } else {
            Places.CORES.keys.map { key -> key to listed.filter { it.console == key } }
        }
        for ((key, games) in groups) {
            if (games.isEmpty()) continue
            items += Item.Head(key, games)
            if (isOpen(key)) games.forEach { items += Item.Row(it) }
        }
        rows.notifyDataSetChanged()
        showNotice()
        showLower()
        say(when {
            items.isNotEmpty() -> ""
            narrowed -> "No matching games"
            tab == STATES -> "No save states yet"
            tab == GAME_SAVES -> "No game saves yet"
            else -> syncEmpty()
        })
    }

    /** For the tests, which have no core's saves to read. */
    internal fun showInApp(consoles: List<String>) {
        inApp = consoles
        showNotice()
    }

    /** Over the game saves: which of them go when the app is uninstalled, and the way to keep them. */
    private fun showNotice() {
        notice.removeAllViews()
        notice.visibility = if (tab == GAME_SAVES && inApp.isNotEmpty() && query.isEmpty()) View.VISIBLE else View.GONE
        if (notice.visibility == View.GONE) return
        val movable = inApp.filter { Places.savesChoosable(it) }
        val which = if (movable.isEmpty()) "the ${inApp.joinToString(" and ") { Places.shortName(it) }} saves" else "saves in its default folder"
        notice.addView(note("Uninstalling Furoshiki also deletes $which."))
        if (movable.isNotEmpty()) notice.addView(ListParts.caps(this, "Keep saves in another folder…", 12f).apply {
            setTextColor(ListParts.accent(this))
            setPadding(0, dp(12f), 0, dp(12f))
            isClickable = true
            isFocusable = true
            setOnClickListener {
                // With the consoles whose core was removed: their saves are here still.
                offerOneFolder((movable + choosable().filter { Places.chosenSaves(this@SavesActivity, it) == null }).distinct())
            }
        }, LinearLayout.LayoutParams(WRAP, WRAP))
    }

    private fun syncEmpty(): String {
        return "No games synced yet"
    }

    /**
     * Which headings are open: on Sync the conflicts and the unsynced ones, folded by hand only;
     * elsewhere a console with few games, else as opened by hand. A search's results start open.
     */
    private fun isOpen(key: String): Boolean {
        val id = "$tab|$key"
        if (query.isNotEmpty()) return id !in foldedResults
        if (id in folded) return false
        if (id in opened) return true
        return if (tab == SYNC) key == Sync.TWO.name || key == Sync.NOT_SYNCED.name
        else (if (tab == STATES) states else saves).count { it.console == key } <= 4
    }

    private class Holder(view: View) : RecyclerView.ViewHolder(view)

    /** A game's row: its title, what is kept and when, and its console and ID in small capitals. */
    private class GameRow(context: Context) : LinearLayout(context) {
        val title = TextView(context).apply {
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
            maxLines = 2
            ellipsize = TextUtils.TruncateAt.END
        }
        val what = TextView(context).apply {
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
            maxLines = 1
            ellipsize = TextUtils.TruncateAt.END
        }
        val line = ListParts.caps(context, "", 11f)

        init {
            orientation = VERTICAL
            minimumHeight = ListParts.dp(context, 64f)
            val d = { v: Float -> ListParts.dp(context, v) }
            setPadding(d(16f), d(8f), d(16f), d(8f))
            isClickable = true
            isFocusable = true
            layoutParams = RecyclerView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT)
            addView(title)
            addView(what)
            addView(line, LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { topMargin = d(3f) })
        }
    }

    private val rows = object : RecyclerView.Adapter<Holder>() {
        override fun getItemCount() = items.size
        override fun getItemViewType(position: Int) = if (items[position] is Item.Head) 0 else 1
        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): Holder {
            recycler.post { content.requestLayout() }
            return Holder(if (viewType == 0) ListParts.Heading(this@SavesActivity) else GameRow(this@SavesActivity))
        }

        override fun onBindViewHolder(holder: Holder, position: Int) {
            when (val item = items[position]) {
                is Item.Head -> bindHead(holder.itemView as ListParts.Heading, item)
                is Item.Row -> bindRow(holder.itemView as GameRow, item.game)
            }
        }
    }

    private fun bindHead(head: ListParts.Heading, item: Item.Head) {
        head.open(isOpen(item.key))
        head.name.text = if (tab == SYNC) Sync.valueOf(item.key).said else Places.fullName(item.key)
        head.contentDescription = "Expand or collapse ${head.name.text}"
        head.count.text = countSaid(item.games)
        head.count.setTextColor(if (tab == SYNC && item.key == Sync.TWO.name) ListParts.accent(head) else ListParts.muted(head))
        // A heading under the cursor brings the lower screen back to every console's line.
        head.setOnFocusChangeListener { _, focused -> if (focused && lower != null && chosen != null) choose(null) }
        head.setOnClickListener {
            val id = "$tab|${item.key}"
            if (query.isNotEmpty()) {
                if (!foldedResults.remove(id)) foldedResults.add(id)
            } else if (isOpen(item.key)) { folded.add(id); opened.remove(id) } else { opened.add(id); folded.remove(id) }
            show()
        }
    }

    /** How many a heading holds, in the words of what they are: games, memory cards, memory units. */
    private fun countSaid(games: List<Game>): String {
        val n = games.size
        val kind = if (tab == GAME_SAVES) games.map { it.kind }.distinct().singleOrNull() else null
        return when (kind) {
            "Memory card" -> if (n == 1) "1 memory card" else "$n memory cards"
            "Memory unit" -> if (n == 1) "1 memory unit" else "$n memory units"
            else -> if (n == 1) "1 game" else "$n games"
        }
    }

    private fun bindRow(row: GameRow, game: Game) {
        row.title.text = game.title
        row.title.setTextColor(ListParts.ink(row))
        row.what.setTextColor(ListParts.muted(row))
        row.what.text = when (tab) {
            STATES -> listOf(slotsSaid(game.slots), whenSaid(game.saved), sizeSaid(game.bytes)).joinToString(" · ")
            GAME_SAVES -> listOf(game.kind, whenSaid(game.saved), sizeSaid(game.bytes)).joinToString(" · ")
            else -> if (game.message.isNotEmpty()) game.message
                else if (game.saved > 0) "Saved here ${whenSaid(game.saved)}" else game.sync.said
        }
        val hot = game.sync == Sync.TWO || game.sync == Sync.NOT_SYNCED
        val shownId = game.id.ifEmpty { game.game }
        row.line.text = listOf(
            if (tab == SYNC && game.console.isNotEmpty()) Places.shortName(game.console) else "",
            shownId,
            if (tab == GAME_SAVES && hot) game.sync.said else "",
        ).filter { it.isNotEmpty() }.joinToString(" · ")
        row.line.setTextColor(if (tab != STATES && hot) ListParts.accent(row) else ListParts.muted(row))
        val key = keyOf(game)
        row.isActivated = lower != null && key == chosen
        row.background = if (row.isActivated) android.graphics.drawable.ColorDrawable((ListParts.accent(row) and 0x00FFFFFF) or 0x22000000) else null
        // With the lower screen, a game is shown there first and its sheet comes on a second
        // press, so a controller reaches every action from this screen too.
        row.setOnClickListener {
            if (lower != null && key != chosen) choose(game) else sheet(game)
        }
        row.setOnFocusChangeListener { _, focused -> if (focused && lower != null && key != chosen) choose(game) }
    }

    /** One game in a sheet: what is kept of it, and what can be done. */
    private fun sheet(game: Game) {
        val sheet = BottomSheetDialog(this)
        sheet.setContentView(android.widget.ScrollView(this).apply { addView(gamePanel(game) { sheet.dismiss() }) })
        showDialog(sheet)
    }

    /**
     * What the sheet holds, as a column: the game's title, console and ID, its facts and its
     * actions. [done] is called before an action runs (the sheet closes; the lower screen stays).
     */
    private fun gamePanel(game: Game, done: () -> Unit): LinearLayout {
        val column = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(20f), dp(18f), dp(20f), dp(22f))
        }
        column.addView(heading(game.title))
        column.addView(ListParts.caps(this, listOf(if (game.console.isNotEmpty()) Places.shortName(game.console) else "",
            game.id.ifEmpty { game.game }).filter { it.isNotEmpty() }.joinToString(" · ")).apply { setPadding(0, dp(6f), 0, 0) })
        column.addView(spacer(12f))
        fun act(said: String, hot: Boolean = false, action: () -> Unit) {
            column.addView(ListParts.flat(this, said) {
                done()
                action()
            }.apply { if (hot) setTextColor(ListParts.accent(this)) }, LinearLayout.LayoutParams(WRAP, dp(44f)))
        }
        fun fact(what: String, value: String) = column.addView(LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            setPadding(0, dp(4f), 0, dp(4f))
            addView(ListParts.caps(context, what), LinearLayout.LayoutParams(dp(104f), WRAP))
            addView(body(value, 14f), LinearLayout.LayoutParams(0, WRAP, 1f))
        })
        when (tab) {
            STATES -> {
                for (slot in game.slots) {
                    val from = if (slot.slot == RESUME_SLOT) "Load resume state" else "Load slot ${slot.slot}"
                    act("$from · ${whenSaid(slot.saved)}") { play(game, slot.slot) }
                }
                column.addView(spacer(6f))
                if (game.slots.size == 1) act("Delete this state…", hot = true) { delete(game, game.slots) }
                else act("Delete a state…", hot = true) { chooseDelete(game) }
            }
            else -> {
                if (game.message.isNotEmpty()) column.addView(body(game.message, 14f))
                if (game.kind.isNotEmpty()) fact(game.kind, "${game.files} ${if (game.files == 1) "file" else "files"}, ${sizeSaid(game.bytes)}")
                if (game.saved > 0) fact("Saved", whenSaid(game.saved))
                if (game.sync != Sync.NONE) fact("Sync", game.sync.said)
                if (game.backups.isNotEmpty()) fact("Backups", if (game.backups.size == 1) "1 (${backupSaid(game.backups[0])})"
                    else "${game.backups.size} (latest ${backupSaid(game.backups[0])})")
                column.addView(spacer(10f))
            }
        }
        return column
    }

    /** Starts the game and loads the state once it runs (GameActivity.EXTRA_STATE). */
    private fun play(game: Game, slot: Int) {
        if (game.path.isEmpty()) {
            say(if (game.sameName > 1) "Couldn't start ${game.title}: ${game.sameName} games in the library have a file of that name"
                else "Couldn't start ${game.title}: it is not in the library")
            return
        }
        if (SaveFolders.copying) return
        if (HomeScreen.playing(this) != null) {
            say("Quit the game that is running first")
            return
        }
        startActivity(HomeScreen.apart(this, Intent(this, GameActivity::class.java)
            .putExtra(GameActivity.EXTRA_PATH, game.path)
            .putExtra(GameActivity.EXTRA_CONSOLE, game.console)
            .putExtra(GameActivity.EXTRA_GAME, game.id)
            .putExtra(GameActivity.EXTRA_STATE, slot)
            .putExtra(GameActivity.EXTRA_STATE_SAVED, game.slots.firstOrNull { it.slot == slot }?.saved ?: 0L)))
        finish()
    }

    private fun chooseDelete(game: Game) {
        val said = game.slots.map { (if (it.slot == RESUME_SLOT) "Resume" else "Slot ${it.slot}") + " · " + whenSaid(it.saved) } + "All states of this game"
        showDialog(MaterialAlertDialogBuilder(this).setTitle("Delete a state").setItems(said.toTypedArray()) { _, at ->
            delete(game, if (at < game.slots.size) listOf(game.slots[at]) else game.slots)
        })
    }

    private fun delete(game: Game, slots: List<Slot>) {
        val what = if (slots.size == 1) {
            val s = slots[0]
            if (s.slot == RESUME_SLOT) "the resume state of ${game.title}" else "the state in slot ${s.slot} of ${game.title}"
        } else "all ${slots.size} states of ${game.title}"
        showDialog(MaterialAlertDialogBuilder(this).setTitle("Delete $what?")
            .setPositiveButton("Delete") { _, _ ->
                // A state counts as gone when its file was removed or is no longer there.
                val left = slots.filter { !File(it.file).delete() && File(it.file).exists() }
                val gone = slots.size - left.size
                // The resume state's note goes with it: the shelf would mark the game still, and
                // its next start would wait for a state that is not there. Not when the state
                // could not be removed: the note still describes it.
                if (slots.any { it.slot == RESUME_SLOT } && left.none { it.slot == RESUME_SLOT } &&
                    (game.id.isNotEmpty() || game.path.isNotEmpty())) {
                    ResumeNotes.file(this, game.console, game.id, game.path).delete()
                }
                say(when {
                    left.isEmpty() -> if (gone == 1) "Deleted 1 state" else "Deleted $gone states"
                    gone == 0 -> if (left.size == 1) "Couldn't delete the state" else "Couldn't delete ${left.size} states"
                    else -> "Deleted $gone, couldn't delete ${left.size}"
                })
                reload()
            }
            .setNegativeButton(android.R.string.cancel, null))
    }


    /** The consoles whose cores this app has, each with the folder its games' saves are in. */
    private fun chooseConsoleFolder() {
        val keys = choosable()
        val said = keys.map { key ->
            val chosen = Places.chosenSaves(this, key)
            "${Places.fullName(key)}\n" + if (chosen != null) Bios.shown(chosen) else "Default folder"
        }
        val all = listOf("All consoles\nOne folder")
        showDialog(MaterialAlertDialogBuilder(this).setTitle("Save folders").setItems((all + said).toTypedArray()) { _, at ->
            if (at == 0) offerOneFolder(keys) else chooseFolderOf(keys[at - 1])
        }.setNegativeButton(android.R.string.cancel, null))
    }

    /** One console's save folder: the picker, or with a folder chosen already, another or Furoshiki's. */
    private fun chooseFolderOf(key: String) {
        if (gameRuns()) return
        if (Places.chosenSaves(this, key) == null) pickFolder(key)
        else showDialog(MaterialAlertDialogBuilder(this).setTitle("${Places.fullName(key)} saves")
            .setItems(arrayOf("Choose another folder", "Use default folder")) { _, which ->
                if (which == 0) pickFolder(key) else if (!gameRuns()) askCopy(key, null)
            }.setNegativeButton(android.R.string.cancel, null))
    }

    /**
     * Whether a game is running, said if so: its core was given its save folder as it started,
     * and would go on writing to the old one.
     */
    private fun gameRuns(): Boolean {
        if (HomeScreen.playing(this) == null) return false
        tell("Quit the game that is running first")
        return true
    }

    /**
     * Makes [path] [key]'s save folder (null: Furoshiki's own). Where the folder in use holds
     * saves it asks first whether to copy them there.
     */
    private fun askCopy(key: String, path: String?) {
        val now = File(Places.console(this, key, "saves"))
        if (!now.walkTopDown().any { it.isFile }) {
            useFolder(key, path, copy = false)
            return
        }
        val to = folderSaid(key, path ?: Places.ownSaves(this, key))
        showDialog(MaterialAlertDialogBuilder(this).setTitle("Copy the ${Places.shortName(key)} saves?")
            .setMessage("The saves in ${folderSaid(key, now.path)} stay there as well. A save already in $to is kept, not replaced.")
            .setPositiveButton("Copy saves to new folder") { _, _ -> useFolder(key, path, copy = true) }
            .setNeutralButton("Use folder without copying") { _, _ -> useFolder(key, path, copy = false) }
            .setNegativeButton(android.R.string.cancel, null))
    }

    /** The console whose save folder the folder picker is choosing; "all:" before several ([offerOneFolder]). */
    private var foldersFor: String? = null

    private val folderPicker = registerForActivityResult(ActivityResultContracts.OpenDocumentTree()) { tree: Uri? ->
        val key = foldersFor ?: return@registerForActivityResult
        foldersFor = null
        if (tree == null) return@registerForActivityResult
        val path = Places.pathOfTree(DocumentsContract.getTreeDocumentId(tree))
        if (path == null) {
            tell("Choose a folder on this device's storage.")
            return@registerForActivityResult
        }
        val folder = File(path)
        if (!Places.writable(folder)) {
            tell("Furoshiki can't write to ${Bios.shown(path)}. Choose another folder.")
            return@registerForActivityResult
        }
        if (gameRuns()) return@registerForActivityResult
        if (key.startsWith(ALL)) {
            useOneFolder(key.removePrefix(ALL).split('|'), folder)
            return@registerForActivityResult
        }
        // The folder in use or one inside it: a copy would be made into the folder being copied.
        val now = File(Places.console(this, key, "saves")).canonicalPath
        val chosen = folder.canonicalPath
        if (chosen == now || chosen.startsWith(now.trimEnd('/') + "/")) {
            tell("Choose a folder outside the current save folder")
            return@registerForActivityResult
        }
        askCopy(key, path)
    }

    /** A save folder as a message says it: the app's own is "Furoshiki's folder". */
    private fun folderSaid(key: String, path: String): String =
        if (File(path).absolutePath == File(Places.ownSaves(this, key)).absolutePath) "default folder" else Bios.shown(path)

    /** A message that outlasts the list being drawn again (its empty line clears [say]'s). */
    private fun tell(text: String) = android.widget.Toast.makeText(this, text, android.widget.Toast.LENGTH_LONG).show()

    private fun pickFolder(key: String) {
        foldersFor = key
        runCatching { folderPicker.launch(null) }.onFailure {
            foldersFor = null
            tell("Couldn't open the folder picker.")
        }
    }

    private class Moved(val kept: Boolean, val copied: Int, val failed: Int, val redated: Int)

    /**
     * Makes [path] [key]'s save folder (null: Furoshiki's own), with a copy of the saves in it if
     * [copy]. The choice is kept only once the copy has ended well; what this copy made goes again
     * otherwise, and the new folder is as it was found. Off the main thread.
     */
    private fun moveSaves(key: String, path: String?, copy: Boolean): Moved {
        val from = File(Places.console(this, key, "saves"))
        val to = File(path ?: Places.ownSaves(this, key))
        val psp = key == "psp"
        // PSP saves an earlier copy put where the core does not look come along too.
        val behind = if (psp && copy) Places.repairPsp(from.path, again = true) else 0
        if (behind > 0) return Moved(false, 0, behind, 0)
        val journal = SaveFolders.journal(filesDir, key, to)
        val made = when {
            !copy -> SaveFolders.Copied(emptyList(), 0, 0)
            runCatching { journal.start() }.isFailure -> return Moved(false, 0, 0, 0)
            psp -> SaveFolders.copy(from, to, journal) { NativeLogic.pspCopyPath(from.path, to.path, it) }
            else -> SaveFolders.copy(from, to, journal)
        }
        // No game starts while a copy runs (GameActivity); one that did would be playing the old saves.
        if (made.failed > 0 || HomeScreen.playing(this) != null || runCatching { Places.setChosenSaves(this, key, path) }.isFailure) {
            made.undo()
            journal.close()
            return Moved(false, 0, made.failed, 0)
        }
        journal.close()
        return Moved(true, made.made.size, 0, made.redated)
    }

    /** The consoles whose save folder can be chosen and whose core is here. */
    private fun choosable(): List<String> = Places.CORES.filter { (key, file) ->
        Places.savesChoosable(key) && File(Places.corePath(this, file)).isFile
    }.keys.toList()

    /** Offers one folder for the saves of [keys], each console in a folder of its own there. */
    private fun offerOneFolder(keys: List<String>) {
        if (gameRuns()) return
        val offered = SaveFolders.offered()
        showDialog(MaterialAlertDialogBuilder(this).setTitle("Keep saves in ${Bios.shown(offered.path)}?")
            .setMessage("Saves there stay when Furoshiki is uninstalled. Your saves are copied, and the old folder keeps its files. " +
                "A save already in the new folder is kept, not replaced.\n\nSave states are still deleted with the app.")
            .setPositiveButton("Copy saves") { _, _ -> useOneFolder(keys, offered) }
            .setNeutralButton("Choose another folder") { _, _ -> pickFolder(ALL + keys.joinToString("|")) }
            .setNegativeButton(android.R.string.cancel, null))
    }

    /** Makes [base] the place of the saves of [keys], as [offerOneFolder] says it. */
    private fun useOneFolder(keys: List<String>, base: File) {
        if (gameRuns()) return
        if (!Places.writable(base)) {
            tell("Furoshiki can't write to ${Bios.shown(base.path)}. Choose another folder.")
            return
        }
        copying {
            var copied = 0
            val left = ArrayList<String>()
            for (key in keys) {
                val to = File(base, if (Places.extraCore(key) != null) key else Places.shortName(key))
                val now = File(Places.console(this, key, "saves")).canonicalPath
                if (to.canonicalPath == now) continue
                // Nor into the folder being copied, where one console's folder is the new base.
                val moved = if (to.canonicalPath.startsWith(now.trimEnd('/') + "/") || !Places.writable(to)) null
                    else moveSaves(key, to.path, copy = true)
                if (moved?.kept == true) copied += moved.copied else left += Places.shortName(key)
            }
            runOnUiThread {
                tell(if (left.isEmpty()) "Saves are kept in ${Bios.shown(base.path)} from the next game you start. " +
                         (if (copied == 1) "1 file copied." else "$copied files copied.")
                     else "Couldn't copy the saves of ${left.joinToString(", ")}. Their save folders are unchanged.")
            }
            reload()
        }
    }

    /** Makes [path] [key]'s save folder (null: Furoshiki's own), copying the saves there first if asked. */
    private fun useFolder(key: String, path: String?, copy: Boolean) {
        if (gameRuns()) return
        copying {
            val to = File(path ?: Places.ownSaves(this, key))
            val moved = moveSaves(key, path, copy)
            val name = Places.shortName(key)
            if (!moved.kept) {
                runOnUiThread {
                    tell(if (moved.failed > 0) "Couldn't copy ${moved.failed} files to ${folderSaid(key, to.path)}. The save folder is unchanged."
                         else "Couldn't keep the choice. The $name save folder is unchanged.")
                }
                return@copying
            }
            val copied = moved.copied
            val redated = moved.redated
            val where = if (path == null) "default folder" else Bios.shown(path)
            val also = (if (copy) (if (copied == 1) " 1 file copied." else " $copied files copied.") else "") +
                (if (redated == 1) " 1 of them has today's date." else if (redated > 1) " $redated of them have today's date." else "")
            runOnUiThread { tell("$name saves: $where.$also Used from the next game you start.") }
            reload()
        }
    }

    /**
     * Runs [task], which copies saves, off the main thread with a box over the screen: neither Back
     * nor a tap leaves it, and no game starts meanwhile ([SaveFolders.copying]).
     */
    private fun copying(task: () -> Unit) {
        if (worker.isShutdown || isDestroyed) return
        if (SaveFolders.begin()) {
            val taken = runCatching {
                worker.execute {
                    try {
                        task()
                    } finally {
                        SaveFolders.end()
                    }
                }
            }
            if (taken.isFailure) SaveFolders.end() else SaveCopyService.start(applicationContext)
        }
        followCopy()
    }

    private var copyBox: androidx.appcompat.app.AlertDialog? = null

    /** The box while a copy runs: also on a screen that Android made again meanwhile. */
    private fun followCopy() {
        recycler.removeCallbacks(copyWatch)
        copyWatch.run()
    }

    private val copyWatch = object : Runnable {
        override fun run() {
            if (!SaveFolders.copying) {
                if (copyBox == null) return
                copyBox?.dismiss()
                copyBox = null
                window.clearFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                reload()
                return
            }
            if (copyBox == null) {
                window.addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                copyBox = showDialog(MaterialAlertDialogBuilder(this@SavesActivity).setTitle("Copying saves…")
                    .setMessage(SaveFolders.progress).setCancelable(false))
            }
            copyBox?.setMessage(SaveFolders.progress)
            recycler.postDelayed(this, 200)
        }
    }

    // ---- The second display: the game in hand, or each console's saves and folder ----

    /** The page on the second display while this screen is in front, where the device has one. */
    private var lower: android.app.Presentation? = null
    private var lowerColumn: LinearLayout? = null
    private var lowerScroll: android.widget.ScrollView? = null

    /** The game shown on the lower screen ([keyOf]), or null for the overview. */
    private var chosen: String? = null

    private fun keyOf(game: Game) = "${game.console}|${game.game}|${game.syncTitle}"

    private fun openLower() {
        if (lower != null) return
        val second = io.github.sommepo.furoshiki.reader.ReaderSettings.secondDisplayOf(this, display?.displayId) ?: return
        val surface = com.google.android.material.color.MaterialColors.getColor(content, com.google.android.material.R.attr.colorSurface)
        val column = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        val scroll = android.widget.ScrollView(this).apply {
            setBackgroundColor(surface)
            isFillViewport = true
            addView(column)
        }
        val page = object : android.app.Presentation(this, second) {
            override fun onCreate(state: Bundle?) {
                super.onCreate(state)
                window?.setBackgroundDrawable(android.graphics.drawable.ColorDrawable(surface))
                setContentView(scroll)
            }
        }
        // Back on the lower screen goes back from the game to the overview, then closes this screen.
        page.setOnKeyListener { _, code, event ->
            if (code == android.view.KeyEvent.KEYCODE_BACK && event.action == android.view.KeyEvent.ACTION_UP) {
                if (chosen != null) choose(null) else if (!SaveFolders.copying) finish()
                true
            } else false
        }
        if (runCatching { page.show() }.isFailure) return
        lower = page
        lowerColumn = column
        lowerScroll = scroll
        rows.notifyDataSetChanged()
        showLower()
    }

    private fun closeLower() {
        runCatching { lower?.dismiss() }
        lower = null
        lowerColumn = null
        lowerScroll = null
    }

    private fun choose(game: Game?) {
        chosen = game?.let { keyOf(it) }
        rows.notifyDataSetChanged()
        showLower()
    }

    /** The lower screen again: the game in hand with its actions, else each console's line. */
    private fun showLower() {
        val column = lowerColumn ?: return
        column.removeAllViews()
        val listed = if (tab == STATES) states else if (tab == GAME_SAVES) saves else synced
        val game = listed.firstOrNull { keyOf(it) == chosen }
        if (game != null) {
            column.addView(gamePanel(game) {}, LinearLayout.LayoutParams(MATCH, WRAP))
            lowerScroll?.scrollTo(0, 0)
            return
        }
        chosen = null
        column.setPadding(0, dp(8f), 0, dp(16f))
        column.addView(ListParts.caps(this, when (tab) {
            STATES -> "Save states"
            GAME_SAVES -> "Game saves"
            else -> "Sync"
        }, 12f).apply { setPadding(dp(20f), dp(12f), dp(20f), dp(8f)) })
        column.addView(ListParts.hairline(this), LinearLayout.LayoutParams(MATCH, 1))
        if (tab == SYNC) {
            for (s in listOf(Sync.TWO, Sync.NOT_SYNCED, Sync.SYNCED, Sync.ELSEWHERE)) {
                val n = listed.count { it.sync == s }
                if (n > 0) column.addView(lowerLine(s.said, if (n == 1) "1 game" else "$n games", null, s == Sync.TWO))
            }
            return
        }
        // Every console this device plays, with how many games keep something and, on Game saves,
        // where they are kept; a tap there changes the folder.
        val keys = Places.CORES.filter { (_, file) -> File(Places.corePath(this, file)).isFile }.keys
        for (key in keys) {
            val games = listed.filter { it.console == key }
            val n = games.size
            val count = if (n == 0) "None" else countSaid(games)
            if (tab == GAME_SAVES && Places.savesChoosable(key)) {
                val chosenFolder = Places.chosenSaves(this, key)
                val folder = if (chosenFolder != null) Bios.shown(chosenFolder) else "Default folder"
                column.addView(lowerLine(Places.fullName(key), count, folder, false) { chooseFolderOf(key) })
            } else if (n > 0) {
                column.addView(lowerLine(Places.fullName(key), count, null, false))
            }
        }
    }

    /** A line of the lower screen's overview: a name, its count, and under them a folder. */
    private fun lowerLine(name: String, count: String, folder: String?, hot: Boolean, tap: (() -> Unit)? = null): View =
        LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(20f), dp(10f), dp(20f), dp(10f))
            minimumHeight = dp(52f)
            addView(LinearLayout(context).apply {
                orientation = LinearLayout.HORIZONTAL
                addView(body(name, 16f), LinearLayout.LayoutParams(0, WRAP, 1f))
                addView(ListParts.caps(context, count, 11f).apply {
                    setTextColor(if (hot) ListParts.accent(this) else ListParts.muted(this))
                })
            })
            if (folder != null) addView(note(folder).apply { maxLines = 2; ellipsize = TextUtils.TruncateAt.MIDDLE })
            if (tap != null) {
                isClickable = true
                isFocusable = true
                background = android.util.TypedValue().let { v ->
                    context.theme.resolveAttribute(android.R.attr.selectableItemBackground, v, true)
                    context.getDrawable(v.resourceId)
                }
                setOnClickListener { tap() }
            }
        }

    private fun slotsSaid(slots: List<Slot>): String {
        val resume = slots.any { it.slot == RESUME_SLOT }
        val numbered = slots.size - if (resume) 1 else 0
        return listOfNotNull(if (resume) "Resume" else null,
            if (numbered == 1) "1 slot" else if (numbered > 1) "$numbered slots" else null).joinToString(", ")
    }

    private fun whenSaid(ms: Long): String {
        if (ms <= 0) return "-"
        val at = Calendar.getInstance().apply { timeInMillis = ms }
        val now = Calendar.getInstance()
        val time = android.text.format.DateFormat.getTimeFormat(this).format(Date(ms))
        return when {
            DateUtils.isToday(ms) -> "today $time"
            DateUtils.isToday(ms + DateUtils.DAY_IN_MILLIS) -> "yesterday $time"
            at.get(Calendar.YEAR) == now.get(Calendar.YEAR) -> SimpleDateFormat("d MMM", Locale.getDefault(Locale.Category.FORMAT)).format(Date(ms))
            else -> SimpleDateFormat("d MMM yyyy", Locale.getDefault(Locale.Category.FORMAT)).format(Date(ms))
        }
    }

    private fun sizeSaid(bytes: Long): String = android.text.format.Formatter.formatShortFileSize(this, bytes)

    /** A backup's folder name ("20261208-101942") as a day and time. */
    private fun backupSaid(name: String): String = runCatching {
        val at = SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).parse(name.take(15))!!
        SimpleDateFormat("d MMM yyyy, HH:mm", Locale.getDefault(Locale.Category.FORMAT)).format(at)
    }.getOrDefault(name)

    companion object {
        const val EXTRA_TAB = "tab"
        const val STATES = 0
        const val GAME_SAVES = 1
        const val SYNC = 2
        private const val RESUME_SLOT = 99

        /** Before the consoles in [foldersFor] when one folder is chosen for several. */
        private const val ALL = "all:"
        private const val STATE_FOLDERS_FOR = "folders_for"
        private const val WATCH_MS = 1000L
        private const val MENU_SEARCH = 1
        private const val MENU_REFRESH = 2
        private const val MENU_SYNC_NOW = 3
        private const val MENU_SERVICE = 4
        private const val MENU_FOLDERS = 5
    }
}
