// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Intent
import android.content.res.Configuration
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.net.Uri
import android.os.Bundle
import android.provider.OpenableColumns
import android.text.Editable
import android.text.InputType
import android.text.TextWatcher
import android.util.Log
import android.util.TypedValue
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.widget.CheckBox
import android.widget.EditText
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.ScrollView
import android.widget.TextView
import androidx.activity.OnBackPressedCallback
import androidx.activity.result.contract.ActivityResultContracts
import androidx.core.graphics.ColorUtils
import com.google.android.material.color.MaterialColors
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import io.github.sommepo.furoshiki.reader.ReaderCatalog
import io.github.sommepo.furoshiki.reader.ui.ReaderScreen
import java.io.File
import java.util.concurrent.Executors
import org.json.JSONArray
import org.json.JSONObject

/**
 * Settings › Cores (home/docs/cores.md, "The screens"), as the desktop's Cores page: every core
 * built into the app, installed or offered by the index, one row a core, filtered by kind; a
 * core's own page with its install, update, roll back and removal, and its games. Installs go
 * through [CoreStore], one at a time, with a band that says how far the download is and Cancel.
 */
class CoresActivity : ReaderScreen() {
    override val titleRes = R.string.furoshiki_cores

    private enum class Kind(val said: String) { ANY("All"), CONSOLES("Consoles"), PC("PC"), UPDATES("Updates") }

    private class Row(
        val id: String,
        val key: String,
        val system: String,
        val name: String,
        val pcEngine: Boolean,
        val builtIn: Boolean,
        val builtInDisabled: Boolean,
        val installed: CoreStore.Installed?,
        val installedSize: Long,
        val listed: CoreStore.IndexCore?,
        val pick: CoreStore.Pick?,
        val previous: Int?,
        val crashed: Boolean,
        val games: List<JSONObject>,
    ) {
        val latest get() = pick?.release?.revision ?: 0
        val update get() = installed != null && !installed.local && pick?.release != null && latest > installed.revision
        val canInstall get() = installed == null && pick?.release != null
        val needsProgram get() = pick?.release == null && !pick?.needsProgram.isNullOrEmpty()
        val inLibrary get() = games.count { !it.optBoolean("notInLibrary") }
        val supported get() = games.count { it.optBoolean("script") }
    }

    private val worker = Executors.newSingleThreadExecutor()
    private val cores by lazy { CoreStore.folder(this) }
    private val program = BuildConfig.FUROSHIKI_RELEASE.ifEmpty { "dev" }
    private val platform = CoreStore.platform()

    @Volatile private var index: List<CoreStore.IndexCore> = emptyList()
    private var indexNote = ""
    /** What the last install, removal or roll back said; shown at the foot until the next one. */
    private var said = ""
    private var rows: List<Row> = emptyList()
    private var kind = Kind.ANY
    private var open: String? = null

    /** Ids waiting to be installed, and the one installing now (the main thread's). */
    private val queue = ArrayDeque<String>()
    private var working: String? = null
    private var readingFile = false
    private var workDone = 0L
    private var workTotal = 0L
    @Volatile private var cancel = false

    private lateinit var listBar: LinearLayout
    private lateinit var search: EditText
    private lateinit var chips: LinearLayout
    private lateinit var tools: LinearLayout
    private lateinit var band: LinearLayout
    private lateinit var bandText: TextView
    private lateinit var bandBar: ProgressBar
    private lateinit var scroll: ScrollView
    private lateinit var column: LinearLayout
    private lateinit var selectionBar: LinearLayout
    private lateinit var status: TextView
    private lateinit var defaults: TextView
    private val marked = LinkedHashSet<String>()

    private val pickFile = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) fromFile(uri)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val pad = dp(12f)
        listBar = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        search = EditText(this).apply {
            hint = "Search cores"
            isSingleLine = true
            inputType = InputType.TYPE_CLASS_TEXT
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f)
            addTextChangedListener(object : TextWatcher {
                override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) {}
                override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) {}
                override fun afterTextChanged(s: Editable?) = show()
            })
        }
        listBar.addView(search, LinearLayout.LayoutParams(MATCH, WRAP).apply { setMargins(pad, 0, pad, 0) })
        chips = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        listBar.addView(HorizontalScrollView(this).apply { addView(chips); setPadding(pad, dp(4f), pad, 0) })
        tools = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        listBar.addView(HorizontalScrollView(this).apply { addView(tools); setPadding(pad, dp(2f), pad, dp(4f)) })
        content.addView(listBar)

        band = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(pad, dp(4f), pad, dp(4f))
            visibility = View.GONE
        }
        val bandText = TextView(this).apply { setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f); setTextColor(ink) }
        this.bandText = bandText
        val bandColumn = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        bandColumn.addView(bandText)
        bandBar = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal).apply { max = 1000 }
        bandColumn.addView(bandBar, LinearLayout.LayoutParams(MATCH, dp(6f)).apply { topMargin = dp(4f) })
        band.addView(bandColumn, LinearLayout.LayoutParams(0, WRAP, 1f))
        band.addView(button("Cancel", strong = false) { cancelWork() })
        content.addView(band)

        column = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(pad, 0, pad, dp(16f)) }
        scroll = ScrollView(this).apply { addView(column); isFillViewport = true }
        content.addView(scroll, LinearLayout.LayoutParams(MATCH, 0, 1f))
        selectionBar = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            visibility = View.GONE
        }
        content.addView(selectionBar)
        status = note("").apply { setPadding(pad, dp(4f), pad, dp(6f)) }
        content.addView(status)

        // Upper right of the list: the options under every core's own, on the home page.
        defaults = button("Default settings", strong = false) {
            HomeScreen.openFromGame(this, HomeScreen.OPEN_CORE, "")
            finish()
        }.apply { minHeight = dp(40f) }
        toolbar.addView(defaults, androidx.appcompat.widget.Toolbar.LayoutParams(WRAP, WRAP, Gravity.END or Gravity.CENTER_VERTICAL).apply {
            marginEnd = pad
        })
        toolbar.setNavigationOnClickListener { back() }
        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() = back()
        })
        open = savedInstanceState?.getString("open") ?: intent.getStringExtra(EXTRA_CORE)
        details = intent.getStringExtra(EXTRA_CONSOLE)
        returnOnInstall = intent.getBooleanExtra(EXTRA_RETURN_ON_INSTALL, false)
        autoInstall = intent.getStringArrayListExtra(EXTRA_AUTO_INSTALL)?.filter { it.isNotBlank() }.orEmpty()
        submit {
            CoreStore.locked(cores) { CoreStore.cleanUp(cores) }
            readRows()
        }
        fetchIndex()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        open?.let { outState.putString("open", it) }
    }

    override fun onDestroy() {
        cancel = true
        worker.shutdown()
        super.onDestroy()
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        show()
    }

    /** The console whose core's page was asked for from its options; null from the Settings. */
    private var details: String? = null
    private var returnOnInstall = false
    private var autoInstall: List<String> = emptyList()
    private var autoInstallStarted = false
    private val batch = CoreInstallBatch()

    private fun back() {
        if (open != null && details == null) {
            open = null
            show()
        } else if (open == null && marked.isNotEmpty()) {
            marked.clear()
            show()
        } else {
            finish()
        }
    }

    /** L1 and R1 go from kind to kind, as Q and E do on the desktop. */
    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        if (open == null && (keyCode == KeyEvent.KEYCODE_BUTTON_L1 || keyCode == KeyEvent.KEYCODE_BUTTON_R1)) {
            val kinds = shownKinds()
            val at = kinds.indexOf(kind).coerceAtLeast(0)
            kind = kinds[(at + if (keyCode == KeyEvent.KEYCODE_BUTTON_R1) 1 else kinds.size - 1) % kinds.size]
            show()
            return true
        }
        return super.onKeyDown(keyCode, event)
    }

    // ---- Looks ----

    private fun colour(attr: Int) = MaterialColors.getColor(content, attr)
    private val ink get() = colour(com.google.android.material.R.attr.colorOnSurface)
    private val muted get() = colour(com.google.android.material.R.attr.colorOnSurfaceVariant)
    private val accent get() = colour(com.google.android.material.R.attr.colorPrimary)
    private val ground get() = colour(com.google.android.material.R.attr.colorSurface)

    private fun caps(text: String, size: Float = 12f, colour: Int = ink) = TextView(this).apply {
        this.text = text.uppercase()
        typeface = Typeface.create(Typeface.MONOSPACE, Typeface.NORMAL)
        setTextSize(TypedValue.COMPLEX_UNIT_SP, size)
        letterSpacing = 0.08f
        setTextColor(colour)
    }

    /** A button of at least 48 dp: `strong` filled with the accent, else outlined. */
    private fun button(text: String, strong: Boolean, onClick: () -> Unit) = caps(text, 12f, if (strong) ground else ink).apply {
        gravity = Gravity.CENTER
        minHeight = dp(48f)
        setPadding(dp(14f), dp(8f), dp(14f), dp(8f))
        isFocusable = true
        isClickable = true
        background = GradientDrawable().apply {
            if (strong) setColor(accent) else setStroke(dp(1f), muted)
        }
        setOnClickListener { onClick() }
        layoutParams = LinearLayout.LayoutParams(WRAP, WRAP).apply { marginEnd = dp(8f) }
    }

    private fun chip(text: String, on: Boolean, onClick: () -> Unit) = caps(text, 12f, if (on) ink else muted).apply {
        minHeight = dp(44f)
        gravity = Gravity.CENTER_VERTICAL
        setPadding(dp(4f), dp(8f), dp(14f), dp(8f))
        if (on) paintFlags = paintFlags or android.graphics.Paint.UNDERLINE_TEXT_FLAG
        isFocusable = true
        isClickable = true
        setOnClickListener { onClick() }
    }

    private fun rule() = View(this).apply {
        setBackgroundColor(ColorUtils.setAlphaComponent(muted, 70))
        layoutParams = LinearLayout.LayoutParams(MATCH, dp(1f))
    }

    private fun link(text: String, onClick: () -> Unit) = TextView(this).apply {
        this.text = text
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f)
        setTextColor(accent)
        paintFlags = paintFlags or android.graphics.Paint.UNDERLINE_TEXT_FLAG
        minHeight = dp(44f)
        gravity = Gravity.CENTER_VERTICAL
        setPadding(dp(10f), 0, dp(10f), 0)
        isFocusable = true
        isClickable = true
        setOnClickListener { onClick() }
    }

    private fun megabytes(bytes: Long): String = when {
        bytes <= 0 -> ""
        bytes < (1L shl 20) -> "1 MB"
        else -> "${(bytes + (1L shl 19)) shr 20} MB"
    }

    // ---- Reading ----

    private fun submit(task: () -> Unit) {
        if (!worker.isShutdown && !isDestroyed) runCatching { worker.execute(task) }
    }

    private fun post(task: () -> Unit) = runOnUiThread { if (!isDestroyed && !isFinishing) task() }

    /** The index's address for this build's extra cores (the dev line's), where one is set. */
    private fun extraIndexAddress(): String {
        return ""
    }

    /** The index of cores, fetched again; the copy kept last time where it can't be. */
    private fun fetchIndex() {
        indexNote = ""
        status.text = "Checking for updates…"
        submit {
            val kept = File(filesDir, "core-index").apply { mkdirs() }
            var note = ""
            fun one(address: String, copy: File, signed: Boolean): List<CoreStore.IndexCore> = try {
                val sigCopy = File(copy.parentFile, "${copy.name}.sig")
                if (signed) {
                    val fetched = CoreStore.fetchSignedIndex(address)
                    if (fetched == null) {
                        copy.writeText(CoreStore.EMPTY_INDEX)
                        sigCopy.delete()
                        emptyList()
                    } else {
                        val (bytes, sig) = fetched
                        val parsed = CoreStore.parseIndex(bytes.toString(Charsets.UTF_8))
                        copy.writeBytes(bytes)
                        sigCopy.writeText(sig + "\n")
                        parsed
                    }
                } else {
                    val text = CoreStore.fetchText(address)
                    val parsed = CoreStore.parseIndex(text)
                    copy.writeText(text)
                    parsed
                }
            } catch (e: CoreStore.CoreError) {
                note = e.message.orEmpty()
                emptyList()
            } catch (e: Exception) {
                Log.w("Furoshiki", "cores: $address: ${e.message}")
                // No connection at all is "offline"; a server that answered with an error is not.
                val offline = e is java.net.UnknownHostException || e is java.net.ConnectException ||
                    e is java.net.SocketTimeoutException || e is java.net.NoRouteToHostException
                val last = runCatching {
                    val bytes = copy.readBytes()
                    val text = bytes.toString(Charsets.UTF_8)
                    val empty = text.trim() == CoreStore.EMPTY_INDEX
                    if (signed && !empty) {
                        val sig = File(copy.parentFile, "${copy.name}.sig").readText()
                        if (!CoreStore.verifyIndex(bytes, sig)) return@runCatching null
                    }
                    CoreStore.parseIndex(text)
                }.getOrNull()
                if (note.isEmpty()) note = when {
                    !offline -> "Couldn't load the list of cores. Try again later"
                    last != null -> "Offline · showing the cores last listed"
                    else -> "Offline · showing installed cores"
                }
                last ?: emptyList()
            }
            var found = one(CoreStore.INDEX_URL, File(kept, "public.json"), signed = true)
            val extra = extraIndexAddress()
            if (extra.isNotEmpty()) found = CoreStore.merge(found, one(extra, File(kept, "extra.json"), signed = false))
            post {
                index = found
                indexNote = note
                submit {
                    readRows()
                    if (!autoInstallStarted && autoInstall.isNotEmpty()) {
                        autoInstallStarted = true
                        post { install(autoInstall) }
                    }
                }
            }
        }
    }

    private fun idOf(file: String) = file.removePrefix("libreader_core_").removeSuffix(".so")

    private fun folderSize(folder: File) = folder.walkTopDown().filter { it.isFile }.sumOf { it.length() }

    /** Every row again, from the disk and the index (on the worker). */
    private fun readRows(after: () -> Unit = {}) {
        val installed = CoreStore.installed(cores)
        Places.refreshCores(this, installed.values)
        val records = runCatching { ScanService.records(this) }.getOrDefault(emptyMap())
        val ids = LinkedHashMap<String, String>()
        for ((key, file) in Places.CORES) ids[idOf(file)] = key
        for ((id, about) in installed) ids.putIfAbsent(id, about.key)
        for (core in index) if (core.releases.any { platform in it.platforms }) ids.putIfAbsent(core.id, core.console)
        val built = File(applicationInfo.nativeLibraryDir)
        // Games the app has a script for (built in or the user's own), by console, for the games
        // of a core that are not in the library yet.
        val scripted = runCatching { ReaderCatalog.games(applicationContext) }.getOrDefault(emptyList())
            .groupBy { it.console.ifEmpty { GameScriptsActivity.consoleOfId(it.titleId) } }
        val found = ids.map { (id, key) ->
            val listed = index.firstOrNull { it.id == id }
            val about = installed[id]
            val described = runCatching { JSONObject(Places.coreFile(this, key).readText()) }.getOrNull()
            val games = runCatching {
                val all = ScanService.oneEntryAGame(JSONArray(Places.gamesFile(this, key).readText()), records)
                (0 until all.length()).map { all.getJSONObject(it) }
            }.getOrDefault(emptyList())
            val owned = games.map { it.optString("id").uppercase() }.toSet()
            val notOwned = scripted[key].orEmpty().filter { it.titleId.uppercase() !in owned }.map {
                JSONObject().put("id", it.titleId).put("title", it.title).put("script", true).put("notInLibrary", true)
            }
            Row(
                id = id,
                key = key,
                // A PC engine core is named by its engine ("System 4"), as a console's core by its console.
                system = Places.ENGINES[key] ?: listed?.system?.takeIf { it.isNotEmpty() }
                    ?: about?.system?.takeIf { it.isNotEmpty() } ?: described?.optString("system")?.takeIf { it.isNotEmpty() }
                    ?: Places.fullName(key),
                name = (listed?.name?.takeIf { it.isNotEmpty() } ?: about?.name?.takeIf { it.isNotEmpty() }
                    ?: described?.optString("name").orEmpty()).let { name ->
                    Places.ENGINES[key]?.let { engine -> listOf(name, engine).filter { it.isNotEmpty() }.joinToString(" · ") } ?: name
                },
                pcEngine = (listed?.kind ?: if (Places.isPcEngine(key)) "pc engine" else "console") == "pc engine",
                builtIn = Places.CORES[key] == CoreStore.coreFile(id) && !File(cores, "$id.disabled").isFile &&
                    File(built, CoreStore.coreFile(id)).isFile,
                builtInDisabled = Places.CORES[key] == CoreStore.coreFile(id) && File(cores, "$id.disabled").isFile &&
                    File(built, CoreStore.coreFile(id)).isFile,
                installed = about,
                installedSize = if (about != null) folderSize(File(cores, id)) else 0L,
                listed = listed,
                pick = listed?.let { CoreStore.pick(it, platform, program) },
                previous = CoreStore.previous(cores, id),
                crashed = CoreStore.crashed(cores, id),
                games = games.sortedBy { it.optString("title") } + notOwned.sortedBy { it.optString("title") },
            )
        }.sortedWith(compareBy({ it.pcEngine }, { it.system.lowercase() }))
        post {
            rows = found
            after()
            if (isFinishing) return@post
            details?.let { console -> if (open == null) open = found.firstOrNull { it.key == console }?.id }
            show()
        }
    }

    // ---- Drawing ----

    private fun shownKinds(): List<Kind> = buildList {
        add(Kind.ANY)
        if (rows.any { !it.pcEngine } && rows.any { it.pcEngine }) { add(Kind.CONSOLES); add(Kind.PC) }
        if (rows.any { it.update }) add(Kind.UPDATES)
    }

    private fun stateOf(row: Row): Pair<String, Boolean> = when {
        working == row.id -> "Installing" to true
        row.id in queue -> "Waiting" to false
        row.crashed -> "Failed to start" to true
        row.update -> "Update · r${row.latest}" to true
        row.installed?.local == true -> "From file" to false
        row.installed != null -> "Installed" to false
        row.builtIn -> "Built-in" to false
        row.needsProgram -> "Update Furoshiki" to true
        else -> "Not installed" to false
    }

    private fun show() {
        val present = rows.mapTo(HashSet()) { it.id }
        marked.retainAll(present)
        val row = open?.let { id -> rows.firstOrNull { it.id == id } }
        if (open != null && row == null && rows.isNotEmpty()) open = null
        showBand()
        column.removeAllViews()
        if (row != null) {
            listBar.visibility = View.GONE
            defaults.visibility = View.GONE
            selectionBar.visibility = View.GONE
            page(row)
            return
        }
        listBar.visibility = View.VISIBLE
        defaults.visibility = View.VISIBLE
        val kinds = shownKinds()
        if (kind !in kinds) kind = Kind.ANY
        chips.removeAllViews()
        for (k in kinds) {
            val said = if (k == Kind.UPDATES) "${k.said} ${rows.count { it.update }}" else k.said
            chips.addView(chip(said, k == kind) { kind = k; show() })
        }
        tools.removeAllViews()
        val updates = rows.filter { it.update }
        if (updates.isNotEmpty()) tools.addView(button("Update all ${updates.size}", strong = true) { install(updates.map { it.id }) })
        tools.addView(button("From file…", strong = false) { pickFile.launch(arrayOf("application/zip", "application/octet-stream", "*/*")) })
        tools.addView(button("Check for updates", strong = false) { fetchIndex() })

        val words = search.text.toString().trim().lowercase()
        val shown = rows.filter { r ->
            when (kind) {
                Kind.ANY -> true
                Kind.CONSOLES -> !r.pcEngine
                Kind.PC -> r.pcEngine
                Kind.UPDATES -> r.update
            } && (words.isEmpty() || words in "${r.system} ${r.name} ${r.id}".lowercase())
        }
        val two = resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
        var line: LinearLayout? = null
        shown.forEachIndexed { at, r ->
            if (!two || at % 2 == 0) {
                line = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
                column.addView(line)
            }
            line!!.addView(cell(r), LinearLayout.LayoutParams(0, WRAP, 1f).apply {
                if (two && at % 2 == 0) marginEnd = dp(16f)
            })
        }
        if (two && shown.size % 2 == 1) line?.addView(View(this), LinearLayout.LayoutParams(0, 1, 1f))
        if (shown.isEmpty() && rows.isNotEmpty()) column.addView(note("No cores match").apply { setPadding(0, dp(16f), 0, 0) })
        showSelectionBar(shown)
        val installedCount = rows.count { it.installed != null || it.builtIn }
        status.text = listOf(
            said.takeIf { it.isNotEmpty() },
            "$installedCount installed",
            rows.count { it.installed == null && !it.builtIn }.takeIf { it > 0 }?.let { "$it more to download" },
            indexNote.takeIf { it.isNotEmpty() },
        ).filterNotNull().joinToString(" · ")
    }

    private fun toggleMark(id: String) {
        if (!marked.remove(id)) marked.add(id)
        show()
    }

    private fun showSelectionBar(shown: List<Row>) {
        selectionBar.removeAllViews()
        if (marked.isEmpty()) {
            selectionBar.visibility = View.GONE
            return
        }
        selectionBar.visibility = View.VISIBLE
        selectionBar.addView(rule())
        val pad = dp(12f)
        val bar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(pad, dp(6f), pad, dp(6f))
        }
        val selectedRows = rows.filter { it.id in marked }
        val left = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }
        left.addView(caps("${marked.size} selected", 11f, accent))
        val allShown = shown.isNotEmpty() && shown.all { it.id in marked }
        left.addView(link(if (allShown) "Clear" else "Select all") {
            if (allShown) marked.clear() else shown.forEach { marked.add(it.id) }
            show()
        }.apply { setPadding(dp(12f), dp(4f), dp(8f), dp(4f)) })
        bar.addView(left, LinearLayout.LayoutParams(0, WRAP, 1f))

        val actions = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }
        val busy = working != null
        val installable = selectedRows.filter {
            ((it.update || it.canInstall) && it.pick?.asset != null) || (it.installed == null && !it.builtIn && it.builtInDisabled)
        }
        if (installable.isNotEmpty() && !busy) {
            val bytes = installable.sumOf { it.pick?.asset?.size ?: 0L }
            val sz = megabytes(bytes)
            val allUpdates = installable.all { it.update }
            val verb = if (allUpdates) "Update" else "Install"
            val count = if (installable.size > 1) " ${installable.size}" else ""
            val label = if (sz.isNotEmpty()) "$verb$count · $sz" else "$verb$count"
            actions.addView(button(label, strong = true) {
                val ids = installable.map { it.id }
                marked.clear()
                install(ids)
            })
        }
        val removable = selectedRows.filter { it.installed != null || it.builtIn }
        if (removable.isNotEmpty() && !busy) {
            val label = if (removable.size > 1) "Remove ${removable.size}…" else "Remove…"
            actions.addView(button(label, strong = false) { askRemoveMany(removable) })
        }
        if (actions.childCount > 0) {
            bar.addView(HorizontalScrollView(this).apply { addView(actions) })
        }
        selectionBar.addView(bar)
    }

    private fun cell(r: Row): View = LinearLayout(this).apply {
        orientation = LinearLayout.HORIZONTAL
        gravity = Gravity.CENTER_VERTICAL
        minimumHeight = dp(64f)
        isFocusable = true
        isClickable = true
        val isMarked = r.id in marked
        if (isMarked) {
            setBackgroundColor(ColorUtils.setAlphaComponent(accent, 36))
        } else {
            background = android.util.TypedValue().let { value ->
                theme.resolveAttribute(android.R.attr.selectableItemBackground, value, true)
                context.getDrawable(value.resourceId)
            }
        }
        setOnClickListener {
            if (marked.isNotEmpty()) {
                toggleMark(r.id)
                return@setOnClickListener
            }
            // A core that is here opens on its options, on the home page; one to install, on its page.
            if ((r.installed != null || r.builtIn) && Places.coreFile(this@CoresActivity, r.key).isFile) {
                HomeScreen.openFromGame(this@CoresActivity, HomeScreen.OPEN_CORE, r.key)
                finish()
            } else {
                open = r.id
                show()
                scroll.scrollTo(0, 0)
            }
        }
        setOnLongClickListener {
            toggleMark(r.id)
            true
        }
        val box = CheckBox(context).apply {
            isChecked = isMarked
            contentDescription = "Select ${r.system}"
            setOnClickListener { toggleMark(r.id) }
        }
        addView(box, LinearLayout.LayoutParams(WRAP, WRAP).apply { marginEnd = dp(4f) })

        val detailsCol = LinearLayout(context).apply { orientation = LinearLayout.VERTICAL }
        val top = LinearLayout(context).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }
        top.addView(body(r.system, 17f), LinearLayout.LayoutParams(0, WRAP, 1f))
        val (said, strong) = stateOf(r)
        top.addView(caps(said, 11f, if (strong) accent else muted))
        detailsCol.addView(top)
        val size = if (r.installed != null) r.installedSize else r.pick?.asset?.size ?: 0L
        val version = r.installed?.let { i -> "r${i.revision}".takeIf { i.revision > 0 } }
        val facts = listOfNotNull(
            r.name.takeIf { it.isNotEmpty() },
            version,
            megabytes(size).takeIf { it.isNotEmpty() },
            r.inLibrary.takeIf { it > 0 }?.let { "$it in library" },
        )
        detailsCol.addView(note(facts.joinToString(" · ")))
        addView(detailsCol, LinearLayout.LayoutParams(0, WRAP, 1f))
        setPadding(0, dp(10f), 0, dp(10f))
    }.let { cell ->
        LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            addView(cell)
            addView(rule())
        }
    }

    private fun page(r: Row) {
        column.addView(body(r.system, 26f).apply { setPadding(0, dp(8f), 0, dp(2f)) })
        val version = r.installed?.let { i -> listOfNotNull(plainVersion(i.upstreamVersion, r.name.ifEmpty { r.id }).takeIf { it.isNotEmpty() }, "r${i.revision}".takeIf { i.revision > 0 }).joinToString(" ") }
        val size = if (r.installed != null) r.installedSize else r.pick?.asset?.size ?: 0L
        val licence = r.installed?.licence?.takeIf { it.isNotEmpty() } ?: r.listed?.licence.orEmpty()
        val engine = Places.ENGINES[r.key]?.takeIf { it.isNotEmpty() }
        column.addView(note(listOfNotNull(r.name.takeIf { it.isNotEmpty() }, version?.takeIf { it.isNotEmpty() },
            engine, megabytes(size).takeIf { it.isNotEmpty() }, licence.takeIf { it.isNotEmpty() }).joinToString(" · ")))
        val links = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        if (r.installed != null || r.builtIn) links.addView(link("Licences") { licences(r) }.apply { setPadding(0, 0, dp(10f), 0) })
        val source = r.installed?.sourceUrl?.takeIf { it.isNotEmpty() } ?: r.listed?.sourceUrl.orEmpty()
        if (source.startsWith("https://")) {
            val commit = r.installed?.sourceCommit?.takeIf { it.isNotEmpty() } ?: r.pick?.release?.sourceCommit.orEmpty()
            links.addView(link("Source code") {
                val address = if (commit.isNotEmpty() && "github.com" in source) "$source/tree/$commit" else source
                runCatching { startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(address))) }
            })
        }
        column.addView(links)

        val actions = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; setPadding(0, dp(8f), 0, dp(8f)) }
        val asset = r.pick?.asset
        val assetSize = asset?.let { megabytes(it.size) }.orEmpty()
        when {
            working == r.id -> actions.addView(button("Cancel", strong = true) { cancelWork() })
            r.id in queue -> actions.addView(button("Cancel", strong = true) {
                queue.remove(r.id)
                batch.complete(r.id, "Cancelled " + r.system)
                show()
            })
            r.update && asset != null -> actions.addView(
                button(if (assetSize.isNotEmpty()) "Update to r${r.latest} · $assetSize" else "Update to r${r.latest}", strong = true) { install(listOf(r.id)) }
            )
            r.canInstall && asset != null -> actions.addView(
                button(
                    if (r.builtIn) (if (assetSize.isNotEmpty()) "Install r${r.latest} · $assetSize" else "Install r${r.latest}")
                    else (if (assetSize.isNotEmpty()) "Install · $assetSize" else "Install"),
                    strong = true
                ) { install(listOf(r.id)) }
            )
            r.installed == null && !r.builtIn && r.builtInDisabled -> actions.addView(
                button("Install", strong = true) { install(listOf(r.id)) }
            )
        }
        if (r.previous != null && working != r.id) {
            actions.addView(button(if (r.previous > 0) "Roll back to r${r.previous}" else "Roll back", strong = false) { askRollBack(r) })
        }
        if ((r.installed != null || r.builtIn) && working != r.id) {
            actions.addView(button("Remove…", strong = false) { askRemove(r) })
        }
        if (actions.childCount > 0) column.addView(HorizontalScrollView(this).apply { addView(actions) })

        val notices = ArrayList<Pair<String, Boolean>>()
        if (r.crashed) notices += "The ${r.system} core stopped while starting last time." +
            (if (r.previous != null) " Roll it back, or install it again." else " Install it again.") to true
        if (r.needsProgram && r.installed == null) notices += "Needs Furoshiki ${r.pick?.needsProgram} or newer." to true
        if (r.installed?.local == true) notices += "Installed from a file." to false
        if (r.builtIn && r.installed == null) notices += "Bundled with Furoshiki." to false
        if (r.builtIn && r.installed != null) notices += "Overrides the bundled core." to false
        for ((text, strong) in notices) column.addView(body(text, 14f).apply {
            if (!strong) setTextColor(muted)
            setPadding(0, dp(4f), 0, dp(4f))
        })

        fun fact(label: String, value: String) {
            if (value.isEmpty()) return
            column.addView(caps(label, 11f, muted).apply { setPadding(0, dp(12f), 0, dp(2f)) })
            column.addView(body(value, 15f))
        }
        fact("Runs on", r.listed?.runsOn.orEmpty())
        fact("Saves", r.listed?.savesNote.orEmpty())
        val notes = r.pick?.release?.notes.orEmpty()
        if (r.update && notes.isNotEmpty()) {
            column.addView(LinearLayout(this).apply {
                orientation = LinearLayout.VERTICAL
                setPadding(dp(14f), dp(10f), dp(14f), dp(12f))
                setBackgroundColor(ColorUtils.blendARGB(ground, ink, 0.07f))
                addView(caps("New in r${r.latest}", 11f, muted))
                addView(body(notes, 15f).apply { setPadding(0, dp(4f), 0, 0) })
            }, LinearLayout.LayoutParams(MATCH, WRAP).apply { topMargin = dp(14f) })
        }

        if (r.games.isNotEmpty()) {
            column.addView(caps("Games", 11f, muted).apply { setPadding(0, dp(18f), 0, dp(4f)) })
            for (game in r.games) {
                val line = LinearLayout(this).apply {
                    orientation = LinearLayout.HORIZONTAL
                    gravity = Gravity.CENTER_VERTICAL
                    minimumHeight = dp(44f)
                }
                line.addView(body(game.optString("title"), 15f), LinearLayout.LayoutParams(0, WRAP, 1f))
                line.addView(caps(when {
                    game.optBoolean("notInLibrary") -> "Not in library · " + game.optString("id")
                    game.optBoolean("script") -> game.optString("id")
                    else -> "No game script"
                }, 11f, muted))
                column.addView(line)
                column.addView(rule())
            }
            column.addView(note("${r.inLibrary} in library · ${r.supported} with a game script").apply { setPadding(0, dp(8f), 0, 0) })
        }
        status.text = said.ifEmpty { indexNote }
    }

    private fun showBand() {
        val id = working
        if (id == null) {
            band.visibility = View.GONE
            return
        }
        band.visibility = View.VISIBLE
        val system = rows.firstOrNull { it.id == id }?.system ?: id
        val waiting = if (queue.isEmpty()) "" else " · ${queue.size} more waiting"
        bandText.text = if (workTotal > 0) {
            "Installing $system · ${megabytes(workDone).ifEmpty { "0 MB" }} of ${megabytes(workTotal)}$waiting"
        } else "Installing $system$waiting"
        bandBar.progress = if (workTotal > 0) (workDone.coerceIn(0L, workTotal) * 1000 / workTotal).toInt().coerceIn(0, 1000) else 0
    }

    // ---- Work ----

    private fun install(ids: List<String>) {
        if (working == null && !returnOnInstall) batch.clear()
        batch.request(ids)
        for (id in ids) if (id != working && id !in queue) queue.addLast(id)
        next()
        show()
    }

    private fun cancelWork() {
        cancel = true
        for (id in queue) batch.complete(id, "Cancelled " + (rows.firstOrNull { it.id == id }?.system ?: id))
        queue.clear()
        show()
    }

    private fun next() {
        if (working != null) return
        val id = queue.removeFirstOrNull() ?: return
        val row = rows.firstOrNull { it.id == id }
        val release = row?.pick?.release
        val asset = row?.pick?.asset
        working = id
        workDone = 0
        workTotal = asset?.size ?: 0L
        cancel = false
        said = batch.message("")
        if (row != null && (release == null || asset == null) && row.builtInDisabled) {
            submit {
                try {
                    CoreStore.locked(cores) {
                        if (!File(cores, "$id.disabled").delete()) throw CoreStore.CoreError("couldn't enable the core")
                    }
                    finished("Installed the ${row.system} core", success = true)
                } catch (e: Exception) {
                    finished("Couldn't install the ${row.system} core: ${e.message ?: e.javaClass.simpleName}")
                }
            }
            return
        }
        if (row == null || release == null || asset == null) {
            finished("No download available for " + (row?.system ?: id))
            return
        }
        submit { runInstall(row, release, asset) }
    }

    private fun finished(text: String, success: Boolean = false) = post {
        val id = working ?: return@post
        batch.complete(id, if (success) null else text)
        working = null
        said = batch.message(text)
        if (queue.isNotEmpty()) {
            next()
        } else {
            submit {
                readRows {
                    if (working != null || queue.isNotEmpty()) return@readRows
                    // Keep partial results visible and select only the unfinished downloads for retry.
                    marked.addAll(batch.failedIds)
                    val installed = rows.filter { it.installed != null || it.builtIn }
                    val targetReady = details.isNullOrEmpty() || installed.any { it.key == details }
                    if (returnOnInstall && targetReady && batch.ready(installed.map { it.id }.toSet())) {
                        setResult(RESULT_OK)
                        finish()
                    }
                }
            }
        }
        show()
    }

    /** One install from the index (on the worker). */
    private fun runInstall(row: Row, release: CoreStore.Release, asset: CoreStore.Asset) {
        val part = File(cores, ".tmp/${row.id}-r${release.revision}.zip.part")
        val fresh = File(cores, "${row.id}.new")
        try {
            if (!CoreStore.roomFor(cores, asset.size, asset.unpackedSize)) {
                return finished("Couldn't download the ${row.system} core: not enough free space")
            }
            var shown = 0L
            CoreStore.download(asset.url, part, { done ->
                if (done - shown > (256L shl 10) || done == asset.size) {
                    shown = done
                    post { workDone = done; showBand() }
                }
            }) { cancel || isDestroyed }
            if (CoreStore.sha256(part) != asset.sha256) {
                part.delete()
                throw CoreStore.CoreError("the download was damaged (its checksum didn't match). Try again")
            }
            val maxCap = 2L shl 30
            val cap = if (asset.unpackedSize > 0) {
                maxOf(minOf(maxCap, if (asset.unpackedSize > maxCap / 2) maxCap else asset.unpackedSize * 2), 64L shl 20)
            } else 512L shl 20
            CoreStore.locked(cores) {
                CoreStore.safeUnpack(part, fresh, cap)
                CoreStore.checkFolder(fresh, row.id, program)
                CoreStore.place(cores, row.id)
            }
            part.delete()
            finished("Installed the ${row.system} core, r${release.revision}", success = true)
        } catch (e: CoreStore.Cancelled) {
            part.delete()
            finished("Cancelled " + row.system)
        } catch (e: Exception) {
            part.delete()
            fresh.deleteRecursively()
            Log.w("Furoshiki", "cores: ${row.id}: ${e.message}")
            finished("Couldn't install the ${row.system} core: ${e.message ?: e.javaClass.simpleName}")
        }
    }

    // ---- From a file ----

    private fun fromFile(uri: Uri) {
        if (working != null || readingFile) {
            said = "Couldn't install from a file: another core is being installed. Try again when it is done"
            show()
            return
        }
        readingFile = true
        val name = runCatching {
            contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
                if (c.moveToFirst()) c.getString(0) else null
            }
        }.getOrNull() ?: uri.lastPathSegment.orEmpty()
        val size = runCatching {
            contentResolver.query(uri, arrayOf(OpenableColumns.SIZE), null, null, null)?.use { c ->
                if (c.moveToFirst()) c.getLong(0) else 0L
            }
        }.getOrNull() ?: 0L
        said = "Reading $name…"
        show()
        submit {
            val copy = File(cores, ".tmp/from-file.zip")
            try {
                cores.mkdirs()
                val need = if (size > 0) (if (size > Long.MAX_VALUE / 5) Long.MAX_VALUE else size * 5 / 2) else 0L
                if (need > 0 && cores.usableSpace < need) throw CoreStore.CoreError("not enough free space")
                copy.parentFile?.mkdirs()
                contentResolver.openInputStream(uri)?.use { input -> copy.outputStream().use { input.copyTo(it) } }
                    ?: throw CoreStore.CoreError("the file can't be read")
                val about = CoreStore.peek(copy)
                post {
                    readingFile = false
                    if (isFinishing || isDestroyed) {
                        submit { copy.delete() }
                    } else {
                        askFile(copy, name, about)
                    }
                }
            } catch (e: Exception) {
                copy.delete()
                post {
                    readingFile = false
                    said = "Couldn't install from $name: ${e.message ?: e.javaClass.simpleName}"
                    show()
                }
            }
        }
    }

    private fun askFile(copy: File, name: String, about: CoreStore.Installed) {
        val system = about.system.ifEmpty { about.name.ifEmpty { about.id } }
        val revision = if (about.revision > 0) " (r${about.revision})" else ""
        said = ""
        show()
        showDialog(
            MaterialAlertDialogBuilder(this)
                .setTitle("Install the $system core$revision from $name?")
                .setMessage("This file didn't come from Furoshiki. Only install cores from people you trust.")
                .setPositiveButton("Install") { _, _ ->
                    if (working != null) {
                        submit { copy.delete() }
                        said = "Couldn't install from a file: another core is being installed. Try again when it is done"
                        show()
                        return@setPositiveButton
                    }
                    if (!returnOnInstall) batch.clear()
                    batch.request(listOf(about.id))
                    working = about.id
                    workDone = 0
                    workTotal = 0
                    show()
                    submit {
                        val fresh = File(cores, "${about.id}.new")
                        try {
                            CoreStore.locked(cores) {
                                CoreStore.safeUnpack(copy, fresh, 512L shl 20)
                                CoreStore.checkFolder(fresh, about.id, program)
                                CoreStore.markLocal(fresh)
                                CoreStore.place(cores, about.id)
                            }
                            finished("Installed the $system core$revision from $name", success = true)
                        } catch (e: Exception) {
                            fresh.deleteRecursively()
                            finished("Couldn't install the $system core: ${e.message ?: e.javaClass.simpleName}")
                        } finally {
                            copy.delete()
                        }
                    }
                }
                .setNegativeButton("Cancel") { _, _ -> submit { copy.delete() } }
                .setOnCancelListener { submit { copy.delete() } }
        )
    }

    // ---- Remove and roll back ----

    private fun askRemove(r: Row) {
        showDialog(
            MaterialAlertDialogBuilder(this)
                .setTitle("Remove the ${r.system} core?")
                .setMessage("Your games, saves and settings will be kept.")
                .setPositiveButton("Remove") { _, _ ->
                    marked.remove(r.id)
                    change(r, "Removed the ${r.system} core") { CoreStore.remove(cores, r.id) }
                }
                .setNegativeButton("Cancel", null)
        )
    }

    private fun askRemoveMany(targets: List<Row>) {
        if (targets.isEmpty()) return
        if (targets.size == 1) {
            askRemove(targets[0])
            return
        }
        showDialog(
            MaterialAlertDialogBuilder(this)
                .setTitle("Remove ${targets.size} cores?")
                .setMessage("Your games, saves and settings will be kept.")
                .setPositiveButton("Remove") { _, _ ->
                    marked.clear()
                    submit {
                        val result = try {
                            CoreStore.locked(cores) {
                                for (r in targets) CoreStore.remove(cores, r.id)
                            }
                            "Removed ${targets.size} cores"
                        } catch (e: Exception) {
                            "Couldn't remove the selected cores: ${e.message ?: e.javaClass.simpleName}"
                        }
                        post { said = result }
                        readRows()
                    }
                }
                .setNegativeButton("Cancel", null)
        )
    }

    private fun askRollBack(r: Row) {
        val to = if ((r.previous ?: 0) > 0) " to r${r.previous}" else ""
        showDialog(
            MaterialAlertDialogBuilder(this)
                .setTitle("Roll back ${r.system} core$to?")
                .setPositiveButton("Roll back") { _, _ -> change(r, "Rolled the ${r.system} core back$to") { CoreStore.rollBack(cores, r.id) } }
                .setNegativeButton("Cancel", null)
        )
    }

    private fun change(r: Row, done: String, work: () -> Unit) {
        submit {
            val result = try {
                CoreStore.locked(cores) { work() }
                done
            } catch (e: Exception) {
                "Couldn't change the ${r.system} core: ${e.message ?: e.javaClass.simpleName}"
            }
            post { said = result }
            readRows()
        }
    }

    private fun licences(r: Row) {
        startActivity(Intent(this, LicencesActivity::class.java).putExtra(LicencesActivity.EXTRA_CORE, if (r.installed != null) r.id else ""))
    }

    companion object {
        /**
         * A core's version as it is shown, without the build's name some cores add ("1.20.4 (PPSSPP Reader)"
         * is "1.20.4"), and nothing when what is left has no number in it ("xsystem4 (Furoshiki)").
         */
        fun plainVersion(version: String, name: String = ""): String =
            version.replace(Regex(""" \([^()]*(reader|furoshiki)\)$""", RegexOption.IGNORE_CASE), "")
                .takeIf { said -> said.any { it.isDigit() } && !said.equals(name, ignoreCase = true) }.orEmpty()

        /** A core's page to open at once, by its id. */
        const val EXTRA_CORE = "core"
        /**
         * The page of the core of this console, from that core's options (the home page's
         * Settings › Cores › a core): Back goes back to the options, not to the list.
         */
        const val EXTRA_CONSOLE = "console"
        /** Finish and return to the caller once the requested core(s) finish installing. */
        const val EXTRA_RETURN_ON_INSTALL = "return_on_install"
        /** Core ids to queue for download automatically once the index loads. */
        const val EXTRA_AUTO_INSTALL = "auto_install"
    }
}


/** Main-thread results for a group of installs. A retry replaces only that core's result. */
internal class CoreInstallBatch {
    private val requested = mutableSetOf<String>()
    private val failures = linkedMapOf<String, String>()
    val failedIds: Set<String> get() = failures.keys

    fun clear() {
        requested.clear()
        failures.clear()
    }

    fun request(ids: Collection<String>) {
        requested.addAll(ids)
    }

    fun complete(id: String, error: String?) {
        if (error == null) failures.remove(id) else failures[id] = error
    }

    fun message(fallback: String) = failures.values.joinToString(" · ").ifEmpty { fallback }

    fun ready(installed: Set<String>) =
        requested.isNotEmpty() && failures.isEmpty() && installed.containsAll(requested)
}
