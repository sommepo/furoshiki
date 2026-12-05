// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.annotation.SuppressLint
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.net.Uri
import android.os.Bundle
import android.view.Gravity
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.Button
import android.widget.CheckBox
import android.widget.HorizontalScrollView
import android.widget.ImageButton
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast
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
import org.readers.app.reader.dict.DictionaryKinds
import org.readers.app.reader.ReaderSettings
import org.readers.app.reader.dict.DictionaryStore
import org.readers.app.reader.dict.RecommendedDictionaries
import org.readers.app.reader.dict.DictionarySetup
import org.readers.app.reader.dict.SharedDictionaries

/**
 * Installed dictionaries: import Yomitan archives, choose their order (the first is shown first
 * in lookups), switch them on and off, delete them, and say which tab of the popup their entries
 * are in (a tap on the name: words, grammar, kanji, names; automatic by [DictionaryKinds]'s rule). A folder of the device's own storage can be
 * the Readers folder that every reader app is given: what is put in it is imported here (and
 * in each other reader app) when this screen opens, each file once.
 */
class DictionaryManagerActivity : ReaderScreen() {
    override val titleRes = R.string.reader_dictionaries

    private val worker = Executors.newSingleThreadExecutor()
    private val cancelled = AtomicBoolean(false)
    private lateinit var store: DictionaryStore
    private lateinit var settings: ReaderSettings
    private lateinit var status: TextView
    private lateinit var importButton: Button
    private lateinit var updatesButton: Button
    private lateinit var cancelButton: Button
    private val numbers = NumberFormat.getIntegerInstance()
    private var importing = false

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

    // The list and its order (the maintainer, 2026-11-23: "a brilliant way of reordering
    // dictionaries on all platforms", the desktop's Settings › Dictionaries): a handle (or a long
    // press) drags a row, live; marked rows are switched, moved to an end or deleted at once; a move
    // mode carries them with a controller's d-pad; a sort by kind; every change of the order undone.
    private lateinit var recycler: RecyclerView
    private lateinit var touch: ItemTouchHelper
    private lateinit var barText: TextView
    private lateinit var bar: LinearLayout
    private val rows = ArrayList<DictionaryInfo>()
    private val marked = LinkedHashSet<Long>()
    private var undoOrder: List<Long>? = null
    private var undone = false
    private var dragFrom: List<Long>? = null
    private var moving = false
    private var movingFrom: List<Long> = emptyList()

    // The import's card (the maintainer, 2026-11-24, on the Fold: "i imported a dict on my fold and
    // didnt see a progress bar or confirmation the upload had even happened"): how far it is with a
    // bar, the dictionary coming in, then what came of it, kept until OK. Each dictionary shows in
    // the list as it comes in, marked New until then.
    private lateinit var importCard: LinearLayout
    private lateinit var importHead: TextView
    private lateinit var importName: TextView
    private lateinit var importBar: LinearProgressIndicator
    private lateinit var importDetail: TextView
    private lateinit var importOk: Button
    private var beforeImport: Set<Long> = emptySet()
    private val arrived = HashSet<Long>()

    // The recommended dictionaries (RecommendedDictionaries), for a user who has none and does not
    // know where to find one: a button while either is not installed, which downloads what is
    // missing into the app's cache, imports it and deletes the files. The card above shows how far
    // the download is, and what went wrong with a way to try again.
    private lateinit var recommendedBox: LinearLayout
    private lateinit var recommendedButton: Button
    private lateinit var recommendedNote: TextView
    private lateinit var importRetry: Button
    /** A download that failed after others came: said on the card once those are imported. */
    private var downloadProblem: String? = null
    /** The list the last download was asked with: Try again asks with it again. */
    private var offered: List<RecommendedDictionaries.Entry> = RecommendedDictionaries.ALL

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        store = DictionaryStore.get(this)
        settings = ReaderSettings(this)
        // The header stands still and the list scrolls under it (the list drags its rows).
        val column = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(16f), dp(8f), dp(16f), 0)
        }
        content.addView(column, LinearLayout.LayoutParams(MATCH, WRAP))

        importButton = Button(this).apply {
            setText(R.string.reader_dict_import)
            isAllCaps = false
            // Files or a folder, as the desktop asks (the maintainer, 2026-11-24: "the import choice
            // should just be "files" or "folders""). A folder is the Readers folder: what is put in
            // it is imported whenever this screen opens.
            setOnClickListener {
                showDialog(
                    MaterialAlertDialogBuilder(this@DictionaryManagerActivity)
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
        }
        cancelButton = Button(this, null, android.R.attr.borderlessButtonStyle).apply {
            setText(R.string.reader_dict_cancel)
            isAllCaps = false
            visibility = View.GONE
            setOnClickListener { cancelled.set(true) }
        }
        val buttons = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        // Newer revisions of the dictionaries that say where theirs are (DictionaryUpdates).
        updatesButton = Button(this, null, android.R.attr.borderlessButtonStyle).apply {
            setText(R.string.reader_dict_updates)
            isAllCaps = false
            setOnClickListener { checkUpdates() }
        }
        val setupButton = Button(this, null, android.R.attr.borderlessButtonStyle).apply {
            setText(R.string.reader_dict_setup)
            isAllCaps = false
            setOnClickListener {
                showDialog(
                    MaterialAlertDialogBuilder(this@DictionaryManagerActivity)
                        .setTitle(R.string.reader_dict_setup)
                        .setItems(arrayOf(getString(R.string.reader_dict_setup_export), getString(R.string.reader_dict_setup_import))) { _, which ->
                            if (which == 0) setupSave.launch("furoshiki-dictionaries.json")
                            else setupOpen.launch(arrayOf("application/json", "application/octet-stream", "text/plain"))
                        }
                )
            }
        }
        buttons.addView(importButton)
        buttons.addView(setupButton)
        buttons.addView(updatesButton)
        buttons.addView(cancelButton)
        // A few files imported at a time, or one (DictionaryImporter.sideBySide): at the row's end.
        val preferences = androidx.preference.PreferenceManager.getDefaultSharedPreferences(this)
        buttons.addView(View(this), LinearLayout.LayoutParams(0, 1, 1f))
        buttons.addView(MaterialSwitch(this).apply {
            setText(R.string.reader_dict_faster_imports)
            isChecked = preferences.getBoolean(DictionaryImporter.KEY_FASTER_IMPORTS, true)
            setOnCheckedChangeListener { _, on -> preferences.edit().putBoolean(DictionaryImporter.KEY_FASTER_IMPORTS, on).apply() }
        }, LinearLayout.LayoutParams(WRAP, WRAP).apply { gravity = android.view.Gravity.CENTER_VERTICAL })
        // What it does, behind a "?" a tap opens (the maintainer, 2026-12-05: "a tooltip on faster
        // imports to explain it batches imports using more ram", then "should be a clickable thing
        // not hoverable").
        buttons.addView(TextView(this).apply {
            text = "?"
            gravity = Gravity.CENTER
            textSize = 15f
            contentDescription = getString(R.string.reader_dict_faster_imports)
            setTextColor(MaterialColors.getColor(this, com.google.android.material.R.attr.colorOnSurfaceVariant))
            background = android.graphics.drawable.GradientDrawable().apply {
                shape = android.graphics.drawable.GradientDrawable.OVAL
                setStroke(dp(1f), MaterialColors.getColor(column, com.google.android.material.R.attr.colorOutline))
            }
            isClickable = true
            isFocusable = true
            setOnClickListener {
                showDialog(
                    MaterialAlertDialogBuilder(this@DictionaryManagerActivity)
                        .setTitle(R.string.reader_dict_faster_imports)
                        .setMessage(R.string.reader_dict_faster_imports_tip)
                        .setPositiveButton(android.R.string.ok, null)
                )
            }
        }, LinearLayout.LayoutParams(dp(32f), dp(32f)).apply {
            gravity = Gravity.CENTER_VERTICAL
            marginStart = dp(8f)
        })
        column.addView(
            HorizontalScrollView(this).apply {
                isFillViewport = true
                isHorizontalScrollBarEnabled = false
                addView(buttons)
            },
            LinearLayout.LayoutParams(MATCH, WRAP)
        )
        folderNote = note("")
        column.addView(folderNote)
        recommendedButton = Button(this).apply {
            isAllCaps = false
            setOnClickListener { downloadRecommended() }
        }
        recommendedNote = note("")
        recommendedBox = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            visibility = View.GONE
            addView(recommendedButton, LinearLayout.LayoutParams(WRAP, WRAP))
            addView(recommendedNote)
        }
        column.addView(recommendedBox)

        status = note("").apply { setPadding(0, dp(8f), 0, dp(8f)) }
        column.addView(status)
        importCard = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(14f), dp(10f), dp(14f), dp(10f))
            background = android.graphics.drawable.GradientDrawable().apply {
                cornerRadius = dp(12f).toFloat()
                setColor(MaterialColors.getColor(column, com.google.android.material.R.attr.colorSurfaceVariant))
            }
            visibility = View.GONE
        }
        importHead = note("").apply { setTextColor(MaterialColors.getColor(column, com.google.android.material.R.attr.colorPrimary)) }
        importName = body("").apply { textSize = 17f }
        importBar = LinearProgressIndicator(this).apply {
            max = 1000
            setPadding(0, dp(8f), 0, dp(4f))
        }
        importDetail = note("").apply { visibility = View.GONE }
        importOk = Button(this).apply {
            setText(R.string.reader_dict_import_ok)
            isAllCaps = false
            visibility = View.GONE
            setOnClickListener { closeImportCard() }
        }
        importRetry = Button(this, null, android.R.attr.borderlessButtonStyle).apply {
            setText(R.string.reader_dict_download_retry)
            isAllCaps = false
            visibility = View.GONE
            setOnClickListener {
                closeImportCard()
                downloadRecommended(offered)
            }
        }
        importCard.addView(importHead)
        importCard.addView(importName)
        importCard.addView(importBar, LinearLayout.LayoutParams(MATCH, WRAP))
        importCard.addView(importDetail)
        importCard.addView(LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.END
            addView(importRetry)
            addView(importOk)
        }, LinearLayout.LayoutParams(MATCH, WRAP))
        column.addView(importCard, LinearLayout.LayoutParams(MATCH, WRAP).apply { bottomMargin = dp(8f) })

        val tools = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        tools.addView(flat(getString(R.string.reader_dict_sort)) { sortByKind() })
        tools.addView(flat(getString(R.string.reader_dict_mark_all)) { markAll() })
        column.addView(tools)

        recycler = RecyclerView(this).apply {
            layoutManager = LinearLayoutManager(this@DictionaryManagerActivity)
            adapter = this@DictionaryManagerActivity.adapter
            setPadding(dp(8f), 0, dp(8f), 0)
            clipToPadding = false
        }
        content.addView(recycler, LinearLayout.LayoutParams(MATCH, 0, 1f))
        touch = ItemTouchHelper(dragging).also { it.attachToRecyclerView(recycler) }

        bar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(16f), dp(4f), dp(16f), dp(8f))
        }
        barText = note("").apply { setPadding(0, 0, dp(8f), 0) }
        content.addView(HorizontalScrollView(this).apply { addView(bar) }, LinearLayout.LayoutParams(MATCH, WRAP))
        renderBar()
        reload()
        showFolder()
        // Asked for by the app's setup ("Download recommended dictionaries"): started at once, the
        // first time this screen is made for that request.
        if (savedInstanceState == null && intent.getBooleanExtra(EXTRA_RECOMMENDED, false)) downloadRecommended()
        importFromFolder()
    }

    private lateinit var folderNote: TextView

    private fun showFolder() {
        val plain = SharedDictionaries.plainName(this)
        val folder = SharedDictionaries.folder(this)
        val names = SharedDictionaries.names(this)
        folderNote.text = if (plain == null && folder == null) getString(R.string.reader_dict_folder_none)
        else getString(R.string.reader_dict_folder_set, names.joinToString(", "))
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

    private fun render(dictionaries: List<DictionaryInfo>) {
        val prevIds = rows.map { it.id }.toSet()
        val nextIds = dictionaries.map { it.id }.toSet()
        if (prevIds != nextIds) {
            undoOrder = null
            undone = false
            moving = false
        }
        rows.clear()
        rows.addAll(dictionaries)
        marked.retainAll(nextIds)
        adapter.notifyDataSetChanged()
        if (dictionaries.isEmpty()) {
            status.text = getString(R.string.reader_dict_none)
        } else if (status.text == getString(R.string.reader_dict_none)) {
            status.text = ""
        }
        showRecommended()
        renderBar()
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

    private fun flat(text: String, action: () -> Unit) =
        Button(this, null, android.R.attr.borderlessButtonStyle).apply {
            this.text = text
            isAllCaps = false
            setOnClickListener { action() }
        }

    /** The foot: what the marked rows can have done to them, a move's two ways out, and undo. */
    private fun renderBar() {
        bar.removeAllViews()
        bar.addView(barText)
        if (moving) {
            barText.text = resources.getQuantityString(R.plurals.reader_dict_moving, marked.size, marked.size)
            bar.addView(flat(getString(R.string.reader_dict_done)) { endMove(true) })
            bar.addView(flat(getString(R.string.reader_dict_put_back)) { endMove(false) })
            return
        }
        barText.text = if (marked.isEmpty()) "" else getString(R.string.reader_dict_marked, marked.size)
        if (marked.isNotEmpty()) {
            bar.addView(flat(getString(R.string.reader_dict_on)) { switchMarked(true) })
            bar.addView(flat(getString(R.string.reader_dict_off)) { switchMarked(false) })
            bar.addView(flat(getString(R.string.reader_dict_move)) { beginMove() })
            bar.addView(flat(getString(R.string.reader_dict_top)) { toEnd(true) })
            bar.addView(flat(getString(R.string.reader_dict_bottom)) { toEnd(false) })
            // The popup tab and the card category for all of them at once, where they have definitions.
            // Behind More…: few users need them.
            if (rows.any { it.id in marked && it.termCount > 0L }) {
                bar.addView(flat(getString(R.string.reader_dict_more)) {
                    // A name and CSS of its own are one dictionary's: offered with one marked.
                    val one = rows.singleOrNull { it.id in marked && it.termCount > 0L }
                    showDialog(
                        MaterialAlertDialogBuilder(this)
                            .setItems(
                                listOfNotNull(
                                    getString(R.string.reader_dict_kind_many), getString(R.string.reader_dict_cards_many),
                                    getString(R.string.reader_dict_fold_many),
                                    one?.let { getString(R.string.reader_dict_rename) }, one?.let { getString(R.string.reader_dict_css) }
                                ).toTypedArray()
                            ) { _, which ->
                                when (which) {
                                    0 -> chooseKindOfMarked()
                                    1 -> chooseCategoryOfMarked()
                                    2 -> chooseFoldOfMarked()
                                    3 -> one?.let { askOwn(it.title, ReaderSettings.KEY_DICTIONARY_NAMES, R.string.reader_dict_rename, false) }
                                    else -> one?.let { askOwn(it.title, ReaderSettings.KEY_DICTIONARY_CSS, R.string.reader_dict_css, true) }
                                }
                            }
                    )
                })
            }
            bar.addView(flat(getString(R.string.reader_dict_delete_many)) { deleteMarked() })
        }
        if (undoOrder != null) {
            bar.addView(flat(getString(if (undone) R.string.reader_dict_redo else R.string.reader_dict_undo)) { undo() })
        }
    }

    private class Row(view: LinearLayout) : RecyclerView.ViewHolder(view)

    private val adapter = object : RecyclerView.Adapter<Row>() {
        override fun getItemCount() = rows.size

        @SuppressLint("ClickableViewAccessibility")
        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): Row {
            val row = LinearLayout(this@DictionaryManagerActivity).apply {
                orientation = LinearLayout.HORIZONTAL
                gravity = Gravity.CENTER_VERTICAL
                setPadding(0, dp(4f), 0, dp(4f))
                isFocusable = true
                layoutParams = RecyclerView.LayoutParams(MATCH, WRAP)
            }
            val holder = Row(row)
            // The handle: a finger on it drags the row at once.
            row.addView(ImageView(this@DictionaryManagerActivity).apply {
                setImageResource(R.drawable.ic_reader_drag)
                imageTintList = android.content.res.ColorStateList.valueOf(
                    MaterialColors.getColor(this, com.google.android.material.R.attr.colorOnSurfaceVariant)
                )
                contentDescription = getString(R.string.reader_dict_drag)
                setPadding(dp(8f), dp(10f), dp(8f), dp(10f))
                setOnTouchListener { _, event ->
                    if (!moving && !importing && event.actionMasked == MotionEvent.ACTION_DOWN) touch.startDrag(holder)
                    false
                }
            }, LinearLayout.LayoutParams(dp(40f), dp(44f)))
            row.addView(CheckBox(this@DictionaryManagerActivity))
            row.addView(LinearLayout(this@DictionaryManagerActivity).apply { orientation = LinearLayout.VERTICAL },
                LinearLayout.LayoutParams(0, WRAP, 1f))
            // Its options (popup tab, Anki cards, card marker): the same sheet a tap on its name
            // opens, behind a button that can be seen (the maintainer, 2026-12-04: "where is the
            // categories setting? should be in dictionaries itself").
            row.addView(ImageButton(this@DictionaryManagerActivity, null, android.R.attr.borderlessButtonStyle).apply {
                setImageResource(R.drawable.ic_reader_x_more_vert)
                imageTintList = android.content.res.ColorStateList.valueOf(
                    MaterialColors.getColor(this, com.google.android.material.R.attr.colorOnSurface)
                )
            }, LinearLayout.LayoutParams(dp(44f), dp(44f)))
            row.addView(ImageButton(this@DictionaryManagerActivity, null, android.R.attr.borderlessButtonStyle).apply {
                setImageResource(R.drawable.ic_reader_x_delete)
                imageTintList = android.content.res.ColorStateList.valueOf(
                    MaterialColors.getColor(this, com.google.android.material.R.attr.colorOnSurface)
                )
                contentDescription = getString(R.string.reader_dict_delete)
            }, LinearLayout.LayoutParams(dp(44f), dp(44f)))
            row.addView(MaterialSwitch(this@DictionaryManagerActivity))
            return holder
        }

        override fun onBindViewHolder(holder: Row, position: Int) {
            val info = rows[position]
            val row = holder.itemView as LinearLayout
            val check = row.getChildAt(1) as CheckBox
            val text = row.getChildAt(2) as LinearLayout
            val options = row.getChildAt(3) as ImageButton
            val delete = row.getChildAt(4) as ImageButton
            val use = row.getChildAt(5) as MaterialSwitch
            check.setOnCheckedChangeListener(null)
            check.isChecked = info.id in marked
            check.setOnCheckedChangeListener { _, on -> if (on) marked.add(info.id) else marked.remove(info.id); renderBar() }
            text.removeAllViews()
            text.addView(body(if (info.id in arrived) newTitle(position, info.title) else "${position + 1}. ${info.title}"))
            // One short line: what it is and how much it has ("Words · 419,067 entries"). Its
            // revision, the counts apart and what the program worked out by itself are in the
            // sheet a tap opens; what the user chose there themself is said here too (the
            // maintainer, 2026-12-04, of the line before: "i see this as a beginner and it looks
            // very complicated").
            val chosenCategory = settings.dictionaryCategories[info.title]
            text.addView(
                note(
                    (settings.dictionaryNames.optString(info.title).takeIf { it.isNotEmpty() }?.let { "“$it” · " } ?: "") +
                        typeName(info) + " · " + getString(R.string.reader_dict_entries, count(info.termCount + info.metaCount + info.kanjiCount)) +
                        (settings.dictionaryKinds[info.title]?.let { " · " + getString(R.string.reader_dict_kind_tab, kindName(it)) } ?: "") +
                        (
                            when (settings.dictionaryFolds.optString(info.title)) {
                                "open" -> " · " + getString(R.string.reader_dict_fold_open)
                                "folded" -> " · " + getString(R.string.reader_dict_fold_folded)
                                else -> ""
                            }
                            ) +
                        (chosenCategory?.let { " · " + getString(R.string.reader_dict_cards_is, categoryName(it.takeIf { c -> c != DictionaryCategories.NONE })) } ?: "")
                )
            )
            text.setOnClickListener { chooseWhat(info) }
            options.contentDescription = getString(R.string.reader_dict_options, info.title)
            options.setOnClickListener { chooseWhat(info) }
            delete.setOnClickListener { confirmDelete(info) }
            use.setOnCheckedChangeListener(null)
            use.isChecked = info.enabled
            use.contentDescription = getString(R.string.reader_dict_enabled, info.title)
            val id = info.id
            use.setOnCheckedChangeListener { _, checked ->
                val idx = rows.indexOfFirst { it.id == id }
                if (idx >= 0) rows[idx] = rows[idx].copy(enabled = checked)
                submit { store.database.setEnabled(id, checked) }
            }
            // Being moved: lifted, in the accent's tint.
            row.setBackgroundColor(
                if (moving && info.id in marked)
                    (MaterialColors.getColor(row, com.google.android.material.R.attr.colorPrimary) and 0x00FFFFFF) or 0x30000000
                else 0
            )
            // A controller's confirm on a row marks it, as a finger on its box does.
            row.setOnClickListener { if (!moving) check.isChecked = !check.isChecked }
        }
    }

    /** Dragging a row: it follows the finger, the others make room; the order is written on letting go. */
    private val dragging = object : ItemTouchHelper.SimpleCallback(ItemTouchHelper.UP or ItemTouchHelper.DOWN, 0) {
        override fun isLongPressDragEnabled() = !moving && !importing

        override fun onMove(view: RecyclerView, from: RecyclerView.ViewHolder, to: RecyclerView.ViewHolder): Boolean {
            if (dragFrom == null) dragFrom = rows.map { it.id }
            val a = from.bindingAdapterPosition
            val b = to.bindingAdapterPosition
            if (a < 0 || b < 0) return false
            rows.add(b, rows.removeAt(a))
            adapter.notifyItemMoved(a, b)
            return true
        }

        override fun onSwiped(holder: RecyclerView.ViewHolder, direction: Int) {}

        override fun clearView(view: RecyclerView, holder: RecyclerView.ViewHolder) {
            super.clearView(view, holder)
            val before = dragFrom ?: return
            dragFrom = null
            val after = rows.map { it.id }
            if (after != before) saveOrder(after, before)
            // The numbers in front of the titles again.
            recycler.post { adapter.notifyDataSetChanged() }
        }
    }

    private fun setupInstalled() = rows.map {
        DictionarySetup.Installed(it.id, it.title, it.revision, it.enabled, it.scope.isNotEmpty())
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
                    undone = false
                    renderBar()
                }
                status.text = said
            }
        }
    }

    /** Writes [order], keeping [before] for undo. */
    private fun saveOrder(order: List<Long>, before: List<Long>) {
        undoOrder = before
        undone = false
        submit { store.database.setOrder(order) }
        renderBar()
    }

    private fun applyOrder(order: List<Long>) {
        val byId = rows.associateBy { it.id }
        val next = order.mapNotNull { byId[it] }
        rows.clear()
        rows.addAll(next)
        adapter.notifyDataSetChanged()
    }

    private fun undo() {
        val back = undoOrder ?: return
        undoOrder = rows.map { it.id }
        undone = !undone
        applyOrder(back)
        submit { store.database.setOrder(back) }
        renderBar()
    }

    private fun markAll() {
        if (rows.all { it.id in marked }) marked.clear() else rows.forEach { marked.add(it.id) }
        adapter.notifyDataSetChanged()
        renderBar()
    }

    private fun switchMarked(on: Boolean) {
        val ids = marked.toList()
        submit {
            store.database.setEnabled(ids, on)
            loadNow()
        }
    }

    private fun toEnd(top: Boolean) {
        val before = rows.map { it.id }
        val them = before.filter { it in marked }
        val rest = before.filter { it !in marked }
        val order = if (top) them + rest else rest + them
        if (order == before) return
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
                    submit {
                        store.database.delete(ids)
                        loadNow()
                    }
                }
        )
    }

    /** The popup tab of every marked dictionary that has definitions: automatic, or one kind. */
    private fun chooseKindOfMarked() {
        val titles = rows.filter { it.id in marked && it.termCount > 0L }.map { it.title }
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

    /** Whether every marked dictionary that has definitions is open in the popup: automatic, always, never. */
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

    private fun chooseFoldOfMarked() {
        val titles = rows.filter { it.id in marked && it.termCount > 0L }.map { it.title }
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

    /** What every marked dictionary that has definitions is on Anki cards: automatic, or one category. */
    private fun chooseCategoryOfMarked() {
        val titles = rows.filter { it.id in marked && it.termCount > 0L }.map { it.title }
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

    /** Words, grammar, kanji, names, then frequency and pitch lists: each kind's own order kept. */
    private fun sortByKind() {
        showDialog(
            MaterialAlertDialogBuilder(this)
                .setTitle(R.string.reader_dict_sort)
                .setItems(arrayOf(getString(R.string.reader_dict_sort_words_first))) { _, _ ->
                    val rank = { info: DictionaryInfo ->
                        if (info.termCount == 0L && info.kanjiCount == 0L && info.metaCount > 0L) 9 else when (kindOf(info)) {
                            DictionaryKinds.WORD -> 0
                            DictionaryKinds.GRAMMAR -> 1
                            DictionaryKinds.KANJI -> 2
                            DictionaryKinds.NAME -> 3
                            else -> 4
                        }
                    }
                    val before = rows.map { it.id }
                    val order = rows.sortedBy(rank).map { it.id }
                    if (order == before) return@setItems
                    applyOrder(order)
                    saveOrder(order, before)
                    status.text = getString(R.string.reader_dict_sort_done)
                }
        )
    }

    /** A controller's way: the marked rows carried by the d-pad, set down by A, put back by B. */
    private fun beginMove() {
        if (marked.isEmpty()) {
            status.text = getString(R.string.reader_dict_mark_first)
            return
        }
        moving = true
        movingFrom = rows.map { it.id }
        adapter.notifyDataSetChanged()
        renderBar()
    }

    private fun endMove(keep: Boolean) {
        if (!moving) return
        moving = false
        val now = rows.map { it.id }
        if (!keep) {
            applyOrder(movingFrom)
        } else if (now != movingFrom) {
            saveOrder(now, movingFrom)
        }
        adapter.notifyDataSetChanged()
        renderBar()
    }

    private fun step(up: Boolean) {
        val ids = rows.map { it.id }.toMutableList()
        if (up) {
            for (i in 1 until ids.size) if (ids[i] in marked && ids[i - 1] !in marked) ids[i] = ids[i - 1].also { ids[i - 1] = ids[i] }
        } else {
            for (i in ids.size - 2 downTo 0) if (ids[i] in marked && ids[i + 1] !in marked) ids[i] = ids[i + 1].also { ids[i + 1] = ids[i] }
        }
        applyOrder(ids)
        rows.indexOfFirst { it.id in marked }.takeIf { it >= 0 }?.let { recycler.scrollToPosition(it) }
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (moving) {
            val handled = when (event.keyCode) {
                KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_DOWN,
                KeyEvent.KEYCODE_PAGE_UP, KeyEvent.KEYCODE_BUTTON_L1,
                KeyEvent.KEYCODE_PAGE_DOWN, KeyEvent.KEYCODE_BUTTON_R1,
                KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_DPAD_CENTER,
                KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BACK, KeyEvent.KEYCODE_ESCAPE -> true
                else -> false
            }
            if (handled) {
                if (event.action == KeyEvent.ACTION_DOWN) {
                    when (event.keyCode) {
                        KeyEvent.KEYCODE_DPAD_UP -> step(true)
                        KeyEvent.KEYCODE_DPAD_DOWN -> step(false)
                        KeyEvent.KEYCODE_PAGE_UP, KeyEvent.KEYCODE_BUTTON_L1 -> repeat(10) { step(true) }
                        KeyEvent.KEYCODE_PAGE_DOWN, KeyEvent.KEYCODE_BUTTON_R1 -> repeat(10) { step(false) }
                        KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_DPAD_CENTER -> endMove(true)
                        KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BACK, KeyEvent.KEYCODE_ESCAPE -> endMove(false)
                    }
                }
                return true
            }
        }
        return super.dispatchKeyEvent(event)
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

    /** The kind the popup gives [info]'s entries: the user's, or what its title says. */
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

    /** What [info] is on Anki cards: the user's choice, else what its title says; null for none. */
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

        // What it is on cards and its marker: only a dictionary with definitions has them.
        if (info.termCount > 0L) {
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
                    submit {
                        store.database.delete(info.id)
                        loadNow()
                    }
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
        adapter.notifyDataSetChanged()
    }

    /** The list as it now is, what came in since the import began marked New, the newest in sight. */
    private fun arrive(dictionaries: List<DictionaryInfo>) {
        var newest = -1
        for ((at, info) in dictionaries.withIndex()) {
            if (info.id !in beforeImport && arrived.add(info.id)) newest = at
        }
        render(dictionaries)
        if (newest >= 0) recycler.scrollToPosition(newest)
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
            // Checking for updates is new (the maintainer, 2026-12-05: "should prompt user to
            // reimport"): dictionaries imported before it know no addresses, and one imported
            // again keeps everything and learns them (the engine's AddUpdateAddressesLocked).
            showDialog(
                MaterialAlertDialogBuilder(this)
                    .setTitle(R.string.reader_dict_updates_reimport_title)
                    .setMessage(R.string.reader_dict_updates_reimport)
                    .setPositiveButton(R.string.reader_dict_import) { _, _ -> importButton.performClick() }
                    .setNegativeButton(R.string.reader_dict_not_now, null)
            )
            return
        }
        status.text = getString(R.string.reader_dict_updates_checking)
        updatesButton.isEnabled = false
        kotlin.concurrent.thread(name = "DictionaryUpdates") {
            val result = runCatching { org.readers.app.reader.dict.DictionaryUpdates.check(installed) }.getOrElse {
                val updatableCount = installed.count { org.readers.app.reader.dict.DictionaryUpdates.updatable(it) }
                org.readers.app.reader.dict.DictionaryUpdates.CheckResult(emptyList(), 0, updatableCount)
            }
            runOnUiThread {
                if (isFinishing || isDestroyed) return@runOnUiThread
                updatesButton.isEnabled = !importing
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

    private fun newTitle(position: Int, title: String): CharSequence {
        val mark = getString(R.string.reader_dict_new)
        val text = android.text.SpannableString("${position + 1}. $title  $mark")
        val colour = MaterialColors.getColor(recycler, com.google.android.material.R.attr.colorPrimary)
        text.setSpan(android.text.style.ForegroundColorSpan(colour), text.length - mark.length, text.length, 0)
        text.setSpan(android.text.style.StyleSpan(android.graphics.Typeface.BOLD), text.length - mark.length, text.length, 0)
        return text
    }

    companion object {
        /** In the intent: the recommended dictionaries are downloaded as the screen opens (the app's setup asked). */
        const val EXTRA_RECOMMENDED = "recommended"
    }

    private fun setImporting(importing: Boolean) {
        this.importing = importing
        if (!importing) pendingFolder?.let { tree ->
            pendingFolder = null
            window.decorView.post { importChosenFolder(tree) }
        }
        importButton.isEnabled = !importing
        updatesButton.isEnabled = !importing
        recommendedButton.isEnabled = !importing
        cancelButton.visibility = if (importing) View.VISIBLE else View.GONE
        if (importing) {
            window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        } else {
            window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        }
    }
}
