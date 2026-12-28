// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.pm.PackageManager
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.os.Bundle
import android.text.InputType
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.EditText
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import com.google.android.material.color.MaterialColors
import java.util.concurrent.Executors
import org.readers.app.R
import org.readers.app.reader.NativeLogic
import org.readers.app.reader.ReaderSettings
import org.readers.app.reader.anki.AnkiApp
import org.readers.app.reader.anki.AnkiClient
import org.readers.app.reader.anki.AnkiConnectClient
import org.readers.app.reader.anki.AnkiDroidClient
import org.readers.app.reader.anki.AnkiRefusal
import org.readers.app.reader.anki.CardBuilder
import org.readers.app.reader.anki.CardJob
import org.readers.app.reader.anki.CardQueue
import org.readers.app.reader.dict.DictionaryCategories
import org.readers.app.reader.dict.DictionaryStore
import org.readers.app.reader.mining.Miner

/**
 * Configures Anki card export: destination (AnkiDroid or AnkiConnect), deck, note type, and
 * field templates.
 *
 * Uses the native settings row layout (label on the left, current value on the right, hairline
 * divider) with themed [ReaderSheet] dialogs for selection and editing. Field editor sheets show
 * the template input above clickable marker rows. Less common options (tags, duplicate handling)
 * are grouped under More. Changes are persisted on Save, except connection target and address
 * which are saved on Connect.
 */
/** The highlights: the name in a field's style, the label. */
private val HIGHLIGHTS = listOf(
    "yellow" to R.string.reader_anki_highlight_yellow,
    "green" to R.string.reader_anki_highlight_green,
    "blue" to R.string.reader_anki_highlight_blue,
    "pink" to R.string.reader_anki_highlight_pink,
)

class AnkiSetupActivity : ReaderScreen() {
    override val titleRes = R.string.reader_anki_setup

    private val worker = Executors.newSingleThreadExecutor()

    /** Each installed dictionary of terms has a marker of its own ({single-glossary-...}); read once, off the main thread. */
    @Volatile
    private var dictionaryMarkers: List<Pair<String, String>> = emptyList()
    /** Enabled term dictionaries in configured order, grouped by their Anki card category. */
    @Volatile
    private var ofCategory: Map<String?, List<String>> = emptyMap()
    private lateinit var settings: ReaderSettings

    /** A row of the screen: its name, and what it is set to. */
    private class Row(val view: View, val name: TextView, val value: TextView)

    private lateinit var waitingRow: Row
    private lateinit var targetRow: Row
    private lateinit var urlRow: Row
    private lateinit var keyRow: Row
    private lateinit var connectRow: Row
    private lateinit var status: TextView
    private lateinit var deckRow: Row
    private lateinit var modelRow: Row
    private lateinit var fieldsHead: View
    private lateinit var fieldsBox: LinearLayout
    private lateinit var suggestButton: TextView
    private lateinit var categoriesNote: TextView
    private lateinit var moreRow: Row
    private lateinit var moreBox: LinearLayout
    private lateinit var tagsRow: Row
    private lateinit var previewButton: TextView
    private var preview: CardPreview? = null
    private lateinit var duplicatesSwitch: SquareSwitch
    private lateinit var anywhereSwitch: SquareSwitch
    private lateinit var updateSwitch: SquareSwitch

    // What the screen shows, written by Save.
    private var target = ReaderSettings.ANKI_ANKIDROID
    /** The Android Anki app, when [target] is one. */
    private var app: AnkiApp = AnkiDroidClient.ANKIDROID
    private var url = ""
    private var key = ""
    private var tags = ""
    private var deck: String? = null
    private var connected = false

    private var client: AnkiClient? = null
    private var decks: List<String> = emptyList()
    private var models: List<String> = emptyList()
    /** The shown note type's fields, in Anki's order, with what each receives. */
    private val templates = LinkedHashMap<String, String>()
    private val fieldValues = HashMap<String, TextView>()
    /** The style of each field that has one, by the field's name. */
    private val styles = HashMap<String, String>()

    /** Templates per note type while the screen is open, so switching type keeps what was typed. */
    private val drafts = HashMap<String, Map<String, String>>()
    private var shownModel: String? = null

    private val askPermission =
        registerForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
            if (granted) connect() else say(getString(R.string.reader_ankidroid_permission, app.label))
        }

    /** Whether the user changed something here, and what the screen held before that. */
    private var touched = false
    private var kept = ""

    private fun held() = listOf(deck, shownModel, templates, styles, tags, duplicatesSwitch.isChecked, anywhereSwitch.isChecked, updateSwitch.isChecked).toString()

    /**
     * Whether leaving would lose something: what the user changed, a destination's address that
     * was typed and not connected to, or the first setup as it was filled in.
     */
    private fun unsaved(): Boolean =
        (touched && held() != kept) || url != settings.ankiConnectUrl || key != settings.ankiConnectKey ||
            (connected && settings.ankiModel.isEmpty() && templates.isNotEmpty())

    /** Back with something unsaved: asked, never dropped. */
    private fun leave() {
        if (!unsaved()) return finish()
        val sheet = sheet(getString(R.string.reader_anki_unsaved))
        sheet.button(getString(R.string.reader_dict_cancel))
        sheet.button(getString(R.string.reader_anki_discard_changes)) { finish() }
        sheet.button(getString(R.string.reader_anki_save), strong = true) { save() }
        showSheet(sheet)
    }

    private fun colour(attribute: Int) = MaterialColors.getColor(content, attribute)

    /** The screen's faces, as it was dressed: a sheet over it is drawn in the same. */
    private fun sheet(title: CharSequence, capitals: Boolean = true) =
        ReaderSheet(this, title, targetRow.name.typeface, targetRow.value.typeface, capitals)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        settings = ReaderSettings(this)
        onBackPressedDispatcher.addCallback(this, object : androidx.activity.OnBackPressedCallback(true) {
            override fun handleOnBackPressed() = leave()
        })
        val column = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(0, dp(4f), 0, dp(24f))
        }
        val scroll = ScrollView(this)
        scroll.addView(column, ViewGroup.LayoutParams(MATCH, WRAP))
        content.addView(scroll, LinearLayout.LayoutParams(MATCH, 0, 1f))

        waitingRow = row(column, getString(R.string.reader_anki_waiting)) { showWaiting() }
        waitingRow.view.visibility = View.GONE
        targetRow = row(column, getString(R.string.reader_anki_target)) { chooseTarget() }
        urlRow = row(column, getString(R.string.reader_anki_url)) {
            type(getString(R.string.reader_anki_url), url, getString(R.string.reader_anki_url_hint),
                InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_URI) {
                url = it.trim()
                connected = false
                refresh()
            }
        }
        keyRow = row(column, getString(R.string.reader_anki_key)) {
            type(getString(R.string.reader_anki_key), key, getString(R.string.reader_anki_optional),
                InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD) {
                key = it
                connected = false
                refresh()
            }
        }
        connectRow = row(column, getString(R.string.reader_anki_connection), sign = 0) { connect() }
        status = note("").apply {
            setPadding(side(14f), dp(8f), side(14f), dp(4f))
            visibility = View.GONE
        }
        column.addView(status)
        deckRow = row(column, getString(R.string.reader_anki_deck)) {
            choose(getString(R.string.reader_anki_deck), decks, deck) {
                deck = it
                touched = true
                refresh()
            }
        }
        modelRow = row(column, getString(R.string.reader_anki_model)) {
            choose(getString(R.string.reader_anki_model), models, shownModel) {
                touched = true
                loadFields(it)
            }
        }

        // The fields' head: its name in the screen's small capitals, and at its right the way to
        // fill them from their names again.
        fieldsHead = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(side(14f), dp(22f), dp(8f), dp(2f))
            addView(capitals(getString(R.string.reader_anki_fields)), LinearLayout.LayoutParams(0, WRAP, 1f))
            suggestButton = capitals(getString(R.string.reader_anki_suggest)).apply {
                gravity = Gravity.CENTER
                minimumHeight = dp(48f)
                setPadding(dp(12f), 0, dp(12f), 0)
                isFocusable = true
                isClickable = true
                setBackgroundResource(ripple())
                setOnClickListener { suggest() }
            }
            addView(suggestButton)
        }
        column.addView(fieldsHead)
        fieldsBox = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        column.addView(fieldsBox)
        categoriesNote = note("").apply {
            setPadding(side(14f), dp(10f), side(14f), 0)
            visibility = View.GONE
        }
        column.addView(categoriesNote)

        column.addView(spacer(14f))
        moreRow = row(column, getString(R.string.reader_anki_more)) {
            moreBox.visibility = if (moreBox.visibility == View.VISIBLE) View.GONE else View.VISIBLE
            refresh()
        }
        moreBox = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            visibility = View.GONE
        }
        column.addView(moreBox)
        tagsRow = row(moreBox, getString(R.string.reader_anki_tags)) {
            // What a tag can take from the line read, as buttons, as on the desktop's Anki setup.
            type(getString(R.string.reader_anki_tags), tags, "furoshiki {source} {console} {speaker}",
                InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS,
                words = listOf(
                    getString(R.string.reader_anki_tag_game) to "{source}",
                    getString(R.string.reader_anki_tag_console) to "{console}",
                    getString(R.string.reader_anki_tag_speaker) to "{speaker}",
                )) {
                tags = it.trim()
                touched = true
                refresh()
            }
        }
        duplicatesSwitch = switchRow(moreBox, getString(R.string.reader_anki_allow_duplicates))
        anywhereSwitch = switchRow(moreBox, getString(R.string.reader_anki_duplicates_anywhere))
        updateSwitch = switchRow(moreBox, getString(R.string.reader_anki_update_existing))

        // Save stays at the screen's foot, whatever the list is scrolled to.
        content.addView(
            View(this).apply { setBackgroundColor(colour(com.google.android.material.R.attr.colorOutlineVariant)) },
            LinearLayout.LayoutParams(MATCH, 1)
        )
        content.addView(
            LinearLayout(this).apply {
                gravity = Gravity.END
                setPadding(side(14f), dp(10f), side(14f), dp(10f))
                previewButton = capitals(getString(R.string.reader_anki_preview_open)).apply {
                    setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
                    gravity = Gravity.CENTER
                    minimumHeight = dp(48f)
                    setPadding(dp(26f), 0, dp(26f), 0)
                    setTextColor(colour(com.google.android.material.R.attr.colorOnSurface))
                    setBackgroundResource(ripple())
                    isFocusable = true
                    isClickable = true
                    visibility = View.GONE
                    setOnClickListener { openPreview() }
                }
                addView(previewButton)
                addView(capitals(getString(R.string.reader_anki_save)).apply {
                    setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
                    gravity = Gravity.CENTER
                    minimumHeight = dp(48f)
                    setPadding(dp(26f), 0, dp(26f), 0)
                    setTextColor(colour(com.google.android.material.R.attr.colorOnPrimary))
                    setBackgroundColor(colour(com.google.android.material.R.attr.colorPrimary))
                    isFocusable = true
                    isClickable = true
                    setOnClickListener { save() }
                })
            },
            LinearLayout.LayoutParams(MATCH, WRAP)
        )

        restore()
        refresh()
        worker.execute {
            val terms = runCatching {
                DictionaryStore.get(applicationContext).database.dictionaries().filter { it.termCount > 0 }
            }.getOrDefault(emptyList())
            // Not a game's own names dictionary: there is one a game, and {name-glossary} is theirs.
            dictionaryMarkers = CardBuilder.singleGlossaryMarkers(terms.filter { it.scope.isEmpty() }.map { it.title })
            val chosen = settings.dictionaryCategories
            ofCategory = terms.filter { it.enabled }
                .groupBy({ DictionaryCategories.of(it.title, chosen, it.scope.isNotEmpty()) }, { it.title })
            runOnUiThread { if (!isFinishing && !isDestroyed) sayCategories() }
        }
        // Connect automatically when no permission prompt is needed; requesting AnkiDroid access
        // waits for an explicit tap on Connection.
        connect(mayAsk = false)
        countWaiting()
    }

    override fun onDestroy() {
        preview?.dismiss()
        worker.shutdown()
        super.onDestroy()
    }

    // ---- The screen's rows ----

    private fun ripple(): Int {
        val value = TypedValue()
        theme.resolveAttribute(android.R.attr.selectableItemBackground, value, true)
        return value.resourceId
    }

    /** The screen's margin, and what a row keeps clear inside it. */
    private fun side(inside: Float) = resources.getDimensionPixelSize(R.dimen.shelf_margin) + dp(inside)

    /** Words in the screen's small tracked capitals (the id is the one the screen dresses in that face). */
    private fun capitals(said: CharSequence) = TextView(this).apply {
        id = android.R.id.summary
        text = said
        isAllCaps = true
        letterSpacing = .1f
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f)
        setTextColor(colour(com.google.android.material.R.attr.colorOnSurfaceVariant))
    }

    /** A row as the settings draw one (layout/shelf_preference): the name, what it is set to, a hairline. */
    private fun row(into: LinearLayout, name: CharSequence, widget: View? = null, sign: Int = R.drawable.ic_reader_x_list, tap: () -> Unit): Row {
        val line = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = dp(52f)
            setPadding(dp(14f), 0, dp(10f), 0)
            isFocusable = true
            isClickable = true
            setBackgroundResource(R.drawable.reader_row_ground)
            setOnClickListener { tap() }
        }
        val title = TextView(this).apply {
            text = name
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
            setTextColor(colour(com.google.android.material.R.attr.colorOnSurface))
            setPadding(0, dp(12f), 0, dp(12f))
        }
        val value = capitals("").apply {
            letterSpacing = .08f
            gravity = Gravity.END
            maxLines = 2
            ellipsize = android.text.TextUtils.TruncateAt.END
        }
        line.addView(title, LinearLayout.LayoutParams(WRAP, WRAP))
        line.addView(value, LinearLayout.LayoutParams(0, WRAP, 1f).apply { marginStart = dp(18f) })
        val end = widget ?: ImageView(this).apply {
            setImageResource(sign)
            setColorFilter(colour(com.google.android.material.R.attr.colorOnSurfaceVariant))
        }
        line.addView(end, LinearLayout.LayoutParams(WRAP, WRAP).apply { marginStart = dp(12f) })
        val whole = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        val side = resources.getDimensionPixelSize(R.dimen.shelf_margin)
        whole.addView(line, LinearLayout.LayoutParams(MATCH, WRAP).apply {
            marginStart = side
            marginEnd = side
        })
        whole.addView(
            View(this).apply { setBackgroundColor(colour(com.google.android.material.R.attr.colorOutlineVariant)) },
            LinearLayout.LayoutParams(MATCH, 1).apply {
                marginStart = side
                marginEnd = side
            }
        )
        into.addView(whole, LinearLayout.LayoutParams(MATCH, WRAP))
        return Row(whole, title, value)
    }

    private fun switchRow(into: LinearLayout, name: CharSequence): SquareSwitch {
        val switch = SquareSwitch(this).apply {
            isClickable = false
            isFocusable = false
        }
        row(into, name, switch) {
            switch.isChecked = !switch.isChecked
            touched = true
        }
        return switch
    }

    /** A value typed in a sheet. */
    private fun type(title: String, value: String, hint: String, type: Int, help: String? = null,
                     words: List<Pair<String, String>> = emptyList(), take: (String) -> Unit) {
        val sheet = sheet(title)
        if (help != null) sheet.note(help)
        val editor = sheet.edit(value, hint, type)
        if (words.isNotEmpty()) sheet.toggles(words)
        editor.setOnEditorActionListener { _, _, _ ->
            take(editor.text.toString())
            sheet.dismiss()
            true
        }
        sheet.button(getString(android.R.string.cancel))
        sheet.button(getString(android.R.string.ok), strong = true) { take(editor.text.toString()) }
        showSheet(sheet)
    }

    /** One of Anki's names chosen in a sheet; without a connection the tap asks for one. */
    private fun choose(title: String, from: List<String>, now: String?, take: (String) -> Unit) {
        if (from.isEmpty()) {
            connect()
            return
        }
        val sheet = sheet(title)
        for (one in from) sheet.row(one, chosen = one == now) { take(one) }
        showSheet(sheet)
    }

    private fun chooseTarget() {
        val sheet = sheet(getString(R.string.reader_anki_target))
        fun take(value: String, androidApp: AnkiApp?) {
            if (target == value && (androidApp == null || androidApp == app)) return
            target = value
            if (androidApp != null) app = androidApp
            connected = false
            client = null
            say("")
            refresh()
            connect()
        }
        fun one(value: String, label: Int) = sheet.row(getString(label), chosen = target == value) {
            take(value, null)
        }
        // Each Android Anki app that is installed; AnkiDroid when none is, so that it can be chosen.
        val androidApps = AnkiDroidClient.installedApps(this).ifEmpty { listOf(AnkiDroidClient.ANKIDROID) }
        for (each in androidApps) {
            val chosen = target == ReaderSettings.ANKI_ANKIDROID && each == app
            sheet.row(each.label, chosen = chosen) { take(ReaderSettings.ANKI_ANKIDROID, each) }
        }
        one(ReaderSettings.ANKI_ANKICONNECT, R.string.reader_anki_target_ankiconnect)
        one(ReaderSettings.ANKI_NONE, R.string.reader_anki_target_none)
        showSheet(sheet)
    }

    private fun targetName(): String = when (target) {
        ReaderSettings.ANKI_ANKIDROID -> app.label
        ReaderSettings.ANKI_ANKICONNECT -> getString(R.string.reader_anki_target_ankiconnect)
        else -> getString(R.string.reader_anki_target_none)
    }

    /** Updates the status message below Connection (error or next step), hiding it when empty. */
    private fun say(said: CharSequence) {
        status.text = said
        status.visibility = if (said.isEmpty()) View.GONE else View.VISIBLE
    }

    /** Every row's value and whether it is there, from what the screen holds. */
    private fun refresh() {
        previewButton.visibility = if (client != null && target != ReaderSettings.ANKI_NONE && templates.isNotEmpty()) View.VISIBLE else View.GONE
        val off = target == ReaderSettings.ANKI_NONE
        val computer = target == ReaderSettings.ANKI_ANKICONNECT
        targetRow.value.text = targetName()
        urlRow.view.visibility = if (computer) View.VISIBLE else View.GONE
        keyRow.view.visibility = if (computer) View.VISIBLE else View.GONE
        urlRow.value.isAllCaps = false
        urlRow.value.text = url
        keyRow.value.text = if (key.isEmpty()) getString(R.string.reader_anki_optional) else "•".repeat(key.length.coerceAtMost(12))
        for (row in listOf(connectRow, deckRow, modelRow)) row.view.visibility = if (off) View.GONE else View.VISIBLE
        if (off) status.visibility = View.GONE
        deckRow.value.isAllCaps = deck == null
        modelRow.value.isAllCaps = shownModel == null
        deckRow.value.text = deck ?: getString(R.string.reader_anki_not_chosen)
        modelRow.value.text = shownModel ?: getString(R.string.reader_anki_not_chosen)
        val fields = !off && templates.isNotEmpty()
        fieldsHead.visibility = if (fields) View.VISIBLE else View.GONE
        fieldsBox.visibility = if (fields) View.VISIBLE else View.GONE
        for ((name, view) in fieldValues) {
            val content = templates[name].orEmpty()
            view.text = content.ifEmpty { "–" }
            view.alpha = if (content.isEmpty()) .5f else 1f
        }
        moreRow.view.visibility = if (off) View.GONE else View.VISIBLE
        if (off) moreBox.visibility = View.GONE
        // What is behind it, until it is opened.
        moreRow.value.text = if (moreBox.visibility == View.VISIBLE) "" else
            getString(R.string.reader_anki_tags) + " · " + getString(R.string.reader_anki_duplicates_short)
        tagsRow.value.isAllCaps = false
        tagsRow.value.text = tags
        if (!touched) kept = held()
        sayCategories()
    }

    private fun restore() {
        target = when (settings.ankiTransport) {
            ReaderSettings.ANKI_ANKICONNECT -> ReaderSettings.ANKI_ANKICONNECT
            ReaderSettings.ANKI_NONE -> ReaderSettings.ANKI_NONE
            else -> ReaderSettings.ANKI_ANKIDROID
        }
        app = AnkiDroidClient.chosenApp(this)
        url = settings.ankiConnectUrl
        key = settings.ankiConnectKey
        tags = settings.ankiTags
        deck = settings.ankiDeck.ifEmpty { null }
        duplicatesSwitch.isChecked = settings.ankiAllowDuplicates
        anywhereSwitch.isChecked = settings.ankiDuplicatesAnywhere
        updateSwitch.isChecked = settings.ankiUpdateExisting
        styles.putAll(CardBuilder.parseMapping(settings.ankiFieldStyles))
        if (settings.ankiModel.isNotEmpty()) {
            drafts[settings.ankiModel] = CardBuilder.parseMapping(settings.ankiFieldMap)
        }
    }

    // ---- Connecting ----

    /**
     * Connects to where cards go. With [mayAsk], AnkiDroid's permission dialog is shown if
     * access was not given yet; without it, the line under Connection says to tap it.
     */
    private fun connect(mayAsk: Boolean = true) {
        client = null
        connected = false
        if (mayAsk) rememberTarget()
        when (target) {
            ReaderSettings.ANKI_NONE -> {
                say("")
                refresh()
                return
            }

            ReaderSettings.ANKI_ANKIDROID -> {
                if (!AnkiDroidClient.isInstalled(this, app)) {
                    say(getString(R.string.reader_ankidroid_missing, app.label))
                    setConnection(R.string.reader_anki_not_connected)
                    return
                }
                if (checkSelfPermission(app.permission) != PackageManager.PERMISSION_GRANTED) {
                    if (mayAsk) {
                        askPermission.launch(app.permission)
                    } else {
                        say(getString(R.string.reader_ankidroid_permission, app.label))
                    }
                    setConnection(R.string.reader_anki_not_connected)
                    return
                }
            }
        }
        val candidate: AnkiClient = if (target == ReaderSettings.ANKI_ANKIDROID) {
            AnkiDroidClient(applicationContext, app)
        } else {
            if (url.isEmpty()) {
                if (mayAsk) say(getString(R.string.reader_anki_url_missing))
                setConnection(R.string.reader_anki_not_connected)
                return
            }
            AnkiConnectClient(url, key)
        }
        say("")
        setConnection(R.string.reader_anki_connecting)
        val asked = target
        worker.execute {
            val result = runCatching { candidate.deckNames() to candidate.modelNames() }
            runOnUiThread {
                if (isFinishing || isDestroyed || asked != target) return@runOnUiThread
                result.onSuccess { (deckNames, modelNames) ->
                    client = candidate
                    connected = true
                    decks = deckNames
                    models = modelNames
                    connectRow.value.text = getString(R.string.reader_anki_connected_short)
                    // The deck and the note type saved, where Anki has them; else its first.
                    deck = deck?.takeIf { it in decks } ?: decks.firstOrNull()
                    val model = settings.ankiModel.takeIf { it in models } ?: shownModel?.takeIf { it in models } ?: models.firstOrNull()
                    refresh()
                    if (model != null) loadFields(model)
                }.onFailure {
                    setConnection(R.string.reader_anki_not_connected)
                    say(getString(R.string.reader_anki_connect_failed, it.message ?: ""))
                }
            }
        }
    }

    private fun setConnection(said: Int) {
        connectRow.value.text = getString(said)
        refresh()
    }

    /**
     * Keeps the choice of destination and its address as soon as Connection is tapped: it should
     * not be lost because the connection failed or the screen was left without saving.
     */
    private fun rememberTarget() {
        settings.preferences.edit()
            .putString(ReaderSettings.KEY_ANKI_TRANSPORT, target)
            .putString(ReaderSettings.KEY_ANKI_APP, app.packageName)
            .putString(ReaderSettings.KEY_ANKICONNECT_URL, url)
            .putString(ReaderSettings.KEY_ANKICONNECT_KEY, key)
            .apply()
    }

    // ---- Cards that wait for Anki ----

    private var waiting: List<CardQueue.Entry> = emptyList()

    /** The row of the cards that wait: there only while some do. */
    private fun countWaiting() {
        worker.execute {
            val cards = Miner.queue(applicationContext).jobs()
            runOnUiThread {
                if (isFinishing || isDestroyed) return@runOnUiThread
                waiting = cards
                val asking = cards.count { it.job.needsAnswer }
                waitingRow.view.visibility = if (cards.isEmpty()) View.GONE else View.VISIBLE
                waitingRow.value.text = if (asking > 0) resources.getQuantityString(R.plurals.reader_anki_need_answer, asking, asking)
                    else resources.getQuantityString(R.plurals.reader_anki_waiting_count, cards.size, cards.size)
            }
        }
    }

    private fun whyWaiting(job: CardJob): String = when {
        job.refused.isNotEmpty() -> getString(R.string.reader_anki_refused, AnkiRefusal.words(this, job.refused))
        !job.needsAnswer -> Miner.refusal?.takeIf { !connected } ?: getString(R.string.reader_anki_waits)
        job.missing.size > 1 -> getString(R.string.reader_anki_files_gone)
        "picture" in job.missing -> getString(R.string.reader_anki_picture_gone)
        else -> getString(R.string.reader_anki_clip_gone)
    }

    private fun showWaiting() {
        val sheet = sheet(getString(R.string.reader_anki_waiting))
        for (card in waiting) {
            sheet.row(card.job.title.ifEmpty { getString(R.string.reader_anki_card) }, whyWaiting(card.job)) { answer(card) }
        }
        showSheet(sheet)
    }

    /** What to do with one card: send it, without the files that are gone, or discard it. */
    private fun answer(card: CardQueue.Entry) {
        val job = card.job
        val name = job.title.ifEmpty { getString(R.string.reader_anki_card) }
        val without = job.missing.isNotEmpty() && !job.withoutMissing
        val sheet = sheet(name, capitals = false)
        sheet.note(whyWaiting(job))
        sheet.row(getString(when {
            !without -> R.string.reader_anki_send_again
            job.missing.size > 1 -> R.string.reader_anki_send_without_files
            "picture" in job.missing -> R.string.reader_anki_send_without_picture
            else -> R.string.reader_anki_send_without_clip
        }), job.deck) {
            Miner(applicationContext).retry(card.id, without) { failure ->
                if (isFinishing || isDestroyed) return@retry
                Toast.makeText(this, failure ?: getString(R.string.reader_card_added), Toast.LENGTH_LONG).show()
                countWaiting()
            }
        }
        sheet.row(getString(R.string.reader_anki_discard)) {
            val sure = sheet(getString(R.string.reader_anki_discard_ask))
            sure.note(name)
            sure.button(getString(R.string.reader_anki_keep), strong = true)
            sure.button(getString(R.string.reader_anki_discard_yes)) {
                worker.execute {
                    Miner.queue(applicationContext).discard(card.id)
                    countWaiting()
                }
            }
            showSheet(sure)
        }
        showSheet(sheet)
    }

    // ---- Fields ----

    private fun loadFields(model: String) {
        val anki = client ?: return
        rememberDraft()
        worker.execute {
            val result = runCatching { anki.fieldNames(model) }
            runOnUiThread {
                if (isFinishing || isDestroyed) return@runOnUiThread
                result.onSuccess { showFields(model, it) }
                    .onFailure { say(getString(R.string.reader_anki_connect_failed, it.message ?: "")) }
            }
        }
    }

    private fun showFields(model: String, fields: List<String>) {
        shownModel = model
        val known = drafts[model] ?: CardBuilder.suggestMapping(fields)
        templates.clear()
        for (name in fields) templates[name] = known[name] ?: ""
        // A popular note type is named, as its whole template is filled in.
        suggestButton.text = CardBuilder.knownNoteType(fields)
            ?.let { getString(R.string.reader_anki_fill_for, it) } ?: getString(R.string.reader_anki_suggest)
        fieldsBox.removeAllViews()
        fieldValues.clear()
        for (name in fields) {
            val row = row(fieldsBox, name) { editField(name) }
            // A marker is written as it is: no capitals, and in the ink (it is the row's content).
            row.value.isAllCaps = false
            row.value.letterSpacing = 0f
            row.value.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
            row.value.setTextColor(colour(com.google.android.material.R.attr.colorOnSurface))
            fieldValues[name] = row.value
        }
        refresh()
    }

    /**
     * A field's sheet: its content to type, and under it the markers, each with what it gives. A
     * tap puts one in where the cursor is and the sheet stays, so several go in one field; what
     * few users need (a category's definitions, one dictionary's) is behind "More markers…".
     */
    private fun editField(name: String) {
        val sheet = sheet(name, capitals = false)
        val editor = sheet.edit(templates[name].orEmpty(), "{expression}")
        // Not on the first field, which Anki tells notes apart by.
        if (name != templates.keys.firstOrNull()) sheet.view(styleButtons(name, editor))
        addMarkers(sheet, editor, more = false)
        sheet.button(getString(R.string.reader_anki_done), strong = true)
        sheet.onDismiss = {
            val typed = editor.text.toString().trim()
            if (typed != templates[name]) touched = true
            templates[name] = typed
            refresh()
        }
        showSheet(sheet)
    }

    /** A highlight as the card shows it: rgba(r, g, b, a). */
    private fun highlightInk(name: String): Int {
        val (red, green, blue, alpha) = NativeLogic.highlightColour(name).removePrefix("rgba(").removeSuffix(")").split(',').map { it.trim().toFloat() }
        return android.graphics.Color.argb((alpha * 255).toInt(), red.toInt(), green.toInt(), blue.toInt())
    }

    /** Bold, italic, underline and highlight for the looked-up word or the whole field. There while the field has content. */
    private fun styleButtons(name: String, editor: EditText): View {
        val line = LinearLayout(this).apply { isBaselineAligned = false }
        var forWord = true
        fun hasWord() = editor.text.contains("{sentence}")
        fun has(mark: String) = NativeLogic.hasFieldMark(styles[name].orEmpty(), forWord && hasWord(), mark)
        fun colour() = HIGHLIGHTS.firstOrNull { has(it.first) }
        lateinit var draw: () -> Unit
        fun toggle(mark: String) {
            val now = NativeLogic.toggleFieldMark(styles[name].orEmpty(), forWord && hasWord(), mark)
            if (now.isEmpty()) styles.remove(name) else styles[name] = now
            touched = true
            draw()
        }
        fun button(said: CharSequence, spoken: Int, face: Typeface?, wide: Boolean, tap: () -> Unit) = TextView(this).apply {
            text = said
            contentDescription = getString(spoken)
            typeface = face
            setTextSize(TypedValue.COMPLEX_UNIT_SP, if (wide) 12f else 16f)
            if (wide) letterSpacing = .1f
            gravity = Gravity.CENTER
            minimumHeight = dp(48f)
            isFocusable = true
            isClickable = true
            setOnClickListener { tap() }
            line.addView(this, LinearLayout.LayoutParams(0, WRAP, if (wide) 1.5f else 1f).apply { marginEnd = dp(6f) })
        }
        val mono = targetRow.value.typeface
        val serif = Typeface.SERIF
        val word = button(getString(R.string.reader_anki_style_word).uppercase(), R.string.reader_anki_style_word, mono, true) { forWord = true; draw() }
        val field = button(getString(R.string.reader_anki_style_field).uppercase(), R.string.reader_anki_style_field, mono, true) { forWord = false; draw() }
        val marks = listOf(
            "bold" to button("B", R.string.reader_anki_style_bold, Typeface.create(serif, Typeface.BOLD), false) { toggle("bold") },
            "italic" to button("I", R.string.reader_anki_style_italic, Typeface.create(serif, Typeface.ITALIC), false) { toggle("italic") },
            "underline" to button("U", R.string.reader_anki_style_underline, serif, false) { toggle("underline") },
        )
        marks[2].second.paintFlags = marks[2].second.paintFlags or android.graphics.Paint.UNDERLINE_TEXT_FLAG
        val highlight = button("A", R.string.reader_anki_style_highlight, serif, false) {
            val now = colour()
            val sheet = sheet(getString(R.string.reader_anki_style_highlight))
            sheet.row(getString(R.string.reader_anki_highlight_none), chosen = now == null) { if (now != null) toggle(now.first) }
            for (one in HIGHLIGHTS) sheet.row(getString(one.second), chosen = one == now) { if (one != now) toggle(one.first) }
            showSheet(sheet)
        }
        fun dress(view: TextView, on: Boolean, ground: Int? = null) {
            view.isSelected = on
            view.setTextColor(colour(if (on) com.google.android.material.R.attr.colorOnSurface else com.google.android.material.R.attr.colorOnSurfaceVariant))
            view.background = GradientDrawable().apply {
                if (ground != null) setColor(ground) else if (on) setColor(colour(com.google.android.material.R.attr.colorPrimary) and 0x00FFFFFF or 0x2E000000)
                setStroke(dp(1f), colour(if (on) com.google.android.material.R.attr.colorPrimary else com.google.android.material.R.attr.colorOutlineVariant))
            }
        }
        draw = {
            line.visibility = if (NativeLogic.takesStyle(editor.text.toString())) View.VISIBLE else View.GONE
            val scope = if (hasWord()) View.VISIBLE else View.GONE
            word.visibility = scope
            field.visibility = scope
            dress(word, forWord)
            dress(field, !forWord)
            for ((mark, view) in marks) dress(view, has(mark))
            dress(highlight, colour() != null, colour()?.let { highlightInk(it.first) })
        }
        draw()
        editor.addTextChangedListener(object : android.text.TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) {}
            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) {}
            override fun afterTextChanged(s: android.text.Editable?) = draw()
        })
        return line
    }

    private fun addMarkers(sheet: ReaderSheet, editor: EditText, more: Boolean) {
        val (advanced, common) = CardBuilder.MARKERS.partition { it.first.contains("lingual-definition") }
        for ((marker, description) in if (more) advanced + dictionaryMarkers else common) {
            sheet.row("{$marker}", description, code = true, stay = true) {
                editor.text.replace(editor.selectionStart.coerceAtLeast(0), editor.selectionEnd.coerceAtLeast(0), "{$marker}")
            }
        }
        if (!more) {
            sheet.row(getString(R.string.reader_anki_marker_more), stay = true) {
                val further = sheet(getString(R.string.reader_anki_marker_more_title))
                addMarkers(further, editor, more = true)
                further.button(getString(R.string.reader_anki_done), strong = true)
                showSheet(further)
            }
        }
    }

    /**
     * Displays a summary below the fields listing which dictionaries feed
     * `{monolingual-definition}` and `{bilingual-definition}` in priority order, plus a warning
     * if a template uses a category with no assigned dictionaries.
     */
    private fun sayCategories() {
        val used = templates.values.joinToString(" ")
        val lines = ArrayList<String>()
        // Shown only when a field template uses category-based definition markers.
        val any = used.contains("{monolingual-definition") || used.contains("{bilingual-definition")
        fun line(category: String, name: Int) {
            if (!any) return
            val titles = ofCategory[category].orEmpty()
            if (titles.isNotEmpty()) lines.add(getString(name) + ": " + titles.joinToString(", "))
            else if (used.contains("{$category-definition")) lines.add(getString(R.string.reader_anki_no_category, getString(name)))
        }
        line(DictionaryCategories.MONOLINGUAL, R.string.reader_dict_cards_monolingual)
        line(DictionaryCategories.BILINGUAL, R.string.reader_dict_cards_bilingual)
        ofCategory[DictionaryCategories.EXCLUDE].orEmpty().takeIf { it.isNotEmpty() && (any || used.contains("glossary")) }
            ?.let { lines.add(getString(R.string.reader_dict_cards_exclude) + ": " + it.joinToString(", ")) }
        categoriesNote.text = lines.joinToString("\n")
        categoriesNote.visibility = if (lines.isEmpty() || target == ReaderSettings.ANKI_NONE) View.GONE else View.VISIBLE
    }

    /** The card that the fields shown here make of a line, saved or not. */
    private fun openPreview() {
        val anki = client ?: return
        val model = shownModel ?: return
        preview = CardPreview(
            this, targetRow.name.typeface, targetRow.value.typeface, worker, anki, model, LinkedHashMap(templates), HashMap(styles),
            ofCategory.values.flatten()
        ).also { it.show() }
    }

    private fun rememberDraft() {
        val model = shownModel ?: return
        drafts[model] = LinkedHashMap(templates)
    }

    private fun suggest() {
        val suggestion = CardBuilder.suggestMapping(templates.keys.toList())
        for (name in templates.keys.toList()) templates[name] = suggestion[name] ?: ""
        touched = true
        refresh()
    }

    private fun save() {
        rememberDraft()
        // A note type with no field filled in (none of its field names was recognised, and none
        // was filled by hand) would make empty cards, and a game would only say "set up Anki".
        // Not saved: said here, with what to do.
        val shown = shownModel
        if (shown != null && target != ReaderSettings.ANKI_NONE && !CardBuilder.hasFilledField(drafts[shown].orEmpty())) {
            val sheet = sheet(getString(R.string.reader_anki_fields_empty_title))
            sheet.note(getString(R.string.reader_anki_fields_empty))
            sheet.button(getString(android.R.string.ok), strong = true)
            showSheet(sheet)
            return
        }
        val editor = settings.preferences.edit()
        editor.putString(ReaderSettings.KEY_ANKI_TRANSPORT, target)
        editor.putString(ReaderSettings.KEY_ANKI_APP, app.packageName)
        editor.putString(ReaderSettings.KEY_ANKICONNECT_URL, url)
        editor.putString(ReaderSettings.KEY_ANKICONNECT_KEY, key)
        editor.putString(ReaderSettings.KEY_ANKI_TAGS, tags)
        editor.putBoolean(ReaderSettings.KEY_ANKI_DUPLICATES, duplicatesSwitch.isChecked)
        editor.putBoolean(ReaderSettings.KEY_ANKI_DUPLICATES_ANYWHERE, anywhereSwitch.isChecked)
        editor.putBoolean(ReaderSettings.KEY_ANKI_UPDATE_EXISTING, updateSwitch.isChecked)
        if (connected) deck?.let { editor.putString(ReaderSettings.KEY_ANKI_DECK, it) }
        val model = shownModel
        if (model != null) {
            editor.putString(ReaderSettings.KEY_ANKI_MODEL, model)
            editor.putString(
                ReaderSettings.KEY_ANKI_FIELDS,
                CardBuilder.mappingToJson(drafts[model].orEmpty())
            )
            val kept = styles.filterKeys { it in templates }
            editor.putString(ReaderSettings.KEY_ANKI_FIELD_STYLES, if (kept.isEmpty()) "" else CardBuilder.mappingToJson(kept))
            // Anki tells notes apart by their first field; that is what "already there" goes by.
            templates.keys.firstOrNull()?.let { first ->
                editor.putString(ReaderSettings.KEY_ANKI_KEY_FIELD, ReaderSettings.keyFieldValue(model, first))
            }
        }
        editor.apply()
        Miner.forget()
        Miner.keepTrying(applicationContext)
        Toast.makeText(this, R.string.reader_anki_saved, Toast.LENGTH_SHORT).show()
        finish()
    }
}
