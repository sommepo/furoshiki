// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.annotation.SuppressLint
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.net.Uri
import android.os.Bundle
import android.text.TextUtils
import android.util.TypedValue
import android.view.Gravity
import android.view.Menu
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.Button
import android.widget.CheckBox
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.PopupMenu
import android.widget.TextView
import android.widget.Toast
import androidx.activity.OnBackPressedCallback
import androidx.activity.result.contract.ActivityResultContracts
import androidx.recyclerview.widget.ItemTouchHelper
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.google.android.material.bottomsheet.BottomSheetBehavior
import com.google.android.material.bottomsheet.BottomSheetDialog
import com.google.android.material.chip.Chip
import com.google.android.material.chip.ChipGroup
import com.google.android.material.color.MaterialColors
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.google.android.material.materialswitch.MaterialSwitch
import com.google.android.material.progressindicator.LinearProgressIndicator
import java.io.File
import java.text.NumberFormat
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import org.readers.app.R
import org.readers.app.reader.ReaderLog
import org.readers.app.reader.anki.CardBuilder
import org.readers.app.reader.dict.DictionaryImporter
import org.readers.app.reader.dict.DictionaryInfo
import org.readers.app.reader.dict.DictionaryCategories
import org.readers.app.reader.dict.DictionaryDatabase
import org.readers.app.reader.dict.DictionaryKinds
import org.readers.app.reader.ReaderSettings
import org.readers.app.reader.dict.DictionaryStore
import org.readers.app.reader.dict.RecommendedDictionaries
import org.readers.app.reader.dict.DictionarySetup
import org.readers.app.reader.dict.SharedDictionaries

/**
 * Installed dictionaries, laid out for a phone held upright. The list is grouped under the tab
 * each dictionary shows on in the popup (Words, Grammar, Kanji, Names), then the frequency and
 * pitch lists; each heading folds its section and says how many are on. The order that matters
 * is the order inside a section, so the order is always written section after section.
 *
 * A row is its title, its entries and a switch; a tap opens its sheet. A long press marks it, and
 * holding on and moving drags it, into another section too (which sets its popup category). With
 * rows marked the foot offers On, Off, Move…, Delete… and the rest under ⋮. Move… takes the marked
 * rows out and the list scrolls under a fixed line that says where they will land. ADVANCED (the
 * menu) adds each row's popup category, language category and collapsible as cells. Imports,
 * downloads and updates show in a strip under the header, with what came of them at the end.
 *
 * A folder of the device's own storage can be the Readers folder that every reader app is given:
 * what is put in it is imported here when this screen opens, each file once.
 */
class DictionaryManagerActivity : ReaderScreen() {
    override val titleRes = R.string.reader_dictionaries

    private val worker = Executors.newSingleThreadExecutor()
    private val cancelled = AtomicBoolean(false)
    private lateinit var store: DictionaryStore
    private lateinit var settings: ReaderSettings
    private lateinit var status: TextView
    private val numbers = NumberFormat.getIntegerInstance()
    private var importing = false
    private var checking = false

    private val pickFiles =
        registerForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { uris ->
            if (!uris.isNullOrEmpty()) import(uris)
        }

    private val pickFolder =
        registerForActivityResult(ActivityResultContracts.OpenDocumentTree()) { tree ->
            if (tree == null) return@registerForActivityResult
            try {
                contentResolver.takePersistableUriPermission(tree, android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION)
            } catch (_: SecurityException) {
            }
            SharedDictionaries.setFolder(this, tree)
            showFolder()
            importChosenFolder(tree)
        }

    // The setup as a file (DictionarySetup), the desktop's too: where to write it, and which to read.
    private val setupSave =
        registerForActivityResult(ActivityResultContracts.CreateDocument("application/json")) { uri ->
            if (uri != null) exportSetup(uri)
        }
    private val setupOpen =
        registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
            if (uri != null) importSetup(uri)
        }

    /** A line of the list: a section's heading, or a dictionary. */
    private sealed class Item {
        data class Head(val section: String) : Item()
        data class Dict(val info: DictionaryInfo) : Item()
    }

    private lateinit var recycler: RecyclerView
    private lateinit var touch: ItemTouchHelper
    private lateinit var foot: ListParts.Foot
    private lateinit var search: ListParts.Search
    private lateinit var line: View
    private lateinit var lineLabel: TextView
    /** Every dictionary in the lookup order. */
    private val rows = ArrayList<DictionaryInfo>()
    /** What the list shows: headings and the rows of open sections that the search lets through. */
    private val items = ArrayList<Item>()
    /** Each dictionary's section, worked out once per redraw. */
    private var sections: Map<Long, String> = emptyMap()
    private val marked = LinkedHashSet<Long>()
    private var query = ""
    private var undoOrder: List<Long>? = null
    /** The popup categories the last move changed, by title, as they were before it (null: automatic). */
    private var undoKinds: Map<String, String?> = emptyMap()
    private var undone = false
    private var moving = false
    private var movingFrom: List<Long> = emptyList()
    private var landing: Landing? = null
    private var doneButton: Button? = null
    /** The row a long press took, marked on release unless it was dragged. */
    private var pressed: Long? = null
    private var dragged = false

    // The strip under the header for an import, a download or an update: which file of how many,
    // the dictionary coming in, a bar for the whole job; then what came of it until OK. Each
    // dictionary that comes in shows in the list at once, marked New until then.
    private lateinit var importCard: ListParts.Strip
    private lateinit var importHead: TextView
    private lateinit var importName: TextView
    private lateinit var importBar: LinearProgressIndicator
    private lateinit var importDetail: TextView
    private lateinit var importOk: Button
    private lateinit var cancelButton: Button
    private var beforeImport: Set<Long> = emptySet()
    private val arrived = HashSet<Long>()

    // Recommended dictionaries banner (RecommendedDictionaries): shown while any starter
    // dictionary is missing, downloading missing packs to cache, importing them, and cleaning up.
    // Reuses the strip above for download progress and retry on failure.
    private lateinit var recommendedBox: LinearLayout
    private lateinit var recommendedButton: Button
    private lateinit var recommendedNote: TextView
    private lateinit var importRetry: Button
    /** A download that failed after others came: said on the strip once those are imported. */
    private var downloadProblem: String? = null
    /** The list the last download was asked with: Try again asks with it again. */
    private var offered: List<RecommendedDictionaries.Entry> = RecommendedDictionaries.ALL

    private val advanced: Boolean
        get() = settings.preferences.getBoolean(
            KEY_ADVANCED,
            // On by itself for someone who already set a category, a collapse, a name or CSS of a dictionary's own.
            settings.dictionaryCategories.isNotEmpty() || settings.dictionaryFolds.length() > 0 ||
                settings.dictionaryNames.length() > 0 || settings.dictionaryCss.length() > 0
        )

    private val folded: MutableSet<String>
        get() = HashSet(settings.preferences.getStringSet(KEY_FOLDED, null) ?: setOf(DictionaryKinds.NAME))

    private fun setFolded(section: String, fold: Boolean) {
        val now = folded
        if (fold) now.add(section) else now.remove(section)
        settings.preferences.edit().putStringSet(KEY_FOLDED, now).apply()
    }

    /**
     * The empty list's line. Where the dictionaries are in the engine's library and an earlier
     * version's SQLite file is still there, it also says that those are not read.
     */
    private fun noneSaid(): String {
        val old = store.database.onEngine && getDatabasePath(DictionaryDatabase.DATABASE_NAME).isFile
        return getString(R.string.reader_dict_none) + if (old) "\n" + getString(R.string.reader_dict_old_file) else ""
    }

    override fun onConfigurationChanged(newConfig: android.content.res.Configuration) {
        super.onConfigurationChanged(newConfig)
        // A foldable opened or shut, or a second display that came or went.
        ListParts.uprightOnPhone(this)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        ListParts.uprightOnPhone(this)
        store = DictionaryStore.get(this)
        settings = ReaderSettings(this)

        search = ListParts.Search(this, getString(R.string.reader_dict_search), { text ->
            query = text.trim()
            refresh()
        }) { closeSearch() }
        content.addView(search, LinearLayout.LayoutParams(MATCH, WRAP))

        importCard = ListParts.Strip(this)
        importHead = importCard.head
        importName = importCard.name
        importBar = importCard.bar
        importDetail = importCard.detail
        cancelButton = ListParts.flat(this, getString(R.string.reader_dict_cancel)) { cancelled.set(true) }.apply { visibility = View.GONE }
        importRetry = ListParts.flat(this, getString(R.string.reader_dict_download_retry)) {
            closeImportCard()
            downloadRecommended(offered)
        }.apply { visibility = View.GONE }
        importOk = ListParts.flat(this, getString(R.string.reader_dict_import_ok)) { closeImportCard() }.apply { visibility = View.GONE }
        importCard.buttons.addView(cancelButton)
        importCard.buttons.addView(importRetry)
        importCard.buttons.addView(importOk)
        content.addView(importCard, LinearLayout.LayoutParams(MATCH, WRAP))

        recommendedButton = Button(this).apply {
            isAllCaps = false
            setOnClickListener { downloadRecommended() }
        }
        recommendedNote = note("")
        recommendedBox = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            visibility = View.GONE
            setPadding(dp(16f), dp(8f), dp(16f), dp(4f))
            addView(recommendedButton, LinearLayout.LayoutParams(WRAP, WRAP))
            addView(recommendedNote)
        }
        content.addView(recommendedBox, LinearLayout.LayoutParams(MATCH, WRAP))

        status = note("").apply {
            setPadding(dp(16f), dp(8f), dp(16f), dp(8f))
            visibility = View.GONE
            addTextChangedListener(object : android.text.TextWatcher {
                override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) {}
                override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) {}
                override fun afterTextChanged(s: android.text.Editable?) {
                    visibility = if (s.isNullOrEmpty()) View.GONE else View.VISIBLE
                }
            })
        }
        content.addView(status, LinearLayout.LayoutParams(MATCH, WRAP))

        // The list, and over it the line a move lands on (shown only while moving).
        val box = FrameLayout(this)
        recycler = RecyclerView(this).apply {
            layoutManager = LinearLayoutManager(this@DictionaryManagerActivity)
            adapter = this@DictionaryManagerActivity.adapter
            clipToPadding = false
            itemAnimator = null
            addItemDecoration(hairlines)
            addOnScrollListener(object : RecyclerView.OnScrollListener() {
                override fun onScrolled(view: RecyclerView, dx: Int, dy: Int) {
                    if (moving) showLanding()
                }
            })
        }
        box.addView(recycler, FrameLayout.LayoutParams(MATCH, MATCH))
        line = View(this).apply {
            setBackgroundColor(ListParts.accent(this))
            visibility = View.GONE
        }
        box.addView(line, FrameLayout.LayoutParams(MATCH, dp(2f)))
        lineLabel = ListParts.caps(this, "", 10.5f).apply {
            setTextColor(android.graphics.Color.WHITE)
            background = android.graphics.drawable.GradientDrawable().apply {
                cornerRadius = dp(4f).toFloat()
                setColor(ListParts.accent(recycler))
            }
            setPadding(dp(8f), dp(3f), dp(8f), dp(3f))
            visibility = View.GONE
        }
        box.addView(lineLabel, FrameLayout.LayoutParams(WRAP, WRAP, Gravity.END or Gravity.TOP).apply { marginEnd = dp(12f) })
        // The label stays clear of the left of the rows, where their titles start.
        box.post { lineLabel.maxWidth = (box.width * 0.62f).toInt() }
        content.addView(box, LinearLayout.LayoutParams(MATCH, 0, 1f))
        touch = ItemTouchHelper(dragging).also { it.attachToRecyclerView(recycler) }

        foot = ListParts.Foot(this)
        content.addView(foot, LinearLayout.LayoutParams(MATCH, WRAP))

        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                when {
                    moving -> endMove(false)
                    marked.isNotEmpty() -> unmarkAll()
                    search.isOpen -> closeSearch()
                    else -> finish()
                }
            }
        })

        renderChrome()
        reload()
        showFolder()
        // Asked for by the app's setup ("Download recommended dictionaries"): started at once, the
        // first time this screen is made for that request.
        if (savedInstanceState == null && intent.getBooleanExtra(EXTRA_RECOMMENDED, false)) downloadRecommended()
        importFromFolder()
    }

    /** The hairline under each row and heading, in the page's rule colour. */
    private val hairlines = object : RecyclerView.ItemDecoration() {
        private val paint = Paint()
        override fun onDraw(canvas: Canvas, parent: RecyclerView, state: RecyclerView.State) {
            paint.color = (ListParts.ink(parent) and 0x00FFFFFF) or 0x1E000000
            for (i in 0 until parent.childCount) {
                val child = parent.getChildAt(i)
                val y = child.bottom + child.translationY
                canvas.drawRect(child.left.toFloat(), y - 1, child.right.toFloat(), y, paint)
            }
        }
    }

    /** Where the Readers folder is, said in the menu. */
    private var folderSaid = ""

    private fun showFolder() {
        val plain = SharedDictionaries.plainName(this)
        val folder = SharedDictionaries.folder(this)
        val names = SharedDictionaries.names(this)
        folderSaid = if (plain == null && folder == null) getString(R.string.reader_dict_folder_none)
        else getString(R.string.reader_dict_folder_set, names.joinToString(", "))
        renderChrome()
    }

    /** Import…: files, or a folder whose dictionaries are imported now and whenever this screen opens. */
    internal fun offerImport() {
        if (importing) return
        showDialog(
            MaterialAlertDialogBuilder(this)
                .setTitle(R.string.reader_dict_import)
                .setItems(arrayOf(getString(R.string.reader_dict_import_files), getString(R.string.reader_dict_import_folders))) { _, which ->
                    if (which == 0) {
                        pickFiles.launch(arrayOf("application/zip", "application/x-zip-compressed", "application/octet-stream"))
                    } else {
                        pickFolder.launch(SharedDictionaries.folder(this@DictionaryManagerActivity))
                    }
                }
        )
    }

    /** Setup…: the setup written to a file, or read from one. */
    internal fun offerSetup() {
        showDialog(
            MaterialAlertDialogBuilder(this)
                .setTitle(R.string.reader_dict_setup)
                .setItems(arrayOf(getString(R.string.reader_dict_setup_export), getString(R.string.reader_dict_setup_import))) { _, which ->
                    if (which == 0) setupSave.launch("furoshiki-dictionaries.json")
                    else setupOpen.launch(arrayOf("application/json", "application/octet-stream", "text/plain"))
                }
        )
    }

    private fun closeSearch() {
        search.close()
        query = ""
        refresh()
    }

    /**
     * The header for what the screen is doing: the page's own with search, Import… and the menu;
     * while rows are marked, how many and an X that unmarks them; while moving, how many and an X
     * that puts them back.
     */
    private fun renderChrome() {
        val menu = toolbar.menu
        menu.clear()
        toolbar.setOnMenuItemClickListener(null)
        fun icon(id: Int) = getDrawable(id)!!.mutate().apply { setTint(ListParts.muted(toolbar)) }
        when {
            moving -> {
                toolbar.navigationIcon = icon(R.drawable.ic_reader_x_close)
                toolbar.setNavigationContentDescription(R.string.reader_dict_put_back)
                toolbar.setNavigationOnClickListener { endMove(false) }
                toolbar.subtitle = resources.getQuantityString(R.plurals.reader_dict_moving, marked.size, marked.size)
            }
            marked.isNotEmpty() -> {
                toolbar.navigationIcon = icon(R.drawable.ic_reader_x_close)
                toolbar.setNavigationContentDescription(R.string.reader_dict_unmark)
                toolbar.setNavigationOnClickListener { unmarkAll() }
                val hidden = marked.size - items.count { it is Item.Dict && it.info.id in marked }
                toolbar.subtitle = if (hidden > 0) getString(R.string.reader_dict_marked_hidden, marked.size, hidden)
                else getString(R.string.reader_dict_marked, marked.size)
                menu.add(Menu.NONE, MENU_ALL, Menu.NONE, R.string.reader_dict_mark_all).apply {
                    setIcon(icon(R.drawable.ic_reader_x_select_all))
                    setShowAsAction(android.view.MenuItem.SHOW_AS_ACTION_ALWAYS)
                }
            }
            else -> {
                toolbar.navigationIcon = icon(R.drawable.ic_reader_x_back)
                toolbar.setNavigationContentDescription(R.string.reader_back)
                toolbar.setNavigationOnClickListener { finish() }
                toolbar.subtitle = null
                menu.add(Menu.NONE, MENU_SEARCH, Menu.NONE, R.string.reader_dict_search).apply {
                    setIcon(icon(R.drawable.ic_reader_x_search))
                    setShowAsAction(android.view.MenuItem.SHOW_AS_ACTION_ALWAYS)
                }
                menu.add(Menu.NONE, MENU_IMPORT, Menu.NONE, R.string.reader_dict_import).apply {
                    setIcon(icon(R.drawable.ic_reader_x_add))
                    setShowAsAction(android.view.MenuItem.SHOW_AS_ACTION_ALWAYS)
                    isEnabled = !importing
                }
                menu.add(Menu.NONE, MENU_SETUP, Menu.NONE, R.string.reader_dict_setup)
                menu.add(Menu.NONE, MENU_UPDATES, Menu.NONE, R.string.reader_dict_updates).isEnabled = !importing && !checking
                menu.add(Menu.NONE, MENU_ADVANCED, Menu.NONE, R.string.reader_dict_advanced).apply {
                    isCheckable = true
                    isChecked = advanced
                }
                if (folderSaid.isNotEmpty()) menu.add(Menu.NONE, MENU_FOLDER, Menu.NONE, folderSaid).isEnabled = !importing
            }
        }
        toolbar.setOnMenuItemClickListener { item ->
            when (item.itemId) {
                MENU_ALL -> markAllShown()
                MENU_SEARCH -> search.open()
                MENU_IMPORT -> offerImport()
                MENU_SETUP -> offerSetup()
                MENU_UPDATES -> checkUpdates()
                MENU_ADVANCED -> {
                    settings.preferences.edit().putBoolean(KEY_ADVANCED, !advanced).apply()
                    renderChrome()
                    refresh()
                }
                MENU_FOLDER -> pickFolder.launch(SharedDictionaries.folder(this))
            }
            true
        }
    }

    /**
     * A folder just chosen (Import… › Folders): every dictionary in it imported now, those already
     * here said as such, whatever an earlier import of the folder or a delete since. An empty
     * folder says so.
     */
    private var pendingFolder: android.net.Uri? = null

    private fun importChosenFolder(tree: android.net.Uri) {
        submit {
            val files = SharedDictionaries.filesIn(this, tree)
            runOnUiThread {
                if (isDestroyed) return@runOnUiThread
                val name = SharedDictionaries.name(this, tree)
                when {
                    files.isEmpty() -> status.text = getString(R.string.reader_dict_folder_empty, name)
                    importing -> {
                        pendingFolder = tree // read again when the import running is done
                        status.text = getString(R.string.reader_dict_folder_later, name)
                    }
                    else -> import(files.map { it.uri }) { done ->
                        files.filter { it.uri in done }.forEach { SharedDictionaries.markSeen(this, it) }
                    }
                }
            }
        }
    }

    private fun submit(task: () -> Unit) {
        if (!worker.isShutdown && !isDestroyed) runCatching { worker.execute(task) }
    }

    /** What is new in the Readers folder is imported. */
    private fun importFromFolder() {
        submit {
            val fresh = SharedDictionaries.newFiles(this)
            if (fresh.isEmpty()) return@submit
            runOnUiThread {
                if (!isDestroyed && !importing) {
                    import(fresh.map { it.uri }) { done ->
                        fresh.filter { it.uri in done }.forEach { SharedDictionaries.markSeen(this, it) }
                    }
                }
            }
        }
    }

    override fun onDestroy() {
        cancelled.set(true)
        worker.shutdown()
        super.onDestroy()
    }

    /** Must run on [worker]. */
    private fun loadNow() {
        val dictionaries = store.database.dictionaries()
        runOnUiThread { if (!isDestroyed) render(dictionaries) }
    }

    private fun reload() {
        submit { loadNow() }
    }

    /**
     * Makes a change to the library on the worker, then shows the library as it is. A change the
     * library could not save is not in it: the rows go back to what is saved and the screen says
     * so. [kept] says whether the library read back has the change.
     */
    private fun change(kept: (List<DictionaryInfo>) -> Boolean, work: () -> Unit) = submit {
        work()
        val now = store.database.dictionaries()
        val saved = kept(now)
        runOnUiThread {
            if (isDestroyed) return@runOnUiThread
            render(now)
            if (!saved) status.text = NOT_SAVED
        }
    }

    private fun render(dictionaries: List<DictionaryInfo>) {
        val prevIds = rows.map { it.id }.toSet()
        val nextIds = dictionaries.map { it.id }.toSet()
        if (prevIds != nextIds) {
            undoOrder = null
            undoKinds = emptyMap()
            undone = false
            if (moving) {
                moving = false
                hideLanding()
            }
        }
        rows.clear()
        rows.addAll(dictionaries)
        marked.retainAll(nextIds)
        refresh()
        if (dictionaries.isEmpty()) {
            status.text = noneSaid()
        } else if (status.text.toString() == noneSaid()) {
            status.text = ""
        }
        showRecommended()
    }

    // ---- The sections ----

    private fun sectionName(section: String): String =
        if (section == EXTRA) getString(R.string.reader_dict_section_extra) else kindName(section)

    /** The section a dictionary is listed under: its popup tab, or the frequency and pitch lists. */
    private fun sectionOf(info: DictionaryInfo, kinds: Map<String, String> = settings.dictionaryKinds): String =
        if (info.termCount == 0L && info.kanjiCount == 0L) EXTRA else kinds[info.title] ?: automaticKind(info)

    private fun matches(info: DictionaryInfo, section: String): Boolean {
        if (query.isEmpty()) return true
        val said = listOf(info.title, info.author, info.revision, info.description, sectionName(section),
            settings.dictionaryNames.optString(info.title))
        return query.split(' ').filter { it.isNotEmpty() }.all { word -> said.any { it.contains(word, ignoreCase = true) } }
    }

    /** The list's lines again from [rows], the marks, the search and the folds; then the header and foot. */
    private fun refresh() {
        val kinds = settings.dictionaryKinds
        sections = rows.associate { it.id to sectionOf(it, kinds) }
        val shut = folded
        items.clear()
        for (section in SECTIONS) {
            val all = rows.filter { sections[it.id] == section }
            if (all.isEmpty()) continue
            val shown = all.filter { !(moving && it.id in marked) && matches(it, section) }
            if (query.isNotEmpty() && shown.isEmpty()) continue
            items += Item.Head(section)
            if (moving || query.isNotEmpty() || section !in shut) shown.forEach { items += Item.Dict(it) }
        }
        adapter.notifyDataSetChanged()
        renderChrome()
        renderFoot()
    }

    /** The foot: what the marked rows can have done to them, a move's two ways out, or undo. */
    private fun renderFoot() {
        doneButton = null
        when {
            moving -> {
                val titles = rows.filter { it.id in marked }.joinToString(" · ") { it.title }
                doneButton = foot.show(titles, listOf(
                    Triple(getString(R.string.reader_dict_put_back), false) { endMove(false) },
                    Triple(getString(R.string.reader_dict_done), false) { endMove(true) },
                )).last()
                landing?.let { doneButton?.isEnabled = it.fits }
            }
            marked.isNotEmpty() -> foot.show(null, listOf(
                Triple(getString(R.string.reader_dict_on), false) { switchMarked(true) },
                Triple(getString(R.string.reader_dict_off), false) { switchMarked(false) },
                Triple(getString(R.string.reader_dict_move), false) { beginMove() },
                Triple(getString(R.string.reader_dict_delete_many), true) { deleteMarked() },
            )) { moreForMarked() }
            undoOrder != null -> foot.show(getString(R.string.reader_dict_order_changed), listOf(
                Triple(getString(if (undone) R.string.reader_dict_redo else R.string.reader_dict_undo), false) { undo() },
            ))
            else -> foot.hide()
        }
    }

    /** The rest for the marked rows: to the top or bottom of their sections, and their settings. */
    private fun moreForMarked() {
        val terms = rows.filter { it.id in marked && it.termCount > 0L }
        val one = terms.singleOrNull()
        val said = ArrayList<Pair<String, () -> Unit>>()
        said += getString(R.string.reader_dict_top) to { toEnd(true) }
        said += getString(R.string.reader_dict_bottom) to { toEnd(false) }
        if (terms.isNotEmpty()) {
            said += getString(R.string.reader_dict_kind_many) to { chooseKind(terms.map { it.title }) }
            said += getString(R.string.reader_dict_cards_many) to { chooseCategory(terms.map { it.title }) }
            said += getString(R.string.reader_dict_fold_many) to { chooseFold(terms.map { it.title }) }
        }
        if (one != null) {
            said += getString(R.string.reader_dict_rename) to { askOwn(one.title, ReaderSettings.KEY_DICTIONARY_NAMES, R.string.reader_dict_rename, false) }
            said += getString(R.string.reader_dict_css) to { askOwn(one.title, ReaderSettings.KEY_DICTIONARY_CSS, R.string.reader_dict_css, true) }
        }
        showDialog(MaterialAlertDialogBuilder(this).setItems(said.map { it.first }.toTypedArray()) { _, which -> said[which].second() })
    }

    private class Holder(view: View) : RecyclerView.ViewHolder(view)

    /** One dictionary's row: its mark while marking, title and entries, ADVANCED's cells, its switch. */
    private inner class DictRow(context: Context) : LinearLayout(context) {
        val check = CheckBox(context).apply { isClickable = false; isFocusable = false }
        val title = TextView(context).apply {
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
            maxLines = 1
            ellipsize = TextUtils.TruncateAt.END
        }
        val meta = ListParts.caps(context, "", 11f)
        val cells = LinearLayout(context).apply { orientation = HORIZONTAL; setPadding(0, dp(6f), 0, 0) }
        val use = MaterialSwitch(context)

        init {
            orientation = HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = dp(64f)
            setPadding(dp(16f), dp(8f), dp(12f), dp(8f))
            isClickable = true
            isFocusable = true
            layoutParams = RecyclerView.LayoutParams(MATCH, WRAP)
            addView(check, LayoutParams(WRAP, WRAP).apply { marginEnd = dp(8f) })
            addView(LinearLayout(context).apply {
                orientation = VERTICAL
                addView(title)
                addView(meta, LayoutParams(MATCH, WRAP).apply { topMargin = dp(3f) })
                addView(cells)
            }, LayoutParams(0, WRAP, 1f))
            addView(use, LayoutParams(WRAP, WRAP).apply { marginStart = dp(8f) })
        }
    }

    private val adapter = object : RecyclerView.Adapter<Holder>() {
        override fun getItemCount() = items.size
        override fun getItemViewType(position: Int) = if (items[position] is Item.Head) 0 else 1

        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): Holder {
            // A line made while the list scrolls gets the page's look at the next layout pass,
            // which a scroll alone does not start: one is asked for.
            recycler.post { content.requestLayout() }
            return Holder(if (viewType == 0) ListParts.Heading(this@DictionaryManagerActivity) else DictRow(this@DictionaryManagerActivity))
        }

        override fun onBindViewHolder(holder: Holder, position: Int) {
            when (val item = items[position]) {
                is Item.Head -> bindHead(holder.itemView as ListParts.Heading, item.section)
                is Item.Dict -> bindRow(holder, holder.itemView as DictRow, item.info)
            }
        }
    }

    private fun bindHead(head: ListParts.Heading, section: String) {
        val all = rows.filter { sections[it.id] == section }
        val open = moving || query.isNotEmpty() || section !in folded
        head.open(open)
        head.name.text = sectionName(section)
        head.contentDescription = getString(R.string.reader_dict_fold_section, sectionName(section))
        head.count.text = if (query.isNotEmpty()) getString(R.string.reader_dict_section_found, items.count { it is Item.Dict && sections[it.info.id] == section })
        else getString(R.string.reader_dict_section_on, all.count { it.enabled }, all.size)
        // While marking: Mark all for the section's rows that are shown.
        val marking = marked.isNotEmpty() && !moving
        head.action.visibility = if (marking && open) View.VISIBLE else View.GONE
        head.action.text = getString(R.string.reader_dict_mark_all)
        head.action.setOnClickListener {
            val ids = items.filterIsInstance<Item.Dict>().filter { sections[it.info.id] == section }.map { it.info.id }
            if (ids.all { it in marked }) marked.removeAll(ids.toSet()) else marked.addAll(ids)
            refresh()
        }
        head.setOnClickListener {
            if (moving || query.isNotEmpty()) return@setOnClickListener
            setFolded(section, open)
            refresh()
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun bindRow(holder: Holder, row: DictRow, info: DictionaryInfo) {
        val marking = marked.isNotEmpty() && !moving
        row.check.visibility = if (marking) View.VISIBLE else View.GONE
        row.check.isChecked = info.id in marked
        row.title.text = if (info.id in arrived) newTitle(info.title) else info.title
        row.title.setTextColor(if (info.enabled) ListParts.ink(row) else ListParts.muted(row))
        val own = settings.dictionaryNames.optString(info.title).takeIf { it.isNotEmpty() }
        row.meta.text = listOfNotNull(own?.let { "“$it”" }, getString(R.string.reader_dict_entries, count(info.termCount + info.metaCount + info.kanjiCount)))
            .joinToString(" · ")
        bindCells(row, info)
        row.setBackgroundColor(if (info.id in marked) ListParts.raised(row) else 0)
        row.use.setOnCheckedChangeListener(null)
        row.use.isChecked = info.enabled
        row.use.contentDescription = getString(R.string.reader_dict_enabled, info.title)
        val id = info.id
        row.use.setOnCheckedChangeListener { _, checked ->
            // A marked row's switch turns every marked one, as the desktop's does.
            val ids = if (id in marked) marked.toList() else listOf(id)
            for (one in ids) {
                val at = rows.indexOfFirst { it.id == one }
                if (at >= 0) rows[at] = rows[at].copy(enabled = checked)
            }
            change({ now -> switched(now, ids, checked) }) { store.database.setEnabled(ids, checked) }
            recycler.post { refresh() }
        }
        row.setOnClickListener {
            if (moving) return@setOnClickListener
            if (marked.isNotEmpty()) toggleMark(id) else chooseWhat(info)
        }
        row.setOnLongClickListener {
            if (moving || importing) return@setOnLongClickListener false
            // Marked on release; held on and moved, it is dragged instead (not while searching:
            // the rows in between are not all shown).
            pressed = id
            dragged = false
            if (query.isEmpty()) touch.startDrag(holder) else {
                pressed = null
                toggleMark(id)
            }
            true
        }
    }

    /** ADVANCED's cells: popup category, language category and collapsible, muted where automatic. */
    private fun bindCells(row: DictRow, info: DictionaryInfo) {
        row.cells.removeAllViews()
        if (!advanced || info.termCount == 0L) {
            row.cells.visibility = View.GONE
            return
        }
        row.cells.visibility = View.VISIBLE
        val kind = settings.dictionaryKinds[info.title]
        val chosenCategory = settings.dictionaryCategories[info.title]
        val fold = settings.dictionaryFolds.optString(info.title)
        fun cell(said: String, auto: Boolean, choose: (List<String>) -> Unit) {
            row.cells.addView(ListParts.caps(this, said, 10f).apply {
                setTextColor(if (auto) ListParts.muted(this) else ListParts.ink(this))
                background = android.graphics.drawable.GradientDrawable().apply {
                    cornerRadius = dp(4f).toFloat()
                    setStroke(1, (ListParts.ink(row) and 0x00FFFFFF) or 0x40000000)
                }
                setPadding(dp(6f), dp(4f), dp(6f), dp(4f))
                setOnClickListener {
                    // A marked row's cell sets every marked row with definitions, as the desktop's does.
                    val titles = if (info.id in marked) rows.filter { it.id in marked && it.termCount > 0L }.map { it.title } else listOf(info.title)
                    choose(titles)
                }
            }, LinearLayout.LayoutParams(WRAP, WRAP).apply { marginEnd = dp(6f) })
        }
        cell(kindName(kind ?: automaticKind(info)), kind == null) { chooseKind(it) }
        cell(categoryName(categoryOf(info)), chosenCategory == null) { chooseCategory(it) }
        cell(getString(when (fold) {
            "open" -> R.string.reader_dict_cell_expanded
            "folded" -> R.string.reader_dict_cell_collapsed
            else -> R.string.reader_dict_cell_auto
        }), fold.isEmpty()) { chooseFold(it) }
    }

    private fun toggleMark(id: Long) {
        if (!marked.remove(id)) marked.add(id)
        refresh()
    }

    internal fun unmarkAll() {
        marked.clear()
        refresh()
    }

    /** Every row the list shows, or none if all of them are marked already. */
    private fun markAllShown() {
        val shown = items.filterIsInstance<Item.Dict>().map { it.info.id }
        if (shown.all { it in marked }) marked.removeAll(shown.toSet()) else marked.addAll(shown)
        refresh()
    }

    /**
     * Dragging a row (started by a long press): it follows the finger and the others make room,
     * past a heading too. Let go, it is placed there; into another section, it takes that
     * section's popup category. Not moved, the long press marks it.
     */
    private val dragging = object : ItemTouchHelper.Callback() {
        override fun isLongPressDragEnabled() = false

        override fun getMovementFlags(view: RecyclerView, holder: RecyclerView.ViewHolder): Int =
            if (holder.itemView is DictRow) makeMovementFlags(ItemTouchHelper.UP or ItemTouchHelper.DOWN, 0) else 0

        override fun canDropOver(view: RecyclerView, current: RecyclerView.ViewHolder, target: RecyclerView.ViewHolder) =
            target.bindingAdapterPosition > 0

        override fun onMove(view: RecyclerView, from: RecyclerView.ViewHolder, to: RecyclerView.ViewHolder): Boolean {
            val a = from.bindingAdapterPosition
            val b = to.bindingAdapterPosition
            if (a < 0 || b < 1) return false
            dragged = true
            items.add(b, items.removeAt(a))
            adapter.notifyItemMoved(a, b)
            return true
        }

        override fun onSwiped(holder: RecyclerView.ViewHolder, direction: Int) {}

        override fun onSelectedChanged(holder: RecyclerView.ViewHolder?, actionState: Int) {
            super.onSelectedChanged(holder, actionState)
            if (actionState == ItemTouchHelper.ACTION_STATE_DRAG) holder?.itemView?.apply {
                elevation = dp(6f).toFloat()
                setBackgroundColor(ListParts.raised(this))
            }
        }

        override fun clearView(view: RecyclerView, holder: RecyclerView.ViewHolder) {
            super.clearView(view, holder)
            holder.itemView.elevation = 0f
            val id = pressed ?: return
            pressed = null
            recycler.post {
                if (dragged) dropped(id) else toggleMark(id)
                dragged = false
            }
        }
    }

    /** A dragged row let go: its section and the row before it, from the list as it now is. */
    private fun dropped(id: Long) {
        val at = items.indexOfFirst { it is Item.Dict && it.info.id == id }
        val info = rows.firstOrNull { it.id == id }
        if (at < 0 || info == null) return refresh()
        var section: String? = null
        var after: Long? = null
        for (i in at - 1 downTo 0) {
            when (val one = items[i]) {
                is Item.Head -> { section = one.section; break }
                is Item.Dict -> if (after == null) after = one.info.id
            }
        }
        var before: Long? = null
        if (after == null) for (i in at + 1 until items.size) {
            when (val one = items[i]) {
                is Item.Head -> break
                is Item.Dict -> { before = one.info.id; break }
            }
        }
        // A frequency or pitch list stays in its section, and a dictionary with entries stays out of it.
        if (section == null || (section == EXTRA) != (sections[id] == EXTRA)) return refresh()
        place(listOf(id), section, after, before)
    }

    /**
     * [ids] into [section], after [after] (else before [before], else first): a dictionary that
     * comes from another section takes this one's popup category. The order is written section
     * after section, as the list shows it; the order before, and the categories, kept for undo.
     */
    private fun place(ids: List<Long>, section: String, after: Long?, before: Long?) {
        val order = rows.map { it.id }
        val kindsBefore = settings.preferences.getString(ReaderSettings.KEY_DICTIONARY_KINDS, null)
        var kinds = kindsBefore
        if (section != EXTRA) for (info in rows.filter { it.id in ids && sections[it.id] != section }) {
            kinds = DictionaryKinds.with(DictionaryKinds.parse(kinds), info.title, section.takeIf { it != automaticKind(info) })
        }
        if (kinds != kindsBefore) settings.preferences.edit().putString(ReaderSettings.KEY_DICTIONARY_KINDS, kinds).apply()
        val moved = rows.filter { it.id in ids }
        val rest = rows.filter { it.id !in ids }
        val bySection = SECTIONS.associateWith { s -> rest.filter { sections[it.id] == s }.toMutableList() }
        val into = bySection.getValue(section)
        val index = when {
            after != null -> into.indexOfFirst { it.id == after } + 1
            before != null -> into.indexOfFirst { it.id == before }.coerceAtLeast(0)
            else -> 0
        }
        into.addAll(index.coerceIn(0, into.size), moved)
        val next = SECTIONS.flatMap { bySection.getValue(it) }.map { it.id }
        setFolded(section, false)
        applyOrder(next)
        if (next != order || kinds != kindsBefore) saveOrder(next, order, kindsChanged(kindsBefore, kinds)) else refresh()
    }

    private fun setupInstalled() = rows.map {
        DictionarySetup.Installed(it.id, it.title, it.revision, it.enabled, it.scope.isNotEmpty())
    }

    /** The recommended dictionaries' button: there while either is not installed, with what it downloads and how much. */
    private fun showRecommended() {
        val missing = RecommendedDictionaries.missing(rows.map { it.title })
        // Not beside the import's card: on a phone held sideways the two would leave the list no room.
        val hidden = missing.isEmpty() || importCard.visibility == View.VISIBLE
        recommendedBox.visibility = if (hidden) View.GONE else View.VISIBLE
        if (missing.isEmpty()) return
        val megabytes = RecommendedDictionaries.megabytes(missing)
        if (missing.size == 1) {
            val one = missing[0]
            recommendedButton.text = getString(R.string.reader_dict_recommended_one, one.name, megabytes)
            recommendedNote.text = getString(R.string.reader_dict_recommended_note_one, "${one.name} (${one.kind})")
        } else {
            recommendedButton.text = getString(R.string.reader_dict_recommended, megabytes)
            recommendedNote.text = getString(R.string.reader_dict_recommended_note, missing.joinToString(" and ") { "${it.name} (${it.kind})" })
        }
        recommendedButton.isEnabled = !importing
    }

    /**
     * Downloads the recommended dictionaries that are not installed, one after the other, then
     * imports them as files chosen by hand are and deletes the downloads. A download that fails
     * says why (no connection, no space) on the card, with Try again; what came before it is
     * imported all the same.
     */
    internal fun downloadRecommended(all: List<RecommendedDictionaries.Entry> = RecommendedDictionaries.ALL) {
        if (importing) return
        offered = all
        cancelled.set(false)
        downloadProblem = null
        setImporting(true)
        status.text = ""
        importHead.text = getString(R.string.reader_dict_download_count, 1, all.size)
        importName.text = all.firstOrNull()?.name.orEmpty()
        importBar.isIndeterminate = false
        importBar.setProgressCompat(0, false)
        importBar.visibility = View.VISIBLE
        importDetail.visibility = View.GONE
        importOk.visibility = View.GONE
        importRetry.visibility = View.GONE
        importCard.visibility = View.VISIBLE
        showRecommended()
        kotlin.concurrent.thread(name = "DictionaryDownload") {
            val folder = File(cacheDir, "reader/download")
            val files = ArrayList<File>()
            var failed: RecommendedDictionaries.Entry? = null
            var problem: String? = null
            var wanted: List<RecommendedDictionaries.Entry> = emptyList()
            try {
                wanted = RecommendedDictionaries.missing(store.database.dictionaries().map { it.title }, all)
                folder.deleteRecursively()
                folder.mkdirs()
                val megabyte = 1024L * 1024
                val needed = wanted.sumOf { it.spaceBytes }
                if (wanted.isNotEmpty() && folder.usableSpace < needed) {
                    failed = wanted[0]
                    problem = getString(R.string.reader_dict_download_no_space, (needed / megabyte).toInt())
                }
                for ((index, entry) in wanted.withIndex()) {
                    if (problem != null || cancelled.get()) break
                    try {
                        val file = File(folder, entry.file)
                        RecommendedDictionaries.downloader(entry.url, file, { !cancelled.get() }) { got, whole ->
                            val size = if (whole > 0) whole else maxOf(entry.downloadBytes, got)
                            runOnUiThread {
                                if (isDestroyed) return@runOnUiThread
                                importHead.text = getString(R.string.reader_dict_download_count, index + 1, wanted.size)
                                importName.text = getString(
                                    R.string.reader_dict_download_size, entry.name,
                                    (got / megabyte).toInt(), ((size + megabyte - 1) / megabyte).toInt()
                                )
                                val share = (index + got.toDouble() / size.coerceAtLeast(1)) / wanted.size
                                importBar.setProgressCompat((share * 1000).toInt().coerceIn(0, 1000), true)
                            }
                        }
                        files += file
                    } catch (_: RecommendedDictionaries.Cancelled) {
                        break
                    } catch (e: RecommendedDictionaries.DownloadException) {
                        failed = entry
                        problem = when (e.problem) {
                            RecommendedDictionaries.Problem.NO_CONNECTION -> getString(R.string.reader_dict_download_no_connection)
                            RecommendedDictionaries.Problem.NO_SPACE -> getString(R.string.reader_dict_download_no_space, (needed / megabyte).toInt())
                            RecommendedDictionaries.Problem.REFUSED -> getString(R.string.reader_dict_download_refused, e.message ?: "")
                            RecommendedDictionaries.Problem.OTHER -> {
                                ReaderLog.warning("recommended dictionary download failed (${entry.name}): ${e.message ?: e.javaClass.simpleName}")
                                getString(R.string.reader_dict_download_other)
                            }
                        }
                    }
                }
            } catch (e: Exception) {
                ReaderLog.warning("recommended dictionary download failed: ${e.message ?: e.javaClass.simpleName}")
                problem = getString(R.string.reader_dict_download_other)
            }
            val said = problem?.let { why -> failed?.let { getString(R.string.reader_dict_download_failed, it.name) + "\n" + why } ?: why }
            runOnUiThread {
                if (isDestroyed) {
                    folder.deleteRecursively()
                    return@runOnUiThread
                }
                setImporting(false)
                when {
                    cancelled.get() -> {
                        folder.deleteRecursively()
                        finishDownload(R.string.reader_dict_download_cancelled, getString(R.string.reader_dict_import_nothing), "", retry = false)
                    }
                    files.isEmpty() && said != null -> {
                        folder.deleteRecursively()
                        finishDownload(R.string.reader_dict_download_failed_head, said.substringBefore('\n'), said.substringAfter('\n', ""), retry = true)
                    }
                    files.isEmpty() -> {
                        // Nothing was missing: both are installed.
                        importCard.visibility = View.GONE
                        showRecommended()
                        status.text = getString(R.string.reader_dict_recommended_installed)
                    }
                    else -> {
                        downloadProblem = said?.replace('\n', ' ')
                        import(files.map { Uri.fromFile(it) }) { folder.deleteRecursively() }
                    }
                }
            }
        }
    }

    private fun finishDownload(head: Int, said: String, detail: String, retry: Boolean) {
        importHead.setText(head)
        importName.text = said
        importBar.visibility = View.GONE
        importDetail.text = detail
        importDetail.visibility = if (detail.isEmpty()) View.GONE else View.VISIBLE
        importRetry.visibility = if (retry) View.VISIBLE else View.GONE
        importOk.visibility = View.VISIBLE
        importCard.visibility = View.VISIBLE
        showRecommended()
        importCard.announceForAccessibility(listOf(said, detail).filter { it.isNotEmpty() }.joinToString(". "))
    }

    private fun exportSetup(uri: Uri) {
        val installed = setupInstalled()
        val kinds = settings.dictionaryKinds
        val categories = settings.dictionaryCategories
        val folds = settings.dictionaryFolds
        val names = settings.dictionaryNames
        val css = settings.dictionaryCss
        val text = DictionarySetup.write(installed, { title ->
            DictionarySetup.Own(
                kind = kinds[title], fold = folds.optString(title).takeIf { it.isNotEmpty() },
                name = names.optString(title).takeIf { it.isNotEmpty() }, css = css.optString(title).takeIf { it.isNotEmpty() },
                category = categories[title],
            )
        }, java.time.Instant.now().toString())
        val count = installed.count { !it.names }
        submit {
            val said = runCatching {
                contentResolver.openOutputStream(uri, "wt")!!.use { it.write(text.toByteArray()) }
                if (count == 1) getString(R.string.reader_dict_setup_exported_one)
                else getString(R.string.reader_dict_setup_exported, count)
            }.getOrElse { getString(R.string.reader_dict_setup_failed, it.message ?: it.javaClass.simpleName) }
            runOnUiThread { if (!isFinishing && !isDestroyed) status.text = said }
        }
    }

    private fun importSetup(uri: Uri) {
        if (importing || moving) return
        val installed = setupInstalled()
        val before = rows.map { it.id }
        submit {
            val text = runCatching { contentResolver.openInputStream(uri)!!.use { it.readBytes().toString(Charsets.UTF_8) } }.getOrElse {
                val failed = getString(R.string.reader_dict_setup_failed, it.message ?: it.javaClass.simpleName)
                runOnUiThread { if (!isFinishing && !isDestroyed) status.text = failed }
                return@submit
            }
            if (cancelled.get() || isFinishing || isDestroyed) return@submit
            val plan = DictionarySetup.read(text, installed)
            when (plan.problem) {
                DictionarySetup.Problem.NOT_A_SETUP, DictionarySetup.Problem.EMPTY -> {
                    val bad = getString(R.string.reader_dict_setup_not_file)
                    runOnUiThread { if (!isFinishing && !isDestroyed) status.text = bad }
                    return@submit
                }
                DictionarySetup.Problem.NONE_INSTALLED -> {
                    val none = getString(R.string.reader_dict_setup_none_installed)
                    runOnUiThread { if (!isFinishing && !isDestroyed) status.text = none }
                    return@submit
                }
                null -> {}
            }
            // The settings by title first, then the order (kept for undo) and on or off.
            val p = settings.preferences
            val now = DictionarySetup.Texts(
                p.getString(ReaderSettings.KEY_DICTIONARY_KINDS, null), p.getString(ReaderSettings.KEY_DICTIONARY_CATEGORIES, null),
                p.getString(ReaderSettings.KEY_DICTIONARY_FOLDS, null), p.getString(ReaderSettings.KEY_DICTIONARY_NAMES, null),
                p.getString(ReaderSettings.KEY_DICTIONARY_CSS, null),
            )
            val next = DictionarySetup.applied(now, plan.settings)
            p.edit()
                .putString(ReaderSettings.KEY_DICTIONARY_KINDS, next.kinds)
                .putString(ReaderSettings.KEY_DICTIONARY_CATEGORIES, next.categories)
                .putString(ReaderSettings.KEY_DICTIONARY_FOLDS, next.folds)
                .putString(ReaderSettings.KEY_DICTIONARY_NAMES, next.names)
                .putString(ReaderSettings.KEY_DICTIONARY_CSS, next.css)
                .apply()
            val on = plan.settings.filter { it.enabled }.map { it.id }
            val off = plan.settings.filter { !it.enabled }.map { it.id }
            val said = listOfNotNull(
                if (plan.settings.size == 1) getString(R.string.reader_dict_setup_imported_one)
                else getString(R.string.reader_dict_setup_imported, plan.settings.size),
                plan.missing.size.takeIf { it > 0 }?.let { getString(R.string.reader_dict_setup_missing, it) },
                plan.left.takeIf { it > 0 }?.let { getString(R.string.reader_dict_setup_left, it) },
            ).joinToString(" · ")
            if (plan.order != before) store.database.setOrder(plan.order)
            if (on.isNotEmpty()) store.database.setEnabled(on, true)
            if (off.isNotEmpty()) store.database.setEnabled(off, false)
            loadNow()
            runOnUiThread {
                if (isFinishing || isDestroyed) return@runOnUiThread
                if (plan.order != before) {
                    undoOrder = before
                    undoKinds = emptyMap()
                    undone = false
                    renderFoot()
                }
                status.text = said
            }
        }
    }

    /**
     * Writes [order], keeping [before] for undo, and [kindsBefore]: the popup categories this move
     * changed, as they were. Undo puts back those and no other dictionary's category.
     */
    private fun saveOrder(order: List<Long>, before: List<Long>, kindsBefore: Map<String, String?> = emptyMap()) {
        undoOrder = before
        undoKinds = kindsBefore
        undone = false
        writeOrder(order)
        refresh()
    }

    /** Writes [order]. When the library cannot save it, the order shown goes back and undo is forgotten. */
    private fun writeOrder(order: List<Long>) = submit {
        store.database.setOrder(order)
        val now = store.database.dictionaries()
        if (ordered(now, order)) return@submit
        runOnUiThread {
            if (isDestroyed) return@runOnUiThread
            undoOrder = null
            undoKinds = emptyMap()
            undone = false
            render(now)
            status.text = NOT_SAVED
        }
    }

    private fun applyOrder(order: List<Long>) {
        val byId = rows.associateBy { it.id }
        val next = order.mapNotNull { byId[it] }
        rows.clear()
        rows.addAll(next)
        refresh()
    }

    private fun undo() {
        val back = undoOrder ?: return
        // Only the categories the move changed go back; one set since for another dictionary stays.
        val kindsNow = settings.preferences.getString(ReaderSettings.KEY_DICTIONARY_KINDS, null)
        val forRedo = undoKinds.keys.associateWith { DictionaryKinds.parse(kindsNow)[it] }
        if (undoKinds.isNotEmpty()) {
            settings.preferences.edit().putString(ReaderSettings.KEY_DICTIONARY_KINDS, kindsRestored(kindsNow, undoKinds)).apply()
        }
        undoOrder = rows.map { it.id }
        undoKinds = forRedo
        undone = !undone
        applyOrder(back)
        writeOrder(back)
    }

    private fun switchMarked(on: Boolean) {
        val ids = marked.toList()
        change({ now -> switched(now, ids, on) }) { store.database.setEnabled(ids, on) }
    }

    /** The marked rows to the top or the bottom of their own sections. */
    private fun toEnd(top: Boolean) {
        val before = rows.map { it.id }
        val order = SECTIONS.flatMap { s ->
            val all = rows.filter { sections[it.id] == s }
            val them = all.filter { it.id in marked }
            val rest = all.filter { it.id !in marked }
            if (top) them + rest else rest + them
        }.map { it.id }
        marked.clear()
        if (order == before) return refresh()
        applyOrder(order)
        saveOrder(order, before)
    }

    private fun deleteMarked() {
        val ids = marked.toList()
        showDialog(
            MaterialAlertDialogBuilder(this)
                .setMessage(resources.getQuantityString(R.plurals.reader_dict_delete_many_confirm, ids.size, ids.size))
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.reader_dict_delete) { _, _ ->
                    marked.clear()
                    change({ now -> now.none { it.id in ids } }) { store.database.delete(ids) }
                }
        )
    }

    /** The popup category of [titles]: automatic, or one kind. */
    private fun chooseKind(titles: List<String>) {
        val values = listOf<String?>(null) + DictionaryKinds.ALL
        val names = values.map { if (it == null) getString(R.string.reader_dict_auto) else kindName(it) }
        showDialog(
            MaterialAlertDialogBuilder(this)
                .setTitle(R.string.reader_dict_kind)
                .setItems(names.toTypedArray()) { _, which ->
                    var text = settings.preferences.getString(ReaderSettings.KEY_DICTIONARY_KINDS, null)
                    for (title in titles) text = DictionaryKinds.with(DictionaryKinds.parse(text), title, values[which])
                    settings.preferences.edit().putString(ReaderSettings.KEY_DICTIONARY_KINDS, text).apply()
                    reload()
                }
                .setNegativeButton(android.R.string.cancel, null)
        )
    }

    /** One dictionary's own name in the popup, or its own CSS: typed, and nothing typed takes it away. */
    private fun askOwn(title: String, key: String, heading: Int, css: Boolean) {
        val all = runCatching { org.json.JSONObject(settings.preferences.getString(key, null) ?: "{}") }.getOrDefault(org.json.JSONObject())
        val field = android.widget.EditText(this).apply {
            setText(all.optString(title))
            if (css) {
                inputType = android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_FLAG_MULTI_LINE or
                    android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
                minLines = 5
                typeface = android.graphics.Typeface.MONOSPACE
                hint = ".gloss-sc-ul { list-style: none; }"
            } else {
                setSingleLine()
                hint = title
            }
        }
        val pad = (20 * resources.displayMetrics.density).toInt()
        val box = android.widget.FrameLayout(this).apply { setPadding(pad, pad / 2, pad, 0); addView(field) }
        showDialog(
            MaterialAlertDialogBuilder(this)
                .setTitle(heading)
                .setView(box)
                .setPositiveButton(android.R.string.ok) { _, _ ->
                    val text = field.text.toString().trim()
                    if (text.isEmpty() || (!css && text == title)) all.remove(title) else all.put(title, text)
                    settings.preferences.edit().putString(key, all.toString()).apply()
                    reload()
                }
                .setNegativeButton(android.R.string.cancel, null)
        )
    }

    /** Whether [titles] are open in the popup: automatic, always, never. */
    private fun chooseFold(titles: List<String>) {
        val values = listOf<String?>(null, "open", "folded")
        val names = arrayOf(
            getString(R.string.reader_dict_auto), getString(R.string.reader_dict_fold_open), getString(R.string.reader_dict_fold_folded)
        )
        showDialog(
            MaterialAlertDialogBuilder(this)
                .setTitle(R.string.reader_dict_fold)
                .setItems(names) { _, which ->
                    val folds = settings.dictionaryFolds
                    for (title in titles) if (values[which] == null) folds.remove(title) else folds.put(title, values[which])
                    settings.preferences.edit().putString(ReaderSettings.KEY_DICTIONARY_FOLDS, folds.toString()).apply()
                    reload()
                }
                .setNegativeButton(android.R.string.cancel, null)
        )
    }

    /** What [titles] are on Anki cards: automatic, or one category. */
    private fun chooseCategory(titles: List<String>) {
        val values = listOf<String?>(null) + DictionaryCategories.ALL
        val names = values.map { if (it == null) getString(R.string.reader_dict_auto) else categoryName(it) }
        showDialog(
            MaterialAlertDialogBuilder(this)
                .setTitle(R.string.reader_dict_cards)
                .setItems(names.toTypedArray()) { _, which ->
                    var text = settings.preferences.getString(ReaderSettings.KEY_DICTIONARY_CATEGORIES, null)
                    for (title in titles) text = DictionaryCategories.with(DictionaryCategories.parse(text), title, values[which])
                    settings.preferences.edit().putString(ReaderSettings.KEY_DICTIONARY_CATEGORIES, text).apply()
                    reload()
                }
                .setNegativeButton(android.R.string.cancel, null)
        )
    }

    // ---- Move…: the landing line ----

    /** Where a move would put the rows: a section, the row before them (null: first), and whether they may go there. */
    private data class Landing(val section: String, val after: Long?, val fits: Boolean)

    /**
     * Move…: the marked rows leave the list for the foot, every section opens, and the list scrolls
     * under a line across it that says where they will land. Done places them there; the X or
     * Back puts everything back.
     */
    internal fun beginMove() {
        if (marked.isEmpty() || importing) return
        if (search.isOpen) {
            search.close()
            query = ""
        }
        moving = true
        movingFrom = rows.map { it.id }
        refresh()
        line.visibility = View.VISIBLE
        lineLabel.visibility = View.VISIBLE
        recycler.post {
            val at = lineAt()
            recycler.setPadding(0, at, 0, (recycler.height - at).coerceAtLeast(0))
            // Start where the first of them was.
            val first = rows.firstOrNull { it.id in marked }?.let { sections[it.id] }
            val start = items.indexOfFirst { it is Item.Head && it.section == first }.coerceAtLeast(0)
            (recycler.layoutManager as LinearLayoutManager).scrollToPositionWithOffset(start + 1, 0)
            recycler.post { showLanding() }
        }
    }

    private fun lineAt() = (recycler.height * 0.4f).toInt()

    /** The gap nearest the line, said on its label; Done only where the rows may go. */
    private fun showLanding() {
        val at = lineAt()
        line.translationY = at.toFloat() - dp(1f)
        var best = -1
        var distance = Int.MAX_VALUE
        for (i in 0 until recycler.childCount) {
            val child = recycler.getChildAt(i)
            val position = recycler.getChildAdapterPosition(child)
            if (position < 0) continue
            val top = kotlin.math.abs(child.top - at)
            if (top < distance) { best = position; distance = top }
            if (position == items.size - 1) {
                val bottom = kotlin.math.abs(child.bottom - at)
                if (bottom < distance) { best = items.size; distance = bottom }
            }
        }
        if (best < 0 || items.isEmpty()) return
        val gap = best.coerceIn(1, items.size)
        val section: String
        val after: Long?
        when (val before = items[gap - 1]) {
            is Item.Head -> { section = before.section; after = null }
            is Item.Dict -> { section = sections.getValue(before.info.id); after = before.info.id }
        }
        val movingExtra = rows.filter { it.id in marked }.map { sections[it.id] == EXTRA }.distinct()
        val fits = movingExtra.size == 1 && movingExtra[0] == (section == EXTRA)
        landing = Landing(section, after, fits)
        lineLabel.text = when {
            !fits -> getString(R.string.reader_dict_lands_not, sectionName(section))
            after != null -> getString(R.string.reader_dict_lands_after, rows.first { it.id == after }.title)
            // First in its section: before the row there, or only the section's name where it has none.
            else -> (items.getOrNull(gap) as? Item.Dict)?.let { getString(R.string.reader_dict_lands_before, it.info.title) }
                ?: getString(R.string.reader_dict_lands_in, sectionName(section))
        }
        lineLabel.post { lineLabel.translationY = at.toFloat() - lineLabel.height - dp(2f) }
        doneButton?.isEnabled = fits
    }

    private fun hideLanding() {
        line.visibility = View.GONE
        lineLabel.visibility = View.GONE
        landing = null
        recycler.setPadding(0, 0, 0, 0)
    }

    internal fun endMove(keep: Boolean) {
        if (!moving) return
        val target = landing
        moving = false
        hideLanding()
        if (keep && target != null && target.fits) {
            val ids = rows.filter { it.id in marked }.map { it.id }
            marked.clear()
            place(ids, target.section, target.after, null)
        } else {
            refresh()
        }
    }

    /** For a test: the move's landing line put on the gap after [after] in [section] (null: first). */
    internal fun landAt(section: String, after: Long?) {
        landing = Landing(section, after, true)
        doneButton?.isEnabled = true
    }

    private fun kindName(kind: String): String = getString(
        when (kind) {
            DictionaryKinds.GRAMMAR -> R.string.reader_dict_kind_grammar
            DictionaryKinds.KANJI -> R.string.reader_dict_kind_kanji
            DictionaryKinds.NAME -> R.string.reader_dict_kind_name
            else -> R.string.reader_dict_kind_word
        }
    )

    private fun automaticKind(info: DictionaryInfo): String = when {
        info.scope.isNotEmpty() -> DictionaryKinds.NAME
        info.kanjiCount > 0L && info.termCount == 0L -> DictionaryKinds.KANJI
        else -> DictionaryKinds.ofTitle(info.title) ?: DictionaryKinds.WORD
    }

    /** Returns the popup tab kind for [info], using the configured override or auto-detection. */
    private fun kindOf(info: DictionaryInfo): String =
        settings.dictionaryKinds[info.title] ?: automaticKind(info)

    /** What [info] is, in a word: the kind of its entries, or a list of frequencies or pitch accents. */
    private fun typeName(info: DictionaryInfo): String =
        if (info.termCount == 0L && info.kanjiCount == 0L) getString(R.string.reader_dict_type_extra) else kindName(kindOf(info))

    private fun count(number: Long): String = java.text.NumberFormat.getIntegerInstance().format(number)

    private fun categoryName(category: String?): String = getString(
        when (category) {
            DictionaryCategories.MONOLINGUAL -> R.string.reader_dict_cards_monolingual
            DictionaryCategories.BILINGUAL -> R.string.reader_dict_cards_bilingual
            DictionaryCategories.EXCLUDE -> R.string.reader_dict_cards_exclude
            else -> R.string.reader_dict_cards_none
        }
    )

    /** Returns the Anki card category for [info] (configured override or inferred), or null if none. */
    private fun categoryOf(info: DictionaryInfo): String? = when {
        info.termCount == 0L -> null
        info.scope.isNotEmpty() -> settings.dictionaryCategories[info.title].takeIf { it != DictionaryCategories.NONE }
        else -> DictionaryCategories.of(info.title, settings.dictionaryCategories)
    }

    /**
     * One sheet for a dictionary, from a tap on its name: who made it and its revision, its
     * popup tab, what it is on Anki cards, and its own card marker, which a tap copies. A choice
     * is kept at once; the sheet stays open for the next.
     */
    private fun chooseWhat(info: DictionaryInfo) {
        val sheet = BottomSheetDialog(this)
        val column = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(20f), dp(18f), dp(20f), dp(22f))
        }
        column.addView(heading(info.title))
        listOf(info.author, info.revision).filter { it.isNotBlank() }.joinToString(" · ").takeIf { it.isNotEmpty() }
            ?.let { column.addView(note(it)) }
        column.addView(note(listOfNotNull(
            info.termCount.takeIf { it > 0L }?.let { getString(R.string.reader_dict_terms, count(it)) },
            info.kanjiCount.takeIf { it > 0L }?.let { getString(R.string.reader_dict_kanji_count, it) },
            info.metaCount.takeIf { it > 0L }?.let { getString(R.string.reader_dict_extra, count(it)) }
        ).joinToString(" · ")))

        fun choices(label: Int, names: List<String>, chosen: Int, pick: (Int) -> Unit) {
            column.addView(spacer(14f))
            column.addView(note(getString(label)))
            val group = ChipGroup(this).apply {
                isSingleSelection = true
                isSelectionRequired = true
            }
            names.forEachIndexed { index, name ->
                group.addView(Chip(this).apply {
                    id = View.generateViewId()
                    text = name
                    isCheckable = true
                    isChecked = index == chosen
                    setOnClickListener { pick(index); reload() }
                })
            }
            column.addView(group)
        }

        val kinds = settings.dictionaryKinds
        val kindValues = listOf<String?>(null) + DictionaryKinds.ALL
        // A list of frequencies or pitch accents is in no tab.
        if (info.termCount > 0L || info.kanjiCount > 0L) choices(
            R.string.reader_dict_kind,
            kindValues.map { if (it == null) getString(R.string.reader_dict_kind_auto, kindName(automaticKind(info))) else kindName(it) },
            kindValues.indexOf(kinds[info.title])
        ) { which ->
            settings.preferences.edit()
                .putString(ReaderSettings.KEY_DICTIONARY_KINDS, DictionaryKinds.with(settings.dictionaryKinds, info.title, kindValues[which]))
                .apply()
        }

        // What it is on cards and its marker: with ADVANCED, for a dictionary with definitions.
        if (info.termCount > 0L && advanced) {
        val categories = settings.dictionaryCategories
        val byTitle = if (info.scope.isEmpty()) DictionaryCategories.ofTitle(info.title) else null
        val categoryValues = listOf<String?>(null) + DictionaryCategories.ALL
        choices(
            R.string.reader_dict_cards,
            categoryValues.map { if (it == null) getString(R.string.reader_dict_kind_auto, categoryName(byTitle)) else categoryName(it) },
            categoryValues.indexOf(categories[info.title])
        ) { which ->
            settings.preferences.edit()
                .putString(
                    ReaderSettings.KEY_DICTIONARY_CATEGORIES,
                    DictionaryCategories.with(settings.dictionaryCategories, info.title, categoryValues[which])
                )
                .apply()
        }

        val marker = CardBuilder.singleGlossaryMarker(info.title)
        if (marker.isNotEmpty()) {
            column.addView(spacer(14f))
            column.addView(note(getString(R.string.reader_dict_marker)))
            column.addView(body("{$marker}").apply {
                setTextColor(MaterialColors.getColor(this, com.google.android.material.R.attr.colorPrimary))
                setPadding(0, dp(6f), 0, dp(6f))
                setOnClickListener {
                    val clipboard = getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
                    clipboard.setPrimaryClip(ClipData.newPlainText(marker, "{$marker}"))
                    Toast.makeText(this@DictionaryManagerActivity, R.string.reader_dict_marker_copied, Toast.LENGTH_SHORT).show()
                }
            })
        }
        }
        if (info.termCount > 0L && advanced) {
            val foldValues = listOf<String?>(null, "open", "folded")
            choices(
                R.string.reader_dict_fold,
                listOf(getString(R.string.reader_dict_auto), getString(R.string.reader_dict_fold_open), getString(R.string.reader_dict_fold_folded)),
                foldValues.indexOf(settings.dictionaryFolds.optString(info.title).takeIf { it.isNotEmpty() })
            ) { which ->
                val folds = settings.dictionaryFolds
                if (foldValues[which] == null) folds.remove(info.title) else folds.put(info.title, foldValues[which])
                settings.preferences.edit().putString(ReaderSettings.KEY_DICTIONARY_FOLDS, folds.toString()).apply()
            }
        }
        // Its own name and CSS (with ADVANCED), and Delete…, at the sheet's foot.
        column.addView(spacer(10f))
        if (info.termCount > 0L && advanced) {
            column.addView(ListParts.flat(this, getString(R.string.reader_dict_rename)) {
                sheet.dismiss()
                askOwn(info.title, ReaderSettings.KEY_DICTIONARY_NAMES, R.string.reader_dict_rename, false)
            }, LinearLayout.LayoutParams(WRAP, dp(44f)))
            column.addView(ListParts.flat(this, getString(R.string.reader_dict_css)) {
                sheet.dismiss()
                askOwn(info.title, ReaderSettings.KEY_DICTIONARY_CSS, R.string.reader_dict_css, true)
            }, LinearLayout.LayoutParams(WRAP, dp(44f)))
        }
        column.addView(ListParts.flat(this, getString(if (info.id in marked) R.string.reader_dict_unmark_one else R.string.reader_dict_mark_one)) {
            sheet.dismiss()
            toggleMark(info.id)
        }, LinearLayout.LayoutParams(WRAP, dp(44f)))
        column.addView(ListParts.flat(this, getString(R.string.reader_dict_delete_many)) {
            sheet.dismiss()
            confirmDelete(info)
        }.apply { setTextColor(ListParts.accent(this)) }, LinearLayout.LayoutParams(WRAP, dp(44f)))
        sheet.setContentView(android.widget.ScrollView(this).apply { addView(column) })
        // Open in full on a wide screen in landscape, where a half sheet would hide the choices.
        sheet.behavior.state = BottomSheetBehavior.STATE_EXPANDED
        sheet.behavior.skipCollapsed = true
        showDialog(sheet)
    }

    private fun confirmDelete(info: DictionaryInfo) {
        showDialog(
            MaterialAlertDialogBuilder(this)
                .setMessage(getString(R.string.reader_dict_delete_confirm, info.title))
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.reader_dict_delete) { _, _ ->
                    change({ now -> now.none { it.id == info.id } }) { store.database.delete(info.id) }
                }
        )
    }

    /** Imports [uris]; [finished] is told which of them are in the store afterwards (imported, or already there). */
    internal fun import(uris: List<Uri>, finished: (Set<Uri>) -> Unit = {}) {
        if (importing) return
        cancelled.set(false)
        setImporting(true)
        beforeImport = rows.map { it.id }.toSet()
        arrived.clear()
        status.text = ""
        openImportCard(uris.size)
        submit {
            val problems = ArrayList<String>()
            val done = HashSet<Uri>()
            var imported = 0
            var already = 0
            var updateLinksAdded = 0
            var last: DictionaryImporter.Result? = null
            val importer = DictionaryImporter(store.database)
            val folder = File(cacheDir, "reader/import").apply { mkdirs() }
            // A few files at a time with the engine (DictionaryImporter.sideBySide), the library
            // keeping the order they were given in: a file whose dictionary is written gives its
            // place to the next file and waits until every file before it is done.
            val places = java.util.concurrent.Semaphore(if (store.database.onEngine) DictionaryImporter.sideBySide(this) else 1)
            val lock = Object()
            val over = BooleanArray(uris.size)
            val going = java.util.TreeSet<Int>()
            val threads = ArrayList<Thread>()
            for ((index, uri) in uris.withIndex()) {
                places.acquire()
                if (cancelled.get()) {
                    places.release()
                    break
                }
                synchronized(lock) { going.add(index) }
                threads += kotlin.concurrent.thread(name = "DictionaryImport-$index") {
                    val holds = java.util.concurrent.atomic.AtomicBoolean(true)
                    fun giveUp() {
                        if (holds.getAndSet(false)) places.release()
                    }
                    // The card shows the earliest file still going.
                    fun shown(title: String, part: Int, whole: Int) {
                        if (synchronized(lock) { going.firstOrNull() } == index) progress(index, uris.size, title, part, whole)
                    }
                    var copy: File? = null
                    try {
                        copy = File.createTempFile("dict-", ".zip", folder)
                        shown(getString(R.string.reader_dict_import_reading), 0, 0)
                        (contentResolver.openInputStream(uri) ?: throw java.io.IOException("Couldn't open file")).use { input ->
                            copy.outputStream().use { input.copyTo(it) }
                        }
                        if (!cancelled.get()) {
                            val result = importer.import(
                                copy,
                                progress = { part, whole, title -> shown(title, part, whole) },
                                keepGoing = { !cancelled.get() },
                                beforeJoin = {
                                    giveUp()
                                    synchronized(lock) {
                                        while ((0 until index).any { !over[it] }) lock.wait()
                                    }
                                }
                            )
                            // In the list at once, marked New.
                            val now = store.database.dictionaries()
                            synchronized(lock) {
                                imported++
                                last = result
                                done.add(uri)
                            }
                            runOnUiThread { if (!isDestroyed) arrive(now) }
                        }
                    } catch (e: DictionaryImporter.ImportException) {
                        // One that is there already (from another file of it) counts as done.
                        if (!cancelled.get()) synchronized(lock) {
                            if (e.alreadyThere) {
                                done.add(uri)
                                already++
                                if (e.updateAddressAdded) updateLinksAdded++
                            } else {
                                problems.add(getString(R.string.reader_dict_failed, e.message ?: e.javaClass.simpleName))
                            }
                        }
                    } catch (e: Exception) {
                        if (!cancelled.get()) synchronized(lock) {
                            problems.add(getString(R.string.reader_dict_failed, e.message ?: e.javaClass.simpleName))
                        }
                    } finally {
                        copy?.delete()
                        synchronized(lock) {
                            over[index] = true
                            going.remove(index)
                            lock.notifyAll()
                        }
                        giveUp()
                    }
                }
            }
            // A file never started (the import cancelled) keeps no later one waiting.
            synchronized(lock) {
                for (index in uris.indices) if (index !in going) over[index] = true
                lock.notifyAll()
            }
            threads.forEach { it.join() }
            val dictionaries = store.database.dictionaries()
            // The library's index of every dictionary, once the batch is over (the engine's).
            if (done.isNotEmpty()) runCatching { store.database.compact() }
            finished(done)
            val said = ArrayList<String>()
            val one = last
            when {
                imported == 1 && uris.size == 1 && one != null ->
                    said.add(getString(R.string.reader_dict_import_one, one.title, numbers.format(one.terms + one.metas + one.kanji)))
                imported == 1 -> said.add(getString(R.string.reader_dict_import_single))
                imported > 1 -> said.add(getString(R.string.reader_dict_import_many, imported))
            }
            if (already > 0) said.add(getString(R.string.reader_dict_import_already, already))
            if (updateLinksAdded > 0) {
                said.add(resources.getQuantityString(R.plurals.reader_dict_import_update_links, updateLinksAdded, updateLinksAdded))
            }
            if (problems.isNotEmpty()) {
                said.add(if (problems.size == 1) getString(R.string.reader_dict_import_error) else getString(R.string.reader_dict_import_errors, problems.size))
            }
            if (cancelled.get()) said.add(getString(R.string.reader_dict_import_cancelled))
            if (said.isEmpty()) said.add(getString(R.string.reader_dict_import_nothing))
            runOnUiThread {
                if (isDestroyed) return@runOnUiThread
                setImporting(false)
                arrive(dictionaries)
                // A recommended dictionary that could not be downloaded, while another came: said here, with Try again.
                val notDownloaded = downloadProblem
                downloadProblem = null
                finishImportCard(
                    problems.isNotEmpty() || notDownloaded != null, said.joinToString(" · "),
                    (problems + listOfNotNull(notDownloaded)).joinToString("\n")
                )
                importRetry.visibility = if (notDownloaded != null) View.VISIBLE else View.GONE
            }
        }
    }

    private fun openImportCard(files: Int) {
        importHead.text = getString(R.string.reader_dict_import_count, 1, files)
        importName.text = getString(R.string.reader_dict_import_reading)
        importBar.isIndeterminate = false
        importBar.setProgressCompat(0, false)
        importBar.visibility = View.VISIBLE
        importDetail.visibility = View.GONE
        importOk.visibility = View.GONE
        importRetry.visibility = View.GONE
        importCard.visibility = View.VISIBLE
        showRecommended()
    }

    /** How far the import is: the files before this one, and this one's part. */
    private fun progress(index: Int, files: Int, title: String, part: Int, whole: Int) {
        runOnUiThread {
            if (isDestroyed) return@runOnUiThread
            importHead.text = getString(R.string.reader_dict_import_count, index + 1, files) +
                (if (arrived.isNotEmpty()) " · " + resources.getQuantityString(R.plurals.reader_dict_imported, arrived.size, arrived.size) else "")
            importName.text = title
            val share = (index + if (whole > 0) part.toDouble() / whole else 0.0) / files.coerceAtLeast(1)
            importBar.setProgressCompat((share * 1000).toInt().coerceIn(0, 1000), true)
        }
    }

    private fun finishImportCard(trouble: Boolean, said: String, problems: String) {
        importHead.setText(if (trouble) R.string.reader_dict_import_finished_errors else R.string.reader_dict_import_finished)
        importName.text = said
        importBar.visibility = View.GONE
        importDetail.text = problems
        importDetail.visibility = if (problems.isEmpty()) View.GONE else View.VISIBLE
        importOk.visibility = View.VISIBLE
        importCard.visibility = View.VISIBLE
        importCard.announceForAccessibility(said)
    }

    private fun closeImportCard() {
        importCard.visibility = View.GONE
        importRetry.visibility = View.GONE
        showRecommended()
        arrived.clear()
        refresh()
    }

    /** The list as it now is, what came in since the import began marked New, the newest in sight. */
    private fun arrive(dictionaries: List<DictionaryInfo>) {
        var newest: DictionaryInfo? = null
        val kinds = settings.dictionaryKinds
        for (info in dictionaries) {
            if (info.id !in beforeImport && arrived.add(info.id)) {
                newest = info
                setFolded(sectionOf(info, kinds), false)
            }
        }
        render(dictionaries)
        val at = newest?.let { one -> items.indexOfFirst { it is Item.Dict && it.info.id == one.id } } ?: -1
        if (at >= 0) recycler.scrollToPosition(at)
    }

    // ---- Updates (DictionaryUpdates) ----

    /** Asks each dictionary that can be updated for its newest revision, then offers what is newer. */
    private fun checkUpdates() {
        if (importing) return
        val installed = rows.toList()
        if (installed.isEmpty()) {
            status.text = getString(R.string.reader_dict_none)
            return
        }
        if (installed.none { org.readers.app.reader.dict.DictionaryUpdates.updatable(it) }) {
            // Dictionaries imported without stored update URLs cannot be checked directly; prompt
            // to re-import so existing settings are preserved while update URLs are recorded
            // (see engine AddUpdateAddressesLocked).
            showDialog(
                MaterialAlertDialogBuilder(this)
                    .setTitle(R.string.reader_dict_updates_reimport_title)
                    .setMessage(R.string.reader_dict_updates_reimport)
                    .setPositiveButton(R.string.reader_dict_import) { _, _ -> offerImport() }
                    .setNegativeButton(R.string.reader_dict_not_now, null)
            )
            return
        }
        status.text = getString(R.string.reader_dict_updates_checking)
        checking = true
        renderChrome()
        kotlin.concurrent.thread(name = "DictionaryUpdates") {
            val result = runCatching { org.readers.app.reader.dict.DictionaryUpdates.check(installed) }.getOrElse {
                val updatableCount = installed.count { org.readers.app.reader.dict.DictionaryUpdates.updatable(it) }
                org.readers.app.reader.dict.DictionaryUpdates.CheckResult(emptyList(), 0, updatableCount)
            }
            runOnUiThread {
                if (isFinishing || isDestroyed) return@runOnUiThread
                checking = false
                renderChrome()
                val failedText = if (result.failed > 0) {
                    resources.getQuantityString(R.plurals.reader_dict_updates_failed, result.failed, result.failed)
                } else ""
                if (result.updates.isEmpty()) {
                    status.text = if (failedText.isNotEmpty()) failedText else getString(R.string.reader_dict_updates_none)
                    return@runOnUiThread
                }
                status.text = failedText
                showDialog(
                    MaterialAlertDialogBuilder(this)
                        .setTitle(resources.getQuantityString(R.plurals.reader_dict_updates_found, result.updates.size, result.updates.size))
                        .setMessage(result.updates.joinToString("\n") { "${it.title}\n${it.revision} → ${it.newRevision}" })
                        .setPositiveButton(R.string.reader_dict_update) { _, _ -> applyUpdates(result.updates) }
                        .setNegativeButton(R.string.reader_card_not_now, null)
                )
            }
        }
    }

    private fun applyUpdates(found: List<org.readers.app.reader.dict.DictionaryUpdates.Update>) {
        if (importing) return
        cancelled.set(false)
        setImporting(true)
        status.text = ""
        importHead.text = getString(R.string.reader_dict_update_count, 1, found.size)
        importName.text = found.first().title
        importBar.isIndeterminate = false
        importBar.setProgressCompat(0, false)
        importBar.visibility = View.VISIBLE
        importDetail.visibility = View.GONE
        importOk.visibility = View.GONE
        importRetry.visibility = View.GONE
        importCard.visibility = View.VISIBLE
        val preferences = androidx.preference.PreferenceManager.getDefaultSharedPreferences(this)
        kotlin.concurrent.thread(name = "DictionaryUpdate") {
            val problems = ArrayList<String>()
            var updated = 0
            for ((index, update) in found.withIndex()) {
                if (cancelled.get()) break
                runOnUiThread {
                    if (isDestroyed) return@runOnUiThread
                    importHead.text = getString(R.string.reader_dict_update_count, index + 1, found.size)
                    importName.text = update.title
                }
                try {
                    org.readers.app.reader.dict.DictionaryUpdates.apply(
                        store.database, preferences, update, File(cacheDir, "reader/download"), { !cancelled.get() }
                    ) { share ->
                        runOnUiThread {
                            if (!isDestroyed) importBar.setProgressCompat((((index + share) / found.size) * 1000).toInt().coerceIn(0, 1000), true)
                        }
                    }
                    updated++
                } catch (e: RecommendedDictionaries.Cancelled) {
                    break
                } catch (e: Exception) {
                    problems.add(e.message ?: e.javaClass.simpleName)
                }
            }
            runCatching { store.database.compact() }
            val now = store.database.dictionaries()
            runOnUiThread {
                if (isDestroyed) return@runOnUiThread
                setImporting(false)
                importCard.visibility = View.GONE
                render(now)
                status.text = (listOf(resources.getQuantityString(R.plurals.reader_dict_updated, updated, updated)) + problems).joinToString("\n")
            }
        }
    }

    private fun newTitle(title: String): CharSequence {
        val mark = getString(R.string.reader_dict_new)
        val text = android.text.SpannableString("$title  $mark")
        val colour = MaterialColors.getColor(recycler, com.google.android.material.R.attr.colorPrimary)
        text.setSpan(android.text.style.ForegroundColorSpan(colour), text.length - mark.length, text.length, 0)
        text.setSpan(android.text.style.StyleSpan(android.graphics.Typeface.BOLD), text.length - mark.length, text.length, 0)
        return text
    }

    companion object {
        /** In the intent: the recommended dictionaries are downloaded as the screen opens (the app's setup asked). */
        const val EXTRA_RECOMMENDED = "recommended"
        private const val KEY_ADVANCED = "reader_dict_advanced"
        private const val KEY_FOLDED = "reader_dict_folded"
        /** The frequency and pitch lists' section: they are on no tab of the popup. */
        internal const val EXTRA = "extra"
        /** Said when the library could not save a change (its list could not be written). */
        private const val NOT_SAVED = "Couldn't save that change. Nothing was changed."

        /** The titles whose popup category differs between two texts of the setting, with their kind in [before] (null: automatic). */
        internal fun kindsChanged(before: String?, after: String?): Map<String, String?> {
            val was = DictionaryKinds.parse(before)
            val now = DictionaryKinds.parse(after)
            return (was.keys + now.keys).filter { was[it] != now[it] }.associateWith { was[it] }
        }

        /** The setting's [text] with each title of [back] given its kind there (null: automatic); every other title is kept. */
        internal fun kindsRestored(text: String?, back: Map<String, String?>): String {
            var out = text
            for ((title, kind) in back) out = DictionaryKinds.with(DictionaryKinds.parse(out), title, kind)
            return out ?: DictionaryKinds.with(emptyMap(), "", null)
        }

        /** Whether the library read back has [ids] switched as asked (those it still has). */
        internal fun switched(now: List<DictionaryInfo>, ids: List<Long>, on: Boolean): Boolean =
            now.filter { it.id in ids }.all { it.enabled == on }

        /** Whether the library read back is in [order] (for the dictionaries the order names). */
        internal fun ordered(now: List<DictionaryInfo>, order: List<Long>): Boolean {
            val there = now.map { it.id }.toSet()
            return now.map { it.id }.filter { it in order } == order.filter { it in there }
        }
        /** The sections in the popup's order of tabs, then the lists. */
        private val SECTIONS = listOf(DictionaryKinds.WORD, DictionaryKinds.GRAMMAR, DictionaryKinds.KANJI, DictionaryKinds.NAME, EXTRA)
        private const val MENU_ALL = 1
        private const val MENU_SEARCH = 2
        private const val MENU_IMPORT = 3
        private const val MENU_SETUP = 4
        private const val MENU_UPDATES = 5
        private const val MENU_ADVANCED = 6
        private const val MENU_FOLDER = 7
    }

    private fun setImporting(importing: Boolean) {
        this.importing = importing
        if (!importing) pendingFolder?.let { tree ->
            pendingFolder = null
            window.decorView.post { importChosenFolder(tree) }
        }
        recommendedButton.isEnabled = !importing
        cancelButton.visibility = if (importing) View.VISIBLE else View.GONE
        renderChrome()
        if (importing) {
            window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        } else {
            window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        }
    }
}
