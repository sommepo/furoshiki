// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.annotation.SuppressLint
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.net.Uri
import android.os.Bundle
import android.os.Environment
import android.provider.DocumentsContract
import android.provider.Settings
import android.view.KeyEvent
import android.webkit.JavascriptInterface
import android.webkit.WebChromeClient
import android.webkit.WebView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import io.github.sommepo.furoshiki.reader.ButtonMap
import io.github.sommepo.furoshiki.reader.Net
import io.github.sommepo.furoshiki.reader.ReaderSettings
import io.github.sommepo.furoshiki.reader.anki.AnkiDroidClient
import io.github.sommepo.furoshiki.reader.anki.CardBuilder
import io.github.sommepo.furoshiki.reader.dict.RecommendedDictionaries
import io.github.sommepo.furoshiki.reader.replaceText
import io.github.sommepo.furoshiki.reader.stats.ReadingRules
import io.github.sommepo.furoshiki.reader.stats.SessionSummary
import io.github.sommepo.furoshiki.reader.store.ReaderDatabase
import io.github.sommepo.furoshiki.reader.mining.Miner
import io.github.sommepo.furoshiki.reader.ui.AnkiSetupActivity
import io.github.sommepo.furoshiki.reader.NativeLogic
import io.github.sommepo.furoshiki.reader.ui.CrtNative
import io.github.sommepo.furoshiki.reader.ui.CrtSettings
import io.github.sommepo.furoshiki.reader.ui.DictionaryManagerActivity
import io.github.sommepo.furoshiki.reader.ui.PadNames
import io.github.sommepo.furoshiki.reader.ui.PopupModel
import io.github.sommepo.furoshiki.reader.ui.PopupPage
import io.github.sommepo.furoshiki.reader.ui.ReaderGamesActivity
import io.github.sommepo.furoshiki.reader.ui.ReaderScreen
import io.github.sommepo.furoshiki.reader.ui.ReaderSettingsActivity
import io.github.sommepo.furoshiki.reader.ui.ReaderStatsActivity
import org.json.JSONArray
import org.json.JSONObject
import kotlin.concurrent.thread
import io.github.sommepo.furoshiki.reader.ui.SearchWords
import io.github.sommepo.furoshiki.reader.ui.SecondScreen
import io.github.sommepo.furoshiki.reader.ui.SheetBuilder
import io.github.sommepo.furoshiki.reader.ui.SystemBars

/**
 * The home page: a web page (assets/front), since Furoshiki's look is written as CSS (the
 * desktop draws home/themes itself, a browser reads them as they are). This process runs the
 * page and nothing else: games and every screen of the reader run in the game's process.
 */
class HomeActivity : AppCompatActivity() {
    private lateinit var page: WebView

    private val database by lazy { ReaderDatabase(applicationContext) }
    private val labelsFile by lazy { java.io.File(filesDir, "labels.json") }

    private val scanned = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            // Add a game's name was asked on the second display (AddTitleActivity): its page is back.
            val added = intent.getBooleanExtra(AddTitleActivity.EXTRA_DONE, false)
            if (added) bringLower()
            callPage(if (added) "Front.reload()" else "Front.listed()")
            if (intent.getBooleanExtra(ScanService.EXTRA_LISTED, false)) return
            val key = intent.getStringExtra(ScanService.EXTRA_CONSOLE).orEmpty()
            // A console handed back (the process it went to had another's core) is looked at again.
            if (intent.getBooleanExtra(ScanService.EXTRA_AGAIN, false)) {
                if (key.isNotEmpty() && key !in Scans.queue) Scans.queue.addFirst(key)
                // Ours: asked again once the process that refused it has gone.
                if (Scans.inFlight == key && Scans.owner === this@HomeActivity) {
                    Scans.inFlight = null
                    page.postDelayed({ scanNext() }, ScanService.GONE_MS * 3)
                }
                return
            }
            // Only the page that started this look goes on with the next: every page hears it.
            if (Scans.inFlight != key || Scans.owner !== this@HomeActivity) return
            // The next console's core is for a new process: a service started now would go to
            // the one that is about to end.
            Scans.inFlight = null
            // A process that loaded no core stays for the next console; one that did is going.
            page.postDelayed({ scanNext() }, if (intent.getBooleanExtra(ScanService.EXTRA_STAYS, false)) 0L else ScanService.GONE_MS)
        }
    }

    @SuppressLint("SetJavaScriptEnabled")
    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        // HomeActivity belongs on the primary display (the secondary display runs LowerActivity).
        // Started on a secondary display, its task is moved to the primary one once it is shown
        // (toFirstDisplay): finishing it here and starting it again sent the new start to the
        // task being removed, and nothing was shown on either display.
        // A debuggable build's page can be measured over adb (an older WebView does not allow it by itself).
        if (applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE != 0) WebView.setWebContentsDebuggingEnabled(true)
        page = WebView(this)
        page.setBackgroundColor(android.graphics.Color.BLACK)
        // Disable Android's default focus highlight overlay on key presses; the WebView draws its own focus cursor.
        page.defaultFocusHighlightEnabled = false
        page.settings.javaScriptEnabled = true
        page.settings.allowFileAccess = true
        page.settings.domStorageEnabled = true
        // The page is laid out for the screen and is never zoomed: a pinch does nothing to it (the
        // box art window handles its own two-finger gestures).
        page.settings.setSupportZoom(false)
        page.settings.builtInZoomControls = false
        page.settings.displayZoomControls = false
        page.webChromeClient = WebChromeClient()
        page.webViewClient = object : android.webkit.WebViewClient() {
            // The page's process was ended by the system (its memory was wanted) or crashed: the
            // page is made again. Unanswered, the app ends too.
            override fun onRenderProcessGone(view: WebView, detail: android.webkit.RenderProcessGoneDetail): Boolean {
                recreate()
                return true
            }
        }
        page.isVerticalScrollBarEnabled = false
        page.addJavascriptInterface(Bridge(), "FuroshikiHost")
        // The keyboard comes over the page without changing its size, so that its text and lists stay
        // as they are. The page is told how high it is, and puts what is typed in above it.
        if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.R) {
            page.followKeyboard(::callPage)
        }
        setContentView(page)
        if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.TIRAMISU) {
            registerReceiver(scanned, IntentFilter(Places.SCANNED), Context.RECEIVER_NOT_EXPORTED)
        } else {
            @Suppress("UnspecifiedRegisterReceiverFlag")
            registerReceiver(scanned, IntentFilter(Places.SCANNED))
        }
        page.loadUrl("file:///android_asset/front/index.html")
        // The cores folder is put right once in this process's life, before a game looks for its
        // core: an update that stopped half way must not leave the installed core out of sight.
        if (coresChecked.compareAndSet(false, true)) {
            Thread {
                runCatching {
                    val cores = CoreStore.folder(this)
                    CoreStore.locked(cores) { CoreStore.cleanUp(cores) }
                        .forEach { android.util.Log.i("Furoshiki", "Cores: $it") }
                    Places.refreshCores(this)
                }
            }.start()
        }
        // The older CRT settings off once for everyone, before the page or a game reads them (CrtSettings).
        CrtSettings.switchOffOnce(this)
        // Defer scanning until onResume because starting background services before foregrounding
        // fails when the activity is launched while the screen is off.
        scanWhenResumed = true
        hadAccess = hasAccess()
        // The intent's one-time requests (play a game, open a page, take a picture) are marked as
        // done only in this process. When Android rebuilds the activity after killing the process
        // (a heavy game in the :game process takes the memory) or from Recents, it hands back the
        // original intent, which would start the same game again.
        val rebuilt = state != null || intent.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY != 0
        if (!rebuilt) {
            homeAsked(intent)
            playPinned(intent)
            openAsked(intent)
            sharedPicture(intent)
        }
    }

    /** The page comes to the front only for the keys (LowerActivity), having never left the display. */
    private var onlyKeys = false

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        onlyKeys = intent.action == HomeScreen.ACTION_FOCUS && lifecycle.currentState.isAtLeast(androidx.lifecycle.Lifecycle.State.STARTED)
        homeAsked(intent)
        playPinned(intent)
        // The Home key: the shelf, at the game in play, from wherever it was pressed.
        if (intent.hasCategory(Intent.CATEGORY_HOME)) callPage("if (window.Front) Front.home()")
        openAsked(intent)
        sharedPicture(intent)
    }

    /** What the game's menu asked the page to open over the game (HomeScreen.openFromGame), until the page takes it. */
    private var opening: JSONObject? = null

    private fun openAsked(intent: Intent?) {
        val what = intent?.getStringExtra(HomeScreen.EXTRA_OPEN) ?: return
        intent.removeExtra(HomeScreen.EXTRA_OPEN) // once: not again when the page comes back
        opening = JSONObject().put("what", what)
            .put("console", intent.getStringExtra(HomeScreen.EXTRA_OPEN_CONSOLE).orEmpty())
            .put("game", intent.getStringExtra(HomeScreen.EXTRA_OPEN_GAME).orEmpty())
        // A page already made opens it now; one being made asks for it as it starts (Front.opened).
        callPage("if (window.Front) Front.opened()")
    }

    /** ScreenScraper's account for box art (ArtSources): nothing of ScreenScraper's is built in. */
    private fun askScreenScraperAccount() {
        val now = ArtSources.load(this)
        val themed = asking()
        val box = android.widget.LinearLayout(themed).apply {
            orientation = android.widget.LinearLayout.VERTICAL
            val pad = (20 * resources.displayMetrics.density).toInt()
            setPadding(pad, pad / 2, pad, 0)
        }
        fun field(hint: Int, value: String, secret: Boolean) = android.widget.EditText(themed).apply {
            this.hint = getString(hint)
            setText(value)
            isSingleLine = true
            inputType = android.text.InputType.TYPE_CLASS_TEXT or
                (if (secret) android.text.InputType.TYPE_TEXT_VARIATION_PASSWORD else 0)
            box.addView(this)
        }
        val user = field(R.string.art_ss_user, now.ssUser, false)
        val password = field(R.string.art_ss_password, now.ssPassword, true)
        val devId = field(R.string.art_ss_dev_id, now.ssDevId, false)
        val devPassword = field(R.string.art_ss_dev_password, now.ssDevPassword, true)
        SheetBuilder(themed)
            .setTitle(R.string.art_ss_account)
            .setView(box)
            .setPositiveButton(R.string.art_ss_save) { _, _ ->
                ArtSources.load(this).copy(
                    ssUser = user.text.toString().trim(), ssPassword = password.text.toString(),
                    ssDevId = devId.text.toString().trim(), ssDevPassword = devPassword.text.toString(),
                ).save(this)
                callPage("if (window.Front) Front.reload()")
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    /** Counts the RetroAchievements logins and logouts asked for: only the latest one writes its result. */
    private val achievementsAsked = java.util.concurrent.atomic.AtomicInteger()

    /** Prompts for RetroAchievements credentials and exchanges them once with retroachievements.org for a token. */
    private fun askAchievements() {
        val kept = Places.playSettings(this)
        val themed = asking()
        val user = android.widget.EditText(themed).apply {
            hint = "Username"
            setText(kept.raw("achievements.user"))
            isSingleLine = true
        }
        val password = android.widget.EditText(themed).apply {
            hint = "Password"
            inputType = android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_VARIATION_PASSWORD
            isSingleLine = true
        }
        val box = android.widget.LinearLayout(themed).apply {
            orientation = android.widget.LinearLayout.VERTICAL
            val pad = (20 * resources.displayMetrics.density).toInt()
            setPadding(pad, pad / 2, pad, 0)
            addView(user)
            addView(password)
        }
        SheetBuilder(themed)
            .setTitle("RetroAchievements")
            .setMessage("Your password is sent once to retroachievements.org and is not stored.")
            .setView(box)
            .setPositiveButton("Log in") { _, _ ->
                val name = user.text.toString().trim()
                val secret = password.text.toString()
                if (name.isEmpty() || secret.isEmpty()) return@setPositiveButton
                val asked = achievementsAsked.incrementAndGet()
                Thread {
                    val said = runCatching {
                        val form = "r=login2&u=" + java.net.URLEncoder.encode(name, "UTF-8") + "&p=" + java.net.URLEncoder.encode(secret, "UTF-8")
                        val link = Net.open(
                            "https://retroachievements.org/dorequest.php",
                            mapOf("Content-Type" to "application/x-www-form-urlencoded", "User-Agent" to "Furoshiki/1"),
                            form.toByteArray(), connectMs = 10_000, readMs = 15_000,
                        )
                        val answer = JSONObject((if (link.responseCode < 400) link.inputStream else link.errorStream).bufferedReader().use { it.readText() })
                        val token = answer.optString("Token")
                        if (asked != achievementsAsked.get()) {
                            // A later login or a logout was asked for meanwhile: this answer is dropped.
                            return@Thread
                        }
                        if (answer.optBoolean("Success") && token.isNotEmpty()) {
                            // Both fields in one write, made on the settings as they are now.
                            val saved = Places.playSettings(this).setAll(
                                listOf(
                                    PlaySettings.Change("achievements.user", name),
                                    PlaySettings.Change("achievements.token", token),
                                ),
                            )
                            if (saved) "Logged in as $name" else "Logged in, but couldn't save credentials. Try again."
                        } else {
                            "Couldn't log in: " + answer.optString("Error", "no response") + ". Check your username and password."
                        }
                    }.getOrElse { "Couldn't log in: ${it.message ?: "no response"}. Check your connection and try again." }
                    callPage("say(${JSONObject.quote(said)}); Front.reload()")
                }.start()
            }
            .setNeutralButton("Log out") { _, _ ->
                achievementsAsked.incrementAndGet()
                Thread {
                    val saved = Places.playSettings(this).setAll(
                        listOf(PlaySettings.Change("achievements.user", ""), PlaySettings.Change("achievements.token", "")),
                    )
                    callPage((if (saved) "" else "say(${JSONObject.quote("Couldn't log out. Try again.")}); ") + "Front.reload()")
                }.start()
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    /** Other devices in the shared statistics folder at the last look (SharedStats). */
    @Volatile
    private var sharedDevices = 0

    /** The other devices' reading in the shared statistics folder, as [sharedFigures] last read it. */
    private var sharedOthers: Pair<List<SharedStats.Day>, Int> = emptyList<SharedStats.Day>() to 0

    /** The folder and its other files (names, sizes, times) when [sharedOthers] was read. */
    private var sharedStamp = ""

    /** The folder is looked at again by the next [sharedFigures]: set as the page comes back and as a folder is chosen. */
    @Volatile
    private var sharedDue = true

    private val sharedLock = Any()

    /**
     * This device's reading into the shared statistics folder and every other device's out of it
     * (SharedStats), at most once each time the page comes back or a folder is chosen: the folder
     * is on shared storage and slow to read, and the page asks for the figures at every reload.
     * The other devices' files and the goals are read again only when one of them changed.
     */
    private fun sharedFigures(): Pair<List<SharedStats.Day>, Int> {
        synchronized(sharedLock) {
            if (!sharedDue) return sharedOthers
            sharedDue = false
            // The shared folder only with access to shared storage; the service's records
            // (SharedStats.takeFromService) are in this app's own storage and always read.
            val access = hasAccess()
            if (access) SharedStats.writeOwn(this, SharedStats.record(this, database.statsRecord()))
            val own = SharedStats.deviceId(this) + ".json"
            val folders = listOfNotNull(if (access) SharedStats.folder(this) else null, SharedStats.serviceFolder(this))
            val stamp = folders.joinToString("||") { folder ->
                folder.path + "|" + folder.listFiles { file -> file.isFile && file.name.endsWith(".json") && file.name != own }
                    ?.sortedBy { it.name }?.joinToString("|") { "${it.name}:${it.length()}:${it.lastModified()}" }.orEmpty()
            }
            if (stamp != sharedStamp) {
                if (access) SharedStats.takeGoals(this)
                sharedOthers = SharedStats.others(this, withFolder = access)
                sharedStamp = stamp
            }
            return sharedOthers
        }
    }

    private fun setAnki(key: String, value: String, console: String, game: String) {
        Places.playSettings(this).set(key, value, console, game)
        callPage("Front.reload()")
    }

    private fun askAnkiTags(console: String, game: String) = askLine(
        "Extra tags", "Tags to add, separated by spaces",
        Places.playSettings(this).raw(PlaySetting.ANKI_TAGS, console, game),
    ) { setAnki(PlaySetting.ANKI_TAGS, it, console, game) }

    private fun askDriverVariablesNow(console: String) {
        val kept = Places.playSettings(this)
        askLine(
            "Driver variables", "Mesa variables, separated by spaces. For example: TU_DEBUG=sysmem",
            kept.raw(GpuDrivers.settingVariables(console), console),
        ) { typed ->
            if (GpuDrivers.variablesFit(typed)) {
                Places.playSettings(this).set(GpuDrivers.settingVariables(console), typed, console)
                callPage("Front.reload()")
            } else {
                Toast.makeText(this, "Couldn't save variables. Use NAME=value with names starting with TU_, FD_, IR3_, or MESA_.", Toast.LENGTH_LONG).show()
            }
        }
    }

    /** One line of text, typed: [keep] is given it without the spaces around it. */
    private fun askLine(title: String, message: String, now: String, keep: (String) -> Unit) {
        val themed = asking()
        val field = android.widget.EditText(themed).apply {
            setText(now)
            inputType = android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
            isSingleLine = true
        }
        val box = android.widget.FrameLayout(themed).apply {
            val pad = (20 * resources.displayMetrics.density).toInt()
            setPadding(pad, pad / 2, pad, 0)
            addView(field)
        }
        SheetBuilder(themed)
            .setTitle(title)
            .setMessage(message)
            .setView(box)
            .setPositiveButton(android.R.string.ok) { _, _ -> keep(field.text.toString().trim()) }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun askAnkiDeck(console: String, game: String, title: String) {
        val miner = Miner(this)
        val usual = ReaderSettings(this).ankiDeck
        fun failed(why: String) = Toast.makeText(this, why, Toast.LENGTH_LONG).show()
        miner.decks(null) { decks, problem ->
            if (isFinishing || isDestroyed) return@decks
            if (problem != null) return@decks failed(getString(R.string.reader_anki_connect_failed, problem))
            val kept = Places.playSettings(this)
            // Unset, a game's deck is its console's where that has one, else Anki setup's.
            val consoles = if (game.isEmpty()) "" else kept.raw(PlaySetting.ANKI_DECK, console)
            val own = if (game.isEmpty()) "" else CardBuilder.gameDeck(usual, title)
            val fresh = own.isNotEmpty() && own !in decks
            val said = ArrayList<String>()
            said += when {
                consoles.isNotEmpty() -> "Same as console ($consoles)"
                usual.isNotEmpty() -> "Same as Anki setup ($usual)"
                else -> "Same as Anki setup"
            }
            if (fresh) said += "New deck: $own"
            val first = said.size
            said += decks
            val now = decks.indexOf(kept.raw(PlaySetting.ANKI_DECK, console, game))
            SheetBuilder(asking())
                .setTitle("Deck")
                .setSingleChoiceItems(said.toTypedArray(), if (now >= 0) now + first else 0) { dialog, at ->
                    dialog.dismiss()
                    when {
                        at >= first -> setAnki(PlaySetting.ANKI_DECK, decks[at - first], console, game)
                        at == 1 -> miner.decks(own) { _, refused ->
                            if (refused != null) failed(refused) else setAnki(PlaySetting.ANKI_DECK, own, console, game)
                        }
                        else -> setAnki(PlaySetting.ANKI_DECK, "", console, game)
                    }
                }
                .setNegativeButton(android.R.string.cancel, null)
                .show()
        }
    }

    private fun typeStatsFolder() {
        val themed = asking()
        val field = android.widget.EditText(themed).apply {
            hint = SharedStats.folder(this@HomeActivity).path
            setText(SharedStats.folder(this@HomeActivity).path)
            inputType = android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_VARIATION_URI
            isSingleLine = true
        }
        val box = android.widget.FrameLayout(themed).apply {
            val pad = (20 * resources.displayMetrics.density).toInt()
            setPadding(pad, pad / 2, pad, 0)
            addView(field)
        }
        SheetBuilder(themed)
            .setTitle("Statistics folder")
            .setMessage("A folder you keep in sync between devices, such as a Syncthing folder.")
            .setView(box)
            .setPositiveButton(android.R.string.ok) { _, _ ->
                SharedStats.setFolder(this, field.text.toString())
                sharedDue = true
                // Off the UI thread: the folder is on shared storage. A folder that has goals
                // already gives them to this device; only one without any takes this device's.
                Thread({
                    SharedStats.folderChosen(this)
                    runOnUiThread { callPage("Front.reload()") }
                }, "StatsFolder").start()
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }


    /**
     * The Settings row's switch from outside (tools/thor.sh home on: adb may not enable an app's
     * components itself). It only offers Furoshiki as a home app or takes the offer back; which
     * home app is used stays Android's choice.
     */
    private fun homeAsked(intent: Intent?) {
        if (intent?.action != HomeScreen.ACTION_OFFER) return
        intent.action = null
        HomeScreen.offer(this, intent.getBooleanExtra("on", true))
    }

    /** A game's shortcut on the home screen was tapped: the game, at once. */
    private fun playPinned(intent: Intent?) {
        if (intent?.action != Places.ACTION_PLAY) return
        val path = intent.getStringExtra(GameActivity.EXTRA_PATH) ?: return
        intent.action = null // once: not again when the page comes back
        val console = intent.getStringExtra(GameActivity.EXTRA_CONSOLE).orEmpty()
        val game = intent.getStringExtra(GameActivity.EXTRA_GAME).orEmpty()
        // A title another app plays has no file.
        val app = console == io.github.sommepo.furoshiki.companion.AppTitles.CONSOLE
        if (!app && !java.io.File(path).exists()) return
        val playing = HomeScreen.playing(this)
        val running = playing?.optString("path").orEmpty()
        if (playing == null || running == path || !HomeScreen.gameProcess(this)) {
            startGame(path, console, game)
            return
        }
        // The page asks the same (front.js, play), but it may not be loaded yet.
        val other = titleOf(running, playing.optString("console"), "Another game")
        val said = arrayOf("Resume $other", "Quit and start ${titleOf(path, console, "the other game")}")
        SheetBuilder(asking())
            .setTitle("$other is running")
            .setItems(said) { _, at ->
                if (at == 0) startGame(running, playing.optString("console"), playing.optString("game"))
                else startGame(path, console, game)
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun titleOf(path: String, console: String, unknown: String): String = HomeScreen.titleOf(this, path, console, unknown)

    private fun gameInFront(): Boolean = HomeScreen.gameInFront(this)

    private fun startGame(path: String, console: String, game: String) {
        // Another app's game in play (its companion in the game's process): the companion is told
        // first, and starts the next game itself once it has ended, as a game's process does.
        val playing = HomeScreen.playing(this)
        if (playing?.optString("console") == io.github.sommepo.furoshiki.companion.AppTitles.CONSOLE &&
            playing.optString("path") != path && HomeScreen.gameProcess(this)
        ) {
            startActivity(
                Intent(this, io.github.sommepo.furoshiki.companion.CompanionActivity::class.java)
                    .putExtra(io.github.sommepo.furoshiki.companion.CompanionActivity.EXTRA_NEXT_PATH, path)
                    .putExtra(io.github.sommepo.furoshiki.companion.CompanionActivity.EXTRA_NEXT_CONSOLE, console)
                    .putExtra(io.github.sommepo.furoshiki.companion.CompanionActivity.EXTRA_NEXT_GAME, game)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            )
            return
        }
        pendingPlay = null
        if (playing?.optString("path") == path && gameInFront()) return
        // Another game in play here: it is told first (GameActivity.onNewIntent), saves its place
        // and ends, and the page then starts this one.
        val inPlay = playing != null && playing.optString("console") != io.github.sommepo.furoshiki.companion.AppTitles.CONSOLE &&
            HomeScreen.gameProcess(this)
        if (console == io.github.sommepo.furoshiki.companion.AppTitles.CONSOLE) {
            if (inPlay) startActivity(gameIntent(path, console, game).addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT))
            else startCompanion(path, game)
            return
        }
        val core = Places.coreFor(console, path)
        if (core == null || !java.io.File(Places.corePath(this, core)).isFile) {
            val cached = cachedCoreForConsole(console)
            val system = cached?.first?.system?.ifEmpty { null } ?: Places.fullName(console)
            val pick = cached?.second
            val dialog = SheetBuilder(asking())
                .setMessage("Needs the $system core to play.")
                .setNegativeButton(android.R.string.cancel, null)
            if (pick?.release != null && pick.asset != null) {
                val mb = if (pick.asset.size < (1L shl 20)) "1 MB" else "${(pick.asset.size + (1L shl 19)) shr 20} MB"
                dialog.setPositiveButton("Get $system · $mb") { _, _ ->
                    pendingPlay = PendingPlay(path, console, game)
                    scriptsBefore = scriptsStamp()
                    scriptsOpened = true
                    startActivity(
                        Intent(this, CoresActivity::class.java)
                            .putExtra(CoresActivity.EXTRA_CONSOLE, console)
                            .putExtra(CoresActivity.EXTRA_RETURN_ON_INSTALL, true)
                            .putStringArrayListExtra(CoresActivity.EXTRA_AUTO_INSTALL, arrayListOf(cached.first.id))
                    )
                }
                dialog.setNeutralButton("Open cores") { _, _ ->
                    pendingPlay = PendingPlay(path, console, game)
                    scriptsBefore = scriptsStamp()
                    scriptsOpened = true
                    startActivity(
                        Intent(this, CoresActivity::class.java)
                            .putExtra(CoresActivity.EXTRA_CONSOLE, console)
                            .putExtra(CoresActivity.EXTRA_RETURN_ON_INSTALL, true)
                    )
                }
            } else {
                dialog.setPositiveButton("Open cores") { _, _ ->
                    pendingPlay = PendingPlay(path, console, game)
                    scriptsBefore = scriptsStamp()
                    scriptsOpened = true
                    startActivity(
                        Intent(this, CoresActivity::class.java)
                            .putExtra(CoresActivity.EXTRA_CONSOLE, console)
                            .putExtra(CoresActivity.EXTRA_RETURN_ON_INSTALL, true)
                    )
                }
            }
            dialog.show()
            return
        }
        // A console without its BIOS: said here, in a box that stays until it is dismissed, with
        // the folder and the kind of file. The game's process is not started for it.
        Bios.problem(this, console)?.let { problem ->
            if (isFinishing || isDestroyed) return
            SheetBuilder(asking())
                .setMessage(problem)
                .setPositiveButton(android.R.string.ok, null)
                .show()
            return
        }
        startActivity(gameIntent(path, console, game).apply { if (inPlay) addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT) })
    }

    private fun gameIntent(path: String, console: String, game: String): Intent = HomeScreen.apart(
        this,
        Intent(this, GameActivity::class.java).putExtra(GameActivity.EXTRA_PATH, path)
            .putExtra(GameActivity.EXTRA_CONSOLE, console).putExtra(GameActivity.EXTRA_GAME, game)
            .putExtra(GameActivity.EXTRA_BELOW, lowerView() != null && !byKeys)
    )

    /**
     * A title another app plays: Furoshiki on the second display as its companion, which asks for
     * the screen and then starts the app on this one (companion/CompanionActivity); on a device
     * with one display, on this one, over the game.
     */
    private fun startCompanion(path: String, game: String) {
        // The second display by the app's one rule (ReaderSettings.secondDisplayOf): a virtual
        // display (casting, desktop mode, a screen recorder) would show the companion off-screen.
        val lower = LowerActivity.live?.display?.displayId
            ?: io.github.sommepo.furoshiki.reader.ReaderSettings.secondDisplayOf(this)?.displayId
        val list = io.github.sommepo.furoshiki.companion.AppTitles.list(this)
        val title = (0 until list.length()).map { list.getJSONObject(it) }.firstOrNull { it.optString("id") == game }?.optString("title").orEmpty()
        val intent = Intent(this, io.github.sommepo.furoshiki.companion.CompanionActivity::class.java)
            .putExtra(io.github.sommepo.furoshiki.companion.CompanionActivity.EXTRA_PATH, path)
            .putExtra(io.github.sommepo.furoshiki.companion.CompanionActivity.EXTRA_GAME, game)
            .putExtra(io.github.sommepo.furoshiki.companion.CompanionActivity.EXTRA_TITLE, title)
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        // A device with one display: the companion on it, over the game (CompanionActivity). A
        // display that will not take it: this one instead.
        android.util.Log.i("Furoshiki", "Companion: starting on display ${lower ?: "main"}")
        if (lower == null) startActivity(intent)
        else runCatching { startActivity(intent, android.app.ActivityOptions.makeBasic().setLaunchDisplayId(lower).toBundle()) }
            .onFailure {
                android.util.Log.w("Furoshiki", "Companion: display $lower refused it (${it.message}); on the main display")
                startActivity(intent)
            }
    }

    /** *Add a title*: its name, for a game [label] ([app], from its [activity]) plays. */
    private fun askTitle(app: String, activity: String, label: String) {
        // Open the title input on the secondary display when available so the on-screen keyboard
        // appears on the lower screen; fall back to the primary display if launching there fails.
        val display = lower?.takeIf { it.isShowing }?.display
        val asked = display != null && runCatching {
            // The page there steps aside meanwhile: its window lies over any screen on that display.
            lower?.putAside()
            startActivity(
                Intent(this, AddTitleActivity::class.java).putExtra(AddTitleActivity.EXTRA_APP, app)
                    .putExtra(AddTitleActivity.EXTRA_ACTIVITY, activity).putExtra(AddTitleActivity.EXTRA_LABEL, label)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
                android.app.ActivityOptions.makeBasic().setLaunchDisplayId(display!!.displayId).toBundle()
            )
        }.isSuccess
        if (!asked) {
            bringLower()
            askTitleOn(this, app, activity, label)
        }
    }

    private fun askTitleOn(base: Context, app: String, activity: String, label: String) {
        val themed = android.view.ContextThemeWrapper(base, R.style.Theme_Reader)
        val name = android.widget.EditText(themed).apply {
            isSingleLine = true
            inputType = android.text.InputType.TYPE_CLASS_TEXT
        }
        val box = android.widget.FrameLayout(themed).apply {
            val pad = (20 * resources.displayMetrics.density).toInt()
            setPadding(pad, pad / 2, pad, 0)
            addView(name)
        }
        val dialog = SheetBuilder(themed)
            .setTitle(R.string.add_title_name)
            .setMessage(label)
            .setView(box)
            .setPositiveButton(R.string.add_title_add) { _, _ ->
                val title = name.text.toString().trim()
                if (title.isNotEmpty()) {
                    val entry = io.github.sommepo.furoshiki.companion.AppTitles.add(this, title, app, activity, label)
                    callPage("Front.added(" + org.json.JSONObject.quote(entry.optString("path")) + ")")
                    fetchAppArt()
                }
            }
            .setNegativeButton(R.string.add_title_cancel, null)
            .create()
        dialog.window?.setSoftInputMode(android.view.WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE)
        dialog.show()
        name.requestFocus()
    }

    /**
     * The game chosen while another was in play, once that one's process is gone: a core is
     * never unloaded, so the next game is for a new process.
     */
    private fun startNext() {
        val next = HomeScreen.takeNext(this) ?: return
        var waited = 0
        val look = object : Runnable {
            override fun run() {
                // Longer than the old process may take: a state, its saves and a last card.
                if (HomeScreen.gameProcess(this@HomeActivity) && waited < 150) {
                    waited++
                    page.postDelayed(this, 100)
                } else {
                    startGame(next.optString("path"), next.optString("console"), next.optString("game"))
                }
            }
        }
        page.postDelayed(look, 150)
    }

    // Behind a game or another app the page draws nothing and its idle motion stands still.
    override fun onStart() {
        super.onStart()
        page.onResume()
    }

    override fun onStop() {
        page.onPause()
        // Only once what covers this page is there: the second display is never empty between the two.
        restLower()
        super.onStop()
    }

    override fun onDestroy() {
        // This page's look goes on in the next page that asks for one (scan()).
        if (Scans.owner === this) {
            Scans.active = false
            Scans.owner = null
            Scans.inFlight = null
        }
        unregisterReceiver(scanned)
        hideLower()
        super.onDestroy()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        // Asked again with this window in focus: filed under the first display (AudioFocus.take).
        if (hasFocus) AudioFocus.take(this, game = false, again = true)
    }

    override fun onResume() {
        super.onResume()
        if (scriptsOpened) Places.refreshCores(this)
        AudioFocus.take(this, game = false)
        steam.start()
        SystemBars.hide(window)
        front = this
        isHome = HomeScreen.chosen(this)
        // Given the keys again after a touch on the second display: the page is as it was.
        if (onlyKeys) {
            onlyKeys = false
            getSystemService(android.hardware.display.DisplayManager::class.java)
                .registerDisplayListener(displays, android.os.Handler(android.os.Looper.getMainLooper()))
            LowerActivity.live?.tell()
            return
        }
        // Lock dual-display handhelds to landscape since their secondary display does not rotate.
        requestedOrientation = if (wideDevice()) android.content.pm.ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE
        else android.content.pm.ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
        // The shared statistics folder is looked at again with the next figures (sharedFigures).
        sharedDue = true
        // One reload: showLower makes one itself when it puts the page on the second display.
        // Without it the page is laid out again for one display, so that the game's details are
        // not sent to a second display that shows nothing of Furoshiki's.
        if (!toFirstDisplay() && !showLower()) {
            callPage("if (window.Front) { fit(); Front.reload(); }")
            // Just moved from the second display, Android still gives the old display here: looked
            // at again once it has settled.
            page.postDelayed({ if (front === this && lower == null && onLower == null && !isHome) showLower() }, 700)
        }
        // A second display that comes on later (waking from sleep turns it on after this) gets
        // its page then.
        getSystemService(android.hardware.display.DisplayManager::class.java)
            .registerDisplayListener(displays, android.os.Handler(android.os.Looper.getMainLooper()))
        // Start scanning immediately when all-files access is newly granted so the library populates
        // even if the folder selection step is skipped.
        val access = hasAccess()
        if (access && !hadAccess) {
            scanWhenResumed = false
            callPage("if (window.Front) Front.granted()")
            scan()
        }
        hadAccess = access
        if (scanWhenResumed) {
            scanWhenResumed = false
            scanIfDue()
        }
        startNext()
        if (!HomeScreen.gameProcess(this)) SaveFolders.cutOffSaid(filesDir)?.let {
            android.widget.Toast.makeText(this, it, android.widget.Toast.LENGTH_LONG).show()
        }
        offerGettingStarted()
        checkRelease()
        if (HomeScreen.lostByUpdate(this)) askHomeAgain()
        // Back from Android's "install unknown apps" switch, turned on: the update goes on.
        if (installWaiting && Updater.mayInstall(this)) {
            installWaiting = false
            installRelease()
        }
        backFromScripts()
        resumePendingPlay()
        if (installedCoreCount() == 0) prefetchCoreIndexIfNeeded()
    }

    /** After an update Android may have gone back to its own home app: asked once whether Furoshiki is to be it again. */
    private fun askHomeAgain() {
        if (isFinishing || isDestroyed) return
        SheetBuilder(asking())
            .setTitle("Use Furoshiki as your home app?")
            .setMessage("Android reset your home app after the update.")
            .setNegativeButton("Not now", null)
            .setPositiveButton("Use Furoshiki") { _, _ ->
                HomeScreen.offer(this, true)
                val asked = runCatching {
                    val roles = getSystemService(android.app.role.RoleManager::class.java)
                    @Suppress("DEPRECATION")
                    startActivityForResult(roles.createRequestRoleIntent(android.app.role.RoleManager.ROLE_HOME), 0)
                }.isSuccess
                if (!asked) Device.open(this, "home")
            }
            .show()
    }

    private fun resumePendingPlay() {
        val pending = pendingPlay ?: return
        pendingPlay = null
        val core = Places.coreFor(pending.console, pending.path) ?: return
        if (!java.io.File(Places.corePath(this, core)).isFile) return
        page.post {
            if (!isFinishing && !isDestroyed) startGame(pending.path, pending.console, pending.game)
        }
    }

    /**
     * Looks up a console's core in the locally cached core index, if any: the one this device
     * can download, where several cores name the console.
     */
    private fun cachedCoreForConsole(console: String): Pair<CoreStore.IndexCore, CoreStore.Pick>? =
        CoreStore.forConsole(loadCachedCoreIndex(), console, CoreStore.platform(), CoreStore.program())

    private val coreIndexCache by lazy { CoreIndexCache.of(filesDir) }

    /** Loads the last cached public (and dev extra) core index without hitting the network. */
    private fun loadCachedCoreIndex(): List<CoreStore.IndexCore> {
        var found = coreIndexCache.keptPublic().orEmpty()
        return found
    }

    private fun installedCoreCount(): Int {
        val coresDir = CoreStore.folder(this)
        val built = applicationInfo.nativeLibraryDir
        var count = 0
        for ((_, file) in Places.CORES) {
            val id = file.removePrefix("libreader_core_").removeSuffix(".so")
            val user = java.io.File(coresDir, "$id/$file").isFile
            val bundled = !java.io.File(coresDir, "$id.disabled").isFile && java.io.File(built, file).isFile
            if (user || bundled) count++
        }
        return count
    }

    private fun existingGameOrSaveConsoles(): Set<String> {
        val found = LinkedHashSet<String>()
        val consoles = LinkedHashSet<String>()
        consoles.addAll(Places.CORES.keys)
        consoles.addAll(Places.NAMES.keys)
        for (key in consoles) {
            val gamesFile = Places.gamesFile(this, key)
            val hasGames = runCatching {
                gamesFile.isFile && JSONArray(gamesFile.readText()).length() > 0
            }.getOrDefault(false)
            // A save file, not a folder: the cores make their empty folders at every start, and
            // nothing is made here for a console that was never played.
            val hasSaves = Places.holdsFiles(Places.savesPlace(this, key))
            if (hasGames || hasSaves || Places.engineHint(this, key).isFile) found.add(key)
        }
        return found
    }

    private fun coresOfferJson(): org.json.JSONObject {
        val installed = installedCoreCount()
        val index = loadCachedCoreIndex()
        val program = CoreStore.program()
        val platform = CoreStore.platform()
        val wantedConsoles = existingGameOrSaveConsoles().toMutableSet()
        val cores = CoreStore.folder(this)
        val needed = JSONArray()
        var totalBytes = 0L
        var availableCount = 0
        for (entry in index) {
            val pick = CoreStore.pick(entry, platform, program)
            if (pick.release != null && pick.asset != null) {
                availableCount++
                val file = Places.CORES[entry.console]
                val hasCore = file != null && java.io.File(Places.corePath(this, file)).isFile
                if (CoreStore.suggest(cores, entry, wantedConsoles, hasCore)) {
                    wantedConsoles.remove(entry.console)
                    needed.put(
                        org.json.JSONObject()
                            .put("id", entry.id)
                            .put("console", entry.console)
                            .put("system", entry.system.ifEmpty { entry.name.ifEmpty { entry.id } })
                            .put("size", pick.asset.size)
                    )
                    totalBytes += pick.asset.size
                }
            }
        }
        return org.json.JSONObject()
            .put("installed", installed)
            .put("needed", needed)
            .put("totalBytes", totalBytes)
            .put("availableCount", availableCount)
            .put("scanning", Scans.active)
            .put("fetched", coreIndexFetch.finished)
            // Only while there is no list to show: one kept from before, or fetched since by the
            // Cores screen, is offered whatever the last fetch here came to.
            .put("offline", coreIndexFetch.failed && index.isEmpty())
    }

    /**
     * Fetches the list of cores for the setup's offer: once, and again (not at once) while the
     * last fetch failed, so that a start without a network does not leave the offer empty for
     * as long as the app runs.
     */
    private fun prefetchCoreIndexIfNeeded() {
        if (!coreIndexFetch.begin(android.os.SystemClock.elapsedRealtime())) return
        Thread {
            var failed = false
            runCatching { coreIndexCache.fetchPublic() }.onFailure { failed = true }
            coreIndexFetch.end(android.os.SystemClock.elapsedRealtime(), failed)
            runOnUiThread { callPage("window.Front?.coresChanged()") }
        }.start()
    }

    /** Back from the scripts: the games they read are listed, where a script came or went. */
    private fun backFromScripts() {
        if (!scriptsOpened) return
        scriptsOpened = false
        if (scriptsStamp() != scriptsBefore) scan(quiet = true)
    }

    /** Moves the shelf to the first display when it was started on the second; as the home app Android places it. */
    private fun toFirstDisplay(): Boolean = !isHome && DisplayMove.toFirst(this, { front === this }) {
        // There already: the second display's page.
        if (lower == null && onLower == null) showLower()
    }

    /** The second display turned on, or came, while the shelf is in front: its page is put there. */
    private val displays = object : android.hardware.display.DisplayManager.DisplayListener {
        override fun onDisplayAdded(id: Int) = onDisplayChanged(id)
        override fun onDisplayRemoved(id: Int) {
            if (lower?.display?.displayId != id) return
            hideLower()
            callPage("if (window.Front) { fit(); Front.reload(); }")
        }
        override fun onDisplayChanged(id: Int) {
            if (id == android.view.Display.DEFAULT_DISPLAY || front !== this@HomeActivity) return
            if (isHome || lower != null || onLower != null) return
            if (secondDisplay()?.displayId == id) showLower()
        }
    }

    /** The Steam Controller, read by Furoshiki itself (steam/): the page's controller like any other. */
    private val steamInput by lazy { io.github.sommepo.furoshiki.steam.SteamInput(this, inGame = false) }
    private val steam by lazy {
        io.github.sommepo.furoshiki.steam.SteamUsb(this, steamInput) { io.github.sommepo.furoshiki.steam.SteamSettings.tuning(this) }
    }

    override fun onPause() {
        AudioFocus.give(this)
        steamInput.releaseAll()
        steam.stop()
        // A hat held as the page went away: no repeat goes on, and its release need not come.
        stickAsKey.fill(false)
        stickRepeat?.let { page.removeCallbacks(it); stickRepeat = null }
        // The second display is a game's from here (its trackpad, a 3DS's lower screen).
        if (front === this) front = null
        getSystemService(android.hardware.display.DisplayManager::class.java).unregisterDisplayListener(displays)
        LowerActivity.live?.tell()
        super.onPause()
    }

    private data class PendingPlay(val path: String, val console: String, val game: String)
    private var pendingPlay: PendingPlay? = null
    private val coreIndexFetch = CoreIndexFetch()
    @Volatile private var scriptsOpened = false
    private var scanWhenResumed = false

    /** Whether the app had file access when the page was last in front: a change to yes starts a scan. */
    private var hadAccess = false
    @Volatile private var scriptsBefore = 0L

    /** Whether this build carries its own settings (AppSetup): its dictionaries and Anki are set by themselves. */
    private fun setUpByItself() = assets.list("").orEmpty().contains("setup.json")

    /**
     * The reader's first questions. They are steps of the page's one setup now (front.js,
     * runSetup: game folders, dictionaries, Anki, GameNative), no longer a screen of their own
     * beside it. Only a build with its settings in it (AppSetup) is asked here: AnkiDroid's leave.
     */
    private fun offerGettingStarted() {
        val kept = getSharedPreferences("home", MODE_PRIVATE)
        if (!hasAccess() || kept.getBoolean(KEY_OFFERED, false) || !setUpByItself()) return
        kept.edit().putBoolean(KEY_OFFERED, true).apply()
        val ankiApps = AnkiDroidClient.installedApps(this)
        if (ankiApps.isNotEmpty()) requestPermissions(ankiApps.map { it.permission }.toTypedArray(), 1)
    }

    /** Whether one of GameNative's apps is installed: its setup step and its folder's row are for those who have it. */
    private fun hasGameNative(): Boolean = listOf("app.gamenative", "app.gamenative.gold").any {
        runCatching { packageManager.getPackageInfo(it, 0) }.isSuccess
    }

    private fun callPage(script: String) = runOnUiThread {
        // Before the page's scripts have run there is nothing to tell: it reads everything as it starts.
        if (!isFinishing && !isDestroyed) page.evaluateJavascript("if (window.Front) { $script }", null)
    }

    /** Set while Android's "install unknown apps" switch is open for an update. */
    private var installWaiting = false
    @Volatile private var updating = false

    /**
     * The in-app updater's daily look at GitHub (Updater.kt), in a published build only, never while
     * a game plays, nothing said when offline or unanswered. A newer release is said once on the shelf.
     * [asked]: the Settings page's *Check now*, which says what it found.
     */
    private fun checkRelease(asked: Boolean = false) {
        if (!Updater.enabled) return
        if (!asked && (!Updater.due(this) || HomeScreen.playing(this) != null)) return
        kotlin.concurrent.thread(name = "Updater") {
            val found = Updater.check(applicationContext)
            val newer = found.getOrNull()
            when {
                asked && found.isFailure -> callPage("say(${JSONObject.quote("Couldn't check for updates. Try again when online.")})")
                asked && newer == null -> callPage("say('Furoshiki is up to date')")
                newer != null && (asked || !Updater.told(this, newer)) -> {
                    Updater.markTold(this, newer)
                    callPage("say(${JSONObject.quote("Furoshiki ${newer.version} is available. Install it in Settings › ")} + $ABOUT_GROUP)")
                }
            }
            callPage("if (window.Front) Front.reload()")
        }
    }

    /** Downloads the available release APK and launches Android's package installer prompt. */
    private fun installRelease() {
        val release = Updater.available(this) ?: return callPage("say('Furoshiki is up to date')")
        if (HomeScreen.playing(this) != null) return callPage("say('Quit the game first')")
        if (!Updater.mayInstall(this)) {
            installWaiting = true
            callPage("say('Allow Furoshiki to install apps, then come back')")
            runCatching { Updater.askToInstall(this) }.onFailure {
                installWaiting = false
                callPage("say(${JSONObject.quote("Couldn't install the update: this device doesn't let Furoshiki install apps")})")
            }
            return
        }
        if (updating) return
        updating = true
        kotlin.concurrent.thread(name = "Updater") {
            runCatching {
                Updater.install(applicationContext, release) { percent -> callPage("say(${JSONObject.quote("Downloading update… $percent%")})") }
            }.onFailure {
                android.util.Log.w("Updater", "update failed", it)
                callPage("say(${JSONObject.quote("Couldn't download the update: ${it.message ?: "no answer"}. Try again from Settings › ")} + $ABOUT_GROUP + '.')")
            }
            updating = false
        }
    }

    // ---- Secondary display: selected title details and controls ----

    /** The page of the second display, where there is one and Furoshiki is not the home app. Kept, out of sight, behind a game. */
    private var lower: LowerPage? = null

    private fun secondDisplay(): android.view.Display? =
        io.github.sommepo.furoshiki.reader.ReaderSettings.secondDisplayOf(this, display?.displayId)

    private inner class LowerPage(display: android.view.Display) : android.app.Presentation(this@HomeActivity, display) {
        val view = LowerView(context, this@HomeActivity) { this@HomeActivity.recreate() }

        override fun onCreate(state: Bundle?) {
            super.onCreate(state)
            setCancelable(false)
            view.putIn(window!!)
        }

        /** Out of the way of another screen on this display, until [bring]. */
        fun putAside() {
            // Newer Androids take a hidden window off the display without a word: it is given up
            // there and made again. Elsewhere it is only hidden, and is back at once.
            if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.BAKLAVA) dismiss() else hide()
        }

        /** Shows it; false when Android refuses it now. */
        fun bring(): Boolean = runCatching { show() }.isSuccess

        // Both displays act as one page: a controller's keys and sticks are the first's, and the
        // first has the input focus again shortly after a touch here.
        override fun dispatchKeyEvent(event: android.view.KeyEvent): Boolean =
            if (view.isShelfs(event)) this@HomeActivity.dispatchKeyEvent(event) else super.dispatchKeyEvent(event)

        override fun dispatchGenericMotionEvent(event: android.view.MotionEvent): Boolean =
            if (LowerView.isStick(event)) this@HomeActivity.dispatchGenericMotionEvent(event) else super.dispatchGenericMotionEvent(event)

        private val keysBack = Runnable {
            // Not where the touch opened a screen on this display, whose keys are then its own, nor while a field is typed in.
            if (isShowing && onLower == null && !view.typing && !this@HomeActivity.hasWindowFocus()) runCatching {
                getSystemService(android.app.ActivityManager::class.java).moveTaskToFront(taskId, 0)
            }
        }

        override fun dispatchTouchEvent(event: android.view.MotionEvent): Boolean {
            val taken = super.dispatchTouchEvent(event)
            if (event.actionMasked == android.view.MotionEvent.ACTION_UP) {
                view.removeCallbacks(keysBack)
                view.postDelayed(keysBack, 250)
            }
            return taken
        }
    }

    /** The second display's page in front, whichever window it is in; null with one display. */
    private fun lowerView(): LowerView? = LowerActivity.live?.view ?: lower?.takeIf { it.isShowing }?.view

    /** The last thing done was a key or a stick, not a finger on the second display: the eyes are on this page. */
    private var byKeys = false

    /** What a question is asked with: on the second display, where the finger is, or over this page. */
    private fun asking(): Context =
        lowerView()?.sheetContext?.takeUnless { byKeys } ?: android.view.ContextThemeWrapper(this, R.style.Theme_Reader)

    /** A key by the page's name for it (Front.key): a question's on the second display while one is open there. */
    private fun shelfKey(name: String) {
        byKeys = true
        if (lowerView()?.sheetKey(name) != true) callPage("Front.key('$name')")
    }

    /** Behind a game or another app the second display's page is out of sight and draws nothing. */
    private fun restLower() {
        lower?.let { it.putAside(); it.view.onPause() }
    }

    /** The other apps' icons were drawn, or an app came or went. */
    fun appsChanged() = callPage("if (window.Front) Front.appsChanged()")

    /** A handheld of two displays, one over the other: held on its side, always. */
    private fun wideDevice(): Boolean = secondDisplay() != null

    /** Furoshiki is the device's home screen: looked up as the page comes to the front. */
    private var isHome = false

    /** Puts the page on the second display where there is one; true when it reloaded the page for that. */
    private fun showLower(): Boolean {
        if (isHome) {
            // The home screen: the second display has its own page for good (LowerActivity),
            // Android's home of that display. Started here where Android did not start it.
            hideLower()
            val there = LowerActivity.live
            if (there != null) {
                there.tell()
            } else {
                val display = secondDisplay() ?: return false
                runCatching {
                    startActivity(
                        Intent(this, LowerActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
                        android.app.ActivityOptions.makeBasic().setLaunchDisplayId(display.displayId).toBundle()
                    )
                }
            }
            return false
        }
        lower?.let {
            if (it.display.isValid) {
                // Not over a screen that is open there (startOnLowerNow brings the page back after it).
                if (onLower == null) bringLower()
                return false
            }
            hideLower()
        }
        val display = secondDisplay() ?: return false
        val made = runCatching { LowerPage(display) }.getOrNull() ?: return false
        lower = made
        bringLower()
        callPage("if (window.Front) { fit(); Front.reload(); }")
        return true
    }

    /** How many times in a row Android has not let the second display's page on it. */
    private var refused = 0

    /**
     * The second display's page in front there, new or put away before. Where the game's window is
     * still there, newer Androids refuse this one: it is tried again.
     */
    private fun bringLower() {
        val page = lower ?: return
        page.view.onResume()
        if (page.bring()) refused = 0
        else if (refused++ < SecondScreen.REFUSED_MOST) this.page.postDelayed({ if (front === this && lower === page && !page.isShowing) bringLower() }, SecondScreen.REFUSED_WAIT_MS)
    }

    /** The second display's own page has come: this one is all shelf from here. */
    fun lowerCame() = callPage("if (window.Front) { fit(); Front.reload(); }")

    /** What a finger did on the second display's page. */
    fun remote(what: String) {
        byKeys = false
        callPage("Front.remote(${org.json.JSONObject.quote(what)})")
    }

    private fun hideLower() {
        lower?.dismiss()
        lower = null
    }

    /**
     * The look through the consoles, one at a time, shared by every copy of the page in this
     * process (the home screen's and the app's may both be there): two looks at once sent two
     * consoles to one scan process. A look asked for while one goes on comes after it.
     */
    private object Scans {
        @Volatile var active = false
        val queue = ArrayDeque<String>()
        var inFlight: String? = null
        var owner: HomeActivity? = null
        var again = false
        var againQuiet = true
        /** Started by the app itself, not asked for: nothing said on the page while it goes on. */
        var quiet = false
    }

    /**
     * Runs an automatic library scan on activity creation only when at least one console has never
     * been scanned or more than [AUTO_SCAN_MS] has elapsed since the last full scan, or when
     * the last one could download no scripts and box art ([UnaskedDownloads]) and now can. Runs quietly
     * when lists already exist to avoid status banner churn and menu jitter after returning from games.
     */
    private fun scanIfDue() {
        val home = getSharedPreferences("home", MODE_PRIVATE)
        val last = home.getLong(KEY_LAST_SCAN, 0)
        val waited = home.getBoolean(KEY_DOWNLOADS_WAIT, false) && UnaskedDownloads.allowed(this)
        val listed = Places.CORES.keys.all { Places.gamesFile(this, it).isFile }
        if (listed && !waited && System.currentTimeMillis() - last in 0 until AUTO_SCAN_MS) return
        scan(quiet = listed)
    }

    /**
     * The latest change under the custom scripts folder and the installed cores' folder, to avoid
     * unnecessary rescans (a core installed, updated, rolled back or removed changes the latter).
     */
    private fun scriptsStamp(): Long {
        val scripts = java.io.File(getExternalFilesDir(null), io.github.sommepo.furoshiki.reader.ReaderNative.PROFILE_USER_DIR)
            .walkTopDown().maxDepth(2).maxOfOrNull { it.lastModified() } ?: 0L
        val cores = CoreStore.folder(this).walkTopDown().maxDepth(1).sumOf { it.lastModified() xor it.name.hashCode().toLong() }
        return scripts xor (cores * 31)
    }

    private fun scan(quiet: Boolean = false) {
        if (!hasAccess()) return
        importExports()
        // Show scan progress if an explicit scan is requested while a quiet background scan is running.
        if (!quiet) Scans.quiet = false
        if (Scans.inFlight != null) {
            Scans.againQuiet = if (Scans.again) Scans.againQuiet && quiet else quiet
            Scans.again = true
            return
        }
        // A look left half done by a page that has gone: this one goes on with it.
        if (Scans.queue.isNotEmpty()) {
            Scans.againQuiet = if (Scans.again) Scans.againQuiet && quiet else quiet
            Scans.again = true
            scanNext()
            return
        }
        // Refused while the app is not in front: the next look does it.
        runCatching { startService(Intent(this, AppSetupService::class.java)) }
        getSharedPreferences("home", MODE_PRIVATE).edit().putBoolean(KEY_DOWNLOADS_WAIT, !UnaskedDownloads.allowed(this)).apply()
        Scans.quiet = quiet
        Scans.active = true
        Scans.queue.addAll(Places.CORES.keys)
        scanNext()
    }

    /**
     * The games PC game apps exported for launchers (GameNative's *Frontend Sync*, Winlator's
     * shortcuts) in the game folders, as titles that start their game itself
     * (companion/FrontendExports); the shelf again where they changed.
     */
    private fun importExports() {
        val context = applicationContext
        Thread({
            val changed = runCatching {
                io.github.sommepo.furoshiki.companion.AppTitles.importExports(context, Places.gameFolders(context))
            }.onFailure { android.util.Log.w("Furoshiki", "Exported games: ${it.message}") }.getOrDefault(false)
            if (changed) runOnUiThread { callPage("Front.reload()") }
            fetchAppArt()
        }, "exported-games").start()
    }

    /** Box art for the app titles without any (AppArt), off the main thread; the shelf again when some came. */
    private fun fetchAppArt() {
        val context = applicationContext
        Thread({
            val any = runCatching { AppArt.fetchMissing(context) }
                .onFailure { android.util.Log.w("Furoshiki", "App titles' box art: ${it.message}") }.getOrDefault(false)
            if (any) runOnUiThread { callPage("Front.reload()") }
        }, "app-art").start()
    }

    private fun scanNext() {
        val key = Scans.queue.removeFirstOrNull()
        // Report current scan progress to the UI banner during explicit scans.
        val total = Places.CORES.size
        // By the console's name, never its key ("PS Vita", not "PSVITA").
        callPage("Front.scanning(" + org.json.JSONObject.quote(if (key == null || Scans.quiet) "" else "${Places.shortName(key)} · ${total - Scans.queue.size} of $total") + ")")
        if (key == null) {
            Scans.owner = null
            Scans.quiet = false
            getSharedPreferences("home", MODE_PRIVATE).edit().putLong(KEY_LAST_SCAN, System.currentTimeMillis()).apply()
            if (Scans.again) {
                val nextQuiet = Scans.againQuiet
                Scans.again = false
                Scans.againQuiet = true
                scan(quiet = nextQuiet)
                if (Scans.inFlight != null) return
            }
            Scans.active = false
            callPage("window.Front?.coresChanged()")
            return
        }
        Scans.inFlight = key
        Scans.owner = this
        // Refused while the app is not in front: the look ends here, and is asked again later.
        val asked = runCatching { startService(Intent(this, ScanService::class.java).putExtra(ScanService.EXTRA_CONSOLE, key)) }
        if (asked.isFailure) {
            android.util.Log.w("Furoshiki", "$key: its look could not start (${asked.exceptionOrNull()?.message})")
            Scans.queue.clear()
            Scans.inFlight = null
            Scans.owner = null
            Scans.quiet = false
            Scans.active = false
            callPage("Front.scanning(''); Front.coresChanged()")
            return
        }
        // A look whose process never answers (it died) does not hold the others up.
        val started = key
        page.postDelayed({
            if (Scans.inFlight == started && Scans.owner === this) {
                android.util.Log.w("Furoshiki", "$started: no answer from its look, the next console")
                Scans.inFlight = null
                scanNext()
            }
        }, SCAN_AT_MOST_MS)
    }

    private fun hasAccess() = Environment.isExternalStorageManager()

    /**
     * While the controller mapping screen is open (map.js) the page has the controller's keys as
     * they come, by their codes: a button is learnt, lit on the drawing, and the screen goes about
     * by them itself (B may be what is learnt, so it is not turned into back here).
     */
    @Volatile
    private var rawKeys = false
    /** Back is down, and Button mapping took the press. */
    private var rawBack = false

    /** The popup's editor has the controller, to try the popup with it (tryPopup). */
    @Volatile
    private var tryingPopup = false

    /** The triggers as buttons, for a controller that has them as axes only. */
    private val triggerDown = booleanArrayOf(false, false)
    private val hatDown = booleanArrayOf(false, false, false, false)

    /** The left stick's directions held while the map learns (ButtonMap.STICK_UP...). */
    private var stickDown: Set<Int> = emptySet()

    private fun rawKey(event: KeyEvent): Boolean {
        val code = event.keyCode
        val ours = KeyEvent.isGamepadButton(code) || code == KeyEvent.KEYCODE_BACK ||
            code in KeyEvent.KEYCODE_DPAD_UP..KeyEvent.KEYCODE_DPAD_CENTER
        if (!ours) return false
        if (event.repeatCount == 0 && (event.action == KeyEvent.ACTION_DOWN || event.action == KeyEvent.ACTION_UP)) {
            callPage("Front.pad($code, ${event.action == KeyEvent.ACTION_DOWN})")
        }
        return true
    }

    override fun dispatchTouchEvent(event: android.view.MotionEvent): Boolean {
        CrtMenus.straighten(event, page)
        return super.dispatchTouchEvent(event)
    }

    override fun dispatchGenericMotionEvent(event: android.view.MotionEvent): Boolean {
        if (rawKeys && event.source and android.view.InputDevice.SOURCE_CLASS_JOYSTICK != 0) {
            val sides = listOf(
                KeyEvent.KEYCODE_BUTTON_L2 to maxOf(event.getAxisValue(android.view.MotionEvent.AXIS_LTRIGGER), event.getAxisValue(android.view.MotionEvent.AXIS_BRAKE)),
                KeyEvent.KEYCODE_BUTTON_R2 to maxOf(event.getAxisValue(android.view.MotionEvent.AXIS_RTRIGGER), event.getAxisValue(android.view.MotionEvent.AXIS_GAS)),
            )
            sides.forEachIndexed { at, (code, value) ->
                val down = value > 0.5f
                if (down != triggerDown[at]) {
                    triggerDown[at] = down
                    callPage("Front.pad($code, $down)")
                }
            }
            // A d-pad that is a hat: its four directions as buttons, here, so that nothing
            // else takes it for a move about the page (the system's own keys for it never come).
            val hat = listOf(
                KeyEvent.KEYCODE_DPAD_LEFT to (event.getAxisValue(android.view.MotionEvent.AXIS_HAT_X) < -0.5f),
                KeyEvent.KEYCODE_DPAD_RIGHT to (event.getAxisValue(android.view.MotionEvent.AXIS_HAT_X) > 0.5f),
                KeyEvent.KEYCODE_DPAD_UP to (event.getAxisValue(android.view.MotionEvent.AXIS_HAT_Y) < -0.5f),
                KeyEvent.KEYCODE_DPAD_DOWN to (event.getAxisValue(android.view.MotionEvent.AXIS_HAT_Y) > 0.5f),
            )
            hat.forEachIndexed { at, (code, down) ->
                if (down != hatDown[at]) {
                    hatDown[at] = down
                    callPage("Front.pad($code, $down)")
                }
            }
            // The left stick's directions are inputs of their own (a d-pad that comes as the stick).
            val stick = ButtonMap.stickDirections(
                event.getAxisValue(android.view.MotionEvent.AXIS_X), event.getAxisValue(android.view.MotionEvent.AXIS_Y), stickDown)
            for (code in stickDown - stick) callPage("Front.pad($code, false)")
            for (code in stick - stickDown) callPage("Front.pad($code, true)")
            stickDown = stick
            if (tryingPopup) {
                val sticks = listOf(android.view.MotionEvent.AXIS_Y, android.view.MotionEvent.AXIS_Z, android.view.MotionEvent.AXIS_RZ)
                callPage("PopupEditor.sticks(${sticks.joinToString(",") { event.getAxisValue(it).toString() }})")
            }
            // The sticks too stay here: the screen is the controller's alone while it is open.
            return true
        }
        // Triggers that are axes only, as L2 and R2 (dispatchKeyEvent): pressed past half way.
        // A controller that sends their keys as well is left to those.
        if (event.source and android.view.InputDevice.SOURCE_CLASS_JOYSTICK != 0) {
            val device = event.device
            stickAsKeys(event)
            val sides = listOf(
                Triple(KeyEvent.KEYCODE_BUTTON_L2, "TabLeft", maxOf(event.getAxisValue(android.view.MotionEvent.AXIS_LTRIGGER), event.getAxisValue(android.view.MotionEvent.AXIS_BRAKE))),
                Triple(KeyEvent.KEYCODE_BUTTON_R2, "TabRight", maxOf(event.getAxisValue(android.view.MotionEvent.AXIS_RTRIGGER), event.getAxisValue(android.view.MotionEvent.AXIS_GAS))),
            )
            sides.forEachIndexed { at, (code, name, value) ->
                if (device?.hasKeys(code)?.firstOrNull() == true) return@forEachIndexed
                val down = value > 0.5f
                if (down != triggerAsKey[at]) {
                    triggerAsKey[at] = down
                    if (down) shelfKey(name)
                }
            }
        }
        return super.dispatchGenericMotionEvent(event)
    }

    /** The triggers that are axes only, pressed (dispatchGenericMotionEvent). */
    private val triggerAsKey = booleanArrayOf(false, false)

    /** The left stick's directions held (left, right, up, down), and the one that repeats while held. */
    private val stickAsKey = booleanArrayOf(false, false, false, false)
    private var stickRepeat: Runnable? = null

    /**
     * The left stick's directions as the page's arrow keys, repeated while held as a d-pad's keys
     * are, as the desktop's pages go along with the stick (an 8BitDo Micro in D mode sends its
     * d-pad as the stick). The WebView keeps a joystick's moves, so Android makes no keys of the
     * stick. A hat is not read here: Android makes d-pad keys of it by itself, and reading it too
     * moved the page twice a press. The stick counts from 0.6 of its way out and lets go under
     * 0.35, so a stick at rest near the middle never moves the page.
     */
    private fun stickAsKeys(event: android.view.MotionEvent) {
        val stickX = event.getAxisValue(android.view.MotionEvent.AXIS_X)
        val stickY = event.getAxisValue(android.view.MotionEvent.AXIS_Y)
        fun stick(value: Float, at: Int) = value > (if (stickAsKey[at]) ButtonMap.STICK_LET_GO else ButtonMap.STICK_PUSHED)
        val now = booleanArrayOf(stick(-stickX, 0), stick(stickX, 1), stick(-stickY, 2), stick(stickY, 3))
        val names = arrayOf("ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown")
        for (at in now.indices) {
            if (now[at] == stickAsKey[at]) continue
            stickAsKey[at] = now[at]
            if (now[at]) {
                stickRepeat?.let { page.removeCallbacks(it) }
                shelfKey(names[at])
                val again = object : Runnable {
                    override fun run() {
                        if (!stickAsKey[at]) return
                        shelfKey(names[at])
                        page.postDelayed(this, STICK_REPEAT_STEP_MS)
                    }
                }
                stickRepeat = again
                page.postDelayed(again, STICK_REPEAT_FIRST_MS)
            }
        }
        if (now.none { it }) stickRepeat?.let { page.removeCallbacks(it); stickRepeat = null }
    }

    // A controller works the page as the desktop's: the page takes keys, the rest are told here.
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        // The mapping screen learns buttons by place (FaceButtons); the shelf's own keys stay the device's.
        if (rawKeys && rawKey(FaceButtons.byPlace(event, FaceButtons.nintendo(this)))) {
            if (event.keyCode == KeyEvent.KEYCODE_BACK) rawBack = event.action == KeyEvent.ACTION_DOWN
            return true
        }
        // The press closed Button mapping, so its release is not a second Back.
        if (rawBack && event.keyCode == KeyEvent.KEYCODE_BACK) {
            if (event.action == KeyEvent.ACTION_UP) rawBack = false
            return true
        }
        // Handle Back hierarchically: first close any settings screen on the secondary display,
        // then let the WebView dismiss open modals or step up one navigation level, and leave the
        // app only from the top level (never when acting as the home launcher).
        if (event.keyCode == KeyEvent.KEYCODE_BACK) {
            if (event.action == KeyEvent.ACTION_UP && !event.isCanceled) {
                if (closeOnLower() || lowerView()?.sheetKey("Escape") == true) return true
                page.evaluateJavascript("(window.Front && Front.back) ? Front.back() : false") { took ->
                    if (took != "true" && !isHome) leaveByBack()
                }
            }
            return true
        }
        val name = when (event.keyCode) {
            KeyEvent.KEYCODE_BUTTON_A -> "Enter"
            // Start launches the selected title directly; A opens its detail page first.
            KeyEvent.KEYCODE_BUTTON_START -> "Play"
            KeyEvent.KEYCODE_BUTTON_B -> "Escape"
            KeyEvent.KEYCODE_BUTTON_Y -> "Other"
            KeyEvent.KEYCODE_BUTTON_X -> "Art"
            KeyEvent.KEYCODE_BUTTON_L1 -> "PageUp"
            KeyEvent.KEYCODE_BUTTON_R1 -> "PageDown"
            // The triggers: another console (another title on a title's page).
            KeyEvent.KEYCODE_BUTTON_L2 -> "TabLeft"
            KeyEvent.KEYCODE_BUTTON_R2 -> "TabRight"
            KeyEvent.KEYCODE_DPAD_UP -> "ArrowUp"
            KeyEvent.KEYCODE_DPAD_DOWN -> "ArrowDown"
            KeyEvent.KEYCODE_DPAD_LEFT -> "ArrowLeft"
            KeyEvent.KEYCODE_DPAD_RIGHT -> "ArrowRight"
            else -> return super.dispatchKeyEvent(event)
        }
        // Ignore key-repeat events for action buttons so holding A/Start does not repeatedly launch games.
        val once = name == "Enter" || name == "Play" || name == "Other" || name == "Escape" || name == "Art" ||
            name == "TabLeft" || name == "TabRight"
        if (event.action == KeyEvent.ACTION_DOWN && !(once && event.repeatCount > 0)) shelfKey(name)
        return true
    }

    /** Back from the top level: what Android does by itself (the task goes behind, or the page ends). */
    private fun leaveByBack() {
        if (isFinishing || isDestroyed) return
        if (isTaskRoot) moveTaskToBack(true) else finish()
    }

    /**
     * The reader's page that was opened on the second display (settings, dictionaries, a game
     * scripts list), by the classes its task may show; null when none was. Looked for among the
     * app's tasks when Back comes to this page while that one is still open.
     */
    @Volatile
    private var onLower: Set<String>? = null

    /** Shuts the page open on the second display, if one is. True when one was shut. */
    private fun closeOnLower(): Boolean {
        val target = onLower ?: return false
        val tasks = getSystemService(android.app.ActivityManager::class.java)
        val open = runCatching {
            tasks.appTasks.filter { it.taskInfo.baseActivity?.className in target || it.taskInfo.topActivity?.className in target }
        }.getOrDefault(emptyList())
        if (open.isEmpty()) {
            onLower = null
            return false
        }
        open.forEach { task -> runCatching { task.finishAndRemoveTask() } }
        onLower = null
        return true
    }

    /** A picture for the box art window, from Android's picker. */
    private val pickPicture = registerForActivityResult(
        androidx.activity.result.contract.ActivityResultContracts.GetContent()
    ) { uri: Uri? ->
        if (uri == null) return@registerForActivityResult
        Thread {
            val path = BoxArt.take(this, uri)
            callPage(if (path != null) "window.BoxArt && BoxArt.picture(${JSONObject.quote(path)}, 'file')" else "window.BoxArt && BoxArt.said('Selected file isn\\'t an image')")
        }.apply { isDaemon = true }.start()
    }

    /** A picture shared to Furoshiki (a browser's Share image), for the box art window if it is up. */
    private fun sharedPicture(intent: Intent?) {
        if (intent?.action != Intent.ACTION_SEND || intent.type?.startsWith("image/") != true) return
        @Suppress("DEPRECATION")
        val uri = (if (android.os.Build.VERSION.SDK_INT >= 33) intent.getParcelableExtra(Intent.EXTRA_STREAM, Uri::class.java)
                   else intent.getParcelableExtra(Intent.EXTRA_STREAM) as? Uri) ?: return
        intent.action = Intent.ACTION_MAIN // once
        Thread {
            val path = BoxArt.take(this, uri) ?: return@Thread
            callPage("if (window.BoxArt) BoxArt.picture(${JSONObject.quote(path)}, 'shared')")
        }.apply { isDaemon = true }.start()
    }

    private val pickFolder = registerForActivityResult(
        androidx.activity.result.contract.ActivityResultContracts.OpenDocumentTree()
    ) { tree: Uri? ->
        val path = tree?.let { Places.pathOfTree(DocumentsContract.getTreeDocumentId(it)) }
        if (path == null) {
            // Nothing chosen: the page goes on all the same (its setup's next step).
            checkFolder = false
            callPage("Front.reload()")
            return@registerForActivityResult
        }
        val known = Places.folders(this)
        val fresh = path !in known
        Places.setFolders(this, (known + path).distinct())
        putBack(path)
        scan()
        callPage("Front.reload()")
        // Add game's folder: what it holds is shown before it is kept (Front.found).
        if (checkFolder) {
            checkFolder = false
            callPage("Front.found(${JSONObject().put("folder", path).put("fresh", fresh)})")
        }
    }

    /** True while Add game's folder picker is open: its folder is shown before it is kept. */
    @Volatile
    private var checkFolder = false

    /** The games the user removed from the library, by file: their files stay, the shelf leaves them out. */
    private fun removedPaths(): Set<String> =
        getSharedPreferences("library", MODE_PRIVATE).getStringSet("removed", emptySet()).orEmpty()

    private fun setRemoved(paths: Set<String>) =
        getSharedPreferences("library", MODE_PRIVATE).edit().putStringSet("removed", paths).apply()

    /** The removed games in `folder` (or that file) come back: it was added again. */
    private fun putBack(folder: String) =
        setRemoved(removedPaths().filterNot { it == folder || it.startsWith(folder.trimEnd('/') + "/") }.toSet())

    /** The console whose BIOS folder the folder picker is choosing (a core's settings). */
    @Volatile
    private var biosFor: String? = null
    private val pickBiosFolder = registerForActivityResult(
        androidx.activity.result.contract.ActivityResultContracts.OpenDocumentTree()
    ) { tree: Uri? ->
        val key = biosFor
        if (tree == null || key == null) return@registerForActivityResult
        val path = Places.pathOfTree(DocumentsContract.getTreeDocumentId(tree))
        if (path != null) {
            Places.setChosenBios(this, key, path)
            callPage("Front.said(${JSONObject.quote("BIOS folder: " + Bios.shown(path))}); Front.reload()")
        } else {
            callPage("Front.said('Choose a folder on this device\\'s storage.')")
        }
    }

    /** The console and the game whose GPU driver the file picker is choosing ("" for every game of the console). */
    @Volatile
    private var driverFor = "" to ""
    private val pickDriver = registerForActivityResult(
        androidx.activity.result.contract.ActivityResultContracts.OpenDocument()
    ) { uri: Uri? ->
        if (uri == null) return@registerForActivityResult
        val name = contentResolver.query(uri, arrayOf(android.provider.OpenableColumns.DISPLAY_NAME), null, null, null)
            ?.use { if (it.moveToFirst()) it.getString(0) else null }.orEmpty()
        installDriver(driverFor.first, driverFor.second) {
            GpuDrivers.install(this, name) { contentResolver.openInputStream(uri) ?: throw java.io.IOException("The file couldn't be opened") }
        }
    }

    /** The releases the page lists, by id, as they were last fetched. */
    @Volatile
    private var driverReleases: Map<String, GpuDrivers.Release> = emptyMap()

    /** Installs a driver off the main thread and uses it for [game] ("" for every game of [console]). */
    private fun installDriver(console: String, game: String, install: () -> GpuDrivers.Installed) {
        thread(name = "GpuDrivers") {
            try {
                val driver = install()
                Places.playSettings(this).set(GpuDrivers.setting(console), driver.id, console, game)
                callPage("Front.driverInstalled(${JSONObject.quote(driver.name)}, ${JSONObject.quote(console)}, ${JSONObject.quote(game)})")
            } catch (e: java.io.IOException) {
                callPage("Front.said(${JSONObject.quote("Couldn't install driver: ${e.message ?: e.javaClass.simpleName}")})")
            }
        }
    }

    companion object {
        /** Whether this process has put the cores folder right (CoreStore.cleanUp). */
        private val coresChecked = java.util.concurrent.atomic.AtomicBoolean()

        private const val KEY_OFFERED = "getting_started_offered"
        private const val KEY_CORES_MIGRATION_OFFERED = "cores_migration_offered"

        /** A held stick direction's first repeat, then each after it, as a held d-pad key's. */
        private const val STICK_REPEAT_FIRST_MS = 380L
        private const val STICK_REPEAT_STEP_MS = 110L

        /** How long one console's look may take before the next is looked at anyway. */
        private const val SCAN_AT_MOST_MS = 120_000L

        /** Minimum interval between automatic library scans ([scanIfDue]); manual scans run immediately. */
        private const val AUTO_SCAN_MS = 30L * 60 * 1000
        private const val KEY_LAST_SCAN = "last_scan"
        /** The last scan was on a connection without unasked downloads. */
        private const val KEY_DOWNLOADS_WAIT = "downloads-wait"

        /**
         * A JavaScript expression for the name of the Settings group that holds Version and Update,
         * as the page calls it in this build (ABOUT_TITLE in front.js).
         */
        private const val ABOUT_GROUP = "(typeof ABOUT_TITLE === 'string' ? ABOUT_TITLE : 'About')"

        /** The page while it is in front: what the second display's own page talks to. */
        @Volatile
        var front: HomeActivity? = null
    }

    /** What the page may ask. Called on a thread of the page's. */
    private inner class Bridge {
        // ---- The CRT filter's page (crt.js) ----

        /** The filter's rows as JSON (shared/reader/core/crt_jni.h). */
        @JavascriptInterface
        fun crtTable(): String {
            GameNative.ensureLoaded()
            return CrtNative.table()
        }

        /** Whose CRT filter the page can change: all consoles, each console that has one, and the game playing. */
        @JavascriptInterface
        fun crtTargets(): String = targets({ NativeLogic.takesCrt(it) }) { console, game ->
            CrtLayers.target(CrtLayers.settings(this@HomeActivity), console, game)
        }

        /**
         * The layers a page of settings can change ("Settings for"): all consoles, each console that
         * [has] them, and the game playing; `at` is the one it opens with, as [target] says for that game.
         */
        private fun targets(has: (String) -> Boolean, target: (String, String) -> Pair<String, String>): String {
            val list = JSONArray().put(JSONObject().put("name", "All consoles").put("console", "").put("game", ""))
            val all = JSONArray(consoles())
            for (i in 0 until all.length()) {
                val one = all.getJSONObject(i)
                if (has(one.getString("key"))) list.put(JSONObject().put("name", one.getString("short")).put("console", one.getString("key")).put("game", ""))
            }
            var at = 0
            val playing = HomeScreen.playing(this@HomeActivity)
            val console = playing?.optString("console").orEmpty()
            if (playing != null && Places.CORES.containsKey(console) && has(console)) {
                val id = playing.optString("game")
                if (id.isNotEmpty()) list.put(JSONObject().put("name", titleOf(playing.optString("path"), console, id)).put("console", console).put("game", id))
                val (ofConsole, ofGame) = target(console, id)
                at = (0 until list.length()).firstOrNull { list.getJSONObject(it).let { one -> one.getString("console") == ofConsole && one.getString("game") == ofGame } } ?: 0
            }
            return JSONObject().put("targets", list).put("at", at).toString()
        }

        /** What the settings row says of every console at once. */
        @JavascriptInterface
        fun crtSummary(): String {
            GameNative.ensureLoaded()
            val all = JSONArray(consoles())
            val keys = List(all.length()) { all.getJSONObject(it).getString("key") }.filter { NativeLogic.takesCrt(it) }
            return CrtLayers.summary(CrtLayers.settings(this@HomeActivity), CrtLayers.first(), keys, CrtLayers.screens())
        }

        /** Every value on that layer, as "key=value;...". */
        @JavascriptInterface
        fun crtValues(console: String, game: String): String = CrtLayers.values(applicationContext, console, game)

        /** Whether that layer has values of its own. */
        @JavascriptInterface
        fun crtOwn(console: String, game: String): Boolean = CrtLayers.settings(applicationContext).isSet(CrtLayers.KEY, console, game)

        @JavascriptInterface
        fun crtShader(): String = CrtNative.shader()

        /** Keeps every value ("key=value;...") on that layer; an empty text takes the layer's own out. */
        @JavascriptInterface
        fun setCrt(console: String, game: String, text: String): Boolean {
            val play = CrtLayers.settings(applicationContext)
            val kept = if (text.isEmpty()) play.set(CrtLayers.KEY, "", console, game)
            else CrtLayers.store(play, CrtLayers.first(), CrtLayers.parse(text), console, game)
            runOnUiThread { CrtMenus.refresh(applicationContext) }
            return kept
        }

        /** The shader's 32 numbers with those values for a picture of that size, with commas. */
        @JavascriptInterface
        fun crtPack(values: String, sourceWidth: Int, sourceHeight: Int, width: Int, height: Int, lines: Int): String =
            CrtNative.pack(values, sourceWidth, sourceHeight, width, height, lines, false).joinToString(",")

        /** A console's preview picture, handed to the open page (Shots.picture): the one kept, then another where one is found. */
        @JavascriptInterface
        fun crtPicture(console: String) = previewShots {
            showPreview(console)
            if (PreviewShots.look(applicationContext, previewGames(), previewPlatform(console))) showPreview(console)
        }

        /** Another screenshot at random: Shots.picture, or Shots.none where none came. */
        @JavascriptInterface
        fun crtAnother(console: String) = previewShots {
            if (!PreviewShots.another(applicationContext, previewGames(), previewPlatform(console)) || !showPreview(console)) {
                callPage("Shots.none()")
            }
        }

        /** The console's own screenshots where VNDB's can stand for its screen, else all consoles'. */
        private fun previewPlatform(console: String) =
            if (console.isEmpty()) "" else ArtFinder.vndbPlatform(console).takeIf { PreviewShots.hasOne(applicationContext, it) }.orEmpty()

        private fun previewShots(work: () -> Unit) {
            thread(name = "CrtPreview") { runCatching(work).onFailure { android.util.Log.i("Furoshiki", "CRT preview: ${it.message}") } }
        }

        private fun showPreview(console: String): Boolean {
            val shot = PreviewShots.kept(applicationContext, previewPlatform(console)) ?: return false
            val data = android.util.Base64.encodeToString(shot.file.readBytes(), android.util.Base64.NO_WRAP)
            callPage("Shots.picture('data:image/jpeg;base64,$data', ${shot.lines}, ${shot.square}, '$console')")
            return true
        }

        /** The library's games as the preview looks for a screenshot of one, the last read first. */
        private fun previewGames(): List<PreviewShots.Game> {
            val games = JSONArray(games())
            return (0 until games.length()).mapNotNull { games.optJSONObject(it) }.sortedByDescending { it.optString("last") }.map {
                val (english, vndb) = Covers.recordOf(applicationContext, it.optString("id"))
                PreviewShots.Game(it.optString("title"), english, vndb, ArtFinder.vndbPlatform(it.optString("console")))
            }
        }

        // ---- The popup's editor (popup-editor.js) ----

        @JavascriptInterface
        fun popupTargets(): String = targets({ true }) { console, game -> PopupLayers.of(this@HomeActivity).target(console, game) }

        /** What the page draws the popup with whatever is set: its document, the sample word, the marks of the buttons. */
        @JavascriptInterface
        fun popupBase(): String {
            val settings = ReaderSettings(applicationContext)
            val styles = runCatching { io.github.sommepo.furoshiki.reader.dict.DictionaryStore.get(applicationContext).database.styles() }.getOrDefault(emptyMap())
            return JSONObject().put("page", assets.open("reader/popup/popup.html").bufferedReader().use { it.readText() })
                .put("sample", PopupPage.SAMPLE).put("console", PopupPage.consoleCss(this@HomeActivity)).put("device", PopupPage.DEVICE_CSS)
                .put("dictionaries", JSONObject(styles)).put("keys", PadNames.current(this@HomeActivity).let { PadNames.popupKeys(it, false).put("into", it.r3).put("back", it.south) })
                .put("corner", settings.cardCorner).put("mark", settings.popupMarkUnknown).put("fits", settings.popupFitEntry)
                .put("height", if (settings.popupFitEntry) ReaderSettings.POPUP_FIT_LIMIT_PERCENT else settings.popupHeightPercent)
                .put("labels", JSONObject().put("add", getString(R.string.reader_lookup_add)).put("addAudio", getString(R.string.reader_lookup_add_audio))
                    .put("book", getString(R.string.reader_lookup_in_deck)).put("more", getString(R.string.reader_lookup_more)))
                .toString()
        }

        /** Everything set on that layer: the style and the others, what was changed on it, what can be, and the stylesheets. */
        @JavascriptInterface
        fun popupState(console: String, game: String): String {
            val layers = PopupLayers.of(this@HomeActivity)
            val settings = ReaderSettings(applicationContext)
            val style = layers.style(console, game)
            val custom = layers.custom(style, console, game)
            val values = resources.getStringArray(R.array.reader_popup_theme_values)
            val names = resources.getStringArray(R.array.reader_popup_theme_entries)
            val styles = JSONArray()
            values.forEachIndexed { at, value ->
                val changed = layers.custom(settings.themeOf(value), console, game).length() > 0
                styles.put(JSONObject().put("value", value).put("name", names[at]).put("changed", changed))
            }
            val opacity = layers.opacity(console, game)
            return JSONObject().put("styles", styles).put("style", layers.saved(console, game)).put("custom", custom)
                .put("offered", PopupLayers.offered(this@HomeActivity, style, custom)).put("opacity", opacity)
                .put("scale", layers.scale(console, game)).put("own", console.isNotEmpty() && layers.hasOwn(console, game))
                .put("theme", if (style == "console") "" else PopupPage.themeCss(this@HomeActivity, style))
                .put("css", settings.preferences.getString(ReaderSettings.KEY_POPUP_CSS, "") + "\n" + PopupLayers.css(this@HomeActivity, style, custom))
                .put("look", settings.popupLook.put("opacity", opacity)).toString()
        }

        /** Changes one thing on that layer: "style", "opacity", "scale", one of the four custom values, "reset" or "clear". */
        @JavascriptInterface
        fun setPopup(console: String, game: String, what: String, value: String): Boolean {
            val layers = PopupLayers.of(this@HomeActivity)
            val kept = when (what) {
                "style" -> layers.setStyle(value, console, game)
                "opacity" -> layers.setOpacity(value.toInt().coerceIn(20, 100), console, game)
                "scale" -> layers.setScale(value.toInt().coerceIn(60, 200), console, game)
                PopupLayers.FONT, PopupLayers.GROUND, PopupLayers.TEXT, PopupLayers.HIGHLIGHT -> layers.setCustom(what, value, console, game)
                "reset" -> layers.reset(console, game)
                "clear" -> layers.clear(console, game)
                else -> false
            }
            // For the popups of this process (the backlog's); the game's reads them when it comes back.
            PopupLayers.load(applicationContext)
            return kept
        }

        @Volatile
        private var popupWords: List<PopupWords.Word> = emptyList()

        /** Reads the console's screenshot and hands its words to PopupEditor.words: their boxes, the one to begin with, why there are none. */
        @JavascriptInterface
        fun findPopupWords(console: String, game: String) = previewShots {
            fun answer(words: List<PopupWords.Word>, note: String) {
                popupWords = words
                val boxes = JSONArray(words.map { word -> JSONArray(word.box.map { it.toDouble() }) })
                callPage("PopupEditor.words($boxes, ${PopupWords.best(words)}, ${JSONObject.quote(note)}, ${JSONObject.quote(console)})")
            }
            val shot = PreviewShots.kept(applicationContext, previewPlatform(console)) ?: return@previewShots answer(emptyList(), "")
            PopupWords.missing(this@HomeActivity)?.let { return@previewShots answer(emptyList(), it) }
            val found = runCatching { PopupWords.find(this@HomeActivity, android.graphics.BitmapFactory.decodeFile(shot.file.path), game) }
                .onFailure { android.util.Log.i("Furoshiki", "Popup editor: ${it.message}") }.getOrDefault(emptyList())
            answer(found, if (found.isEmpty()) getString(R.string.popup_no_words) else "")
        }

        /** The entries of one of the words found, as the popup's page takes them. */
        @JavascriptInterface
        fun popupEntries(index: Int): String {
            val word = popupWords.getOrNull(index) ?: return "[]"
            val kinds = ReaderSettings(applicationContext).dictionaryKinds
            return JSONArray(word.results.mapIndexed { at, result -> PopupModel.entry(result, null, kinds).put("unknown", at == 0) }).toString()
        }

        /** The controller's buttons go to PopupEditor.pad and its sticks to PopupEditor.sticks, not to the page's rows. */
        @JavascriptInterface
        fun tryPopup(on: Boolean) {
            listenRaw(on)
            tryingPopup = on
        }

        /** Whether the preview can take screenshots, and whether those not rated safe are allowed. */
        @JavascriptInterface
        fun crtScreenshots(): Boolean = ArtSources.load(applicationContext).vndb

        @JavascriptInterface
        fun crtNsfw(): Boolean = PreviewShots.nsfw(applicationContext)

        /** True when the screenshot shown has to go. */
        @JavascriptInterface
        fun setCrtNsfw(on: Boolean): Boolean = PreviewShots.setNsfw(applicationContext, on)

        @JavascriptInterface
        fun crtInMenus(): Boolean = CrtMenus.wanted(applicationContext)

        @JavascriptInterface
        fun setCrtInMenus(on: Boolean) {
            CrtMenus.setWanted(applicationContext, on)
            runOnUiThread { CrtMenus.refresh(applicationContext) }
        }

        /** Where the page shows its filtered picture, in the screen's pixels; an empty place once it is closed. */
        @JavascriptInterface
        fun crtClear(left: Float, top: Float, right: Float, bottom: Float) = runOnUiThread {
            CrtMenus.setClear(if (right > left && bottom > top) android.graphics.RectF(left, top, right, bottom) else null)
        }

        @JavascriptInterface
        fun asset(path: String): String = assets.open("front/$path").bufferedReader().use { it.readText() }

        /** A file of the page's that is not text (pads.js), in base64. */
        @JavascriptInterface
        fun assetData(path: String): String = assets.open("front/$path").use { android.util.Base64.encodeToString(it.readBytes(), android.util.Base64.NO_WRAP) }

        /** Returns true if a secondary display is showing the selected title panel so the primary screen shows only the shelf. */
        @JavascriptInterface
        fun twoScreens(): Boolean = lower?.display?.isValid == true || LowerActivity.live != null

        /** Whether the device has a second display at all (no on-screen controls there, map.js). */
        @JavascriptInterface
        fun hasSecondDisplay(): Boolean = io.github.sommepo.furoshiki.reader.ReaderSettings.hasSecondDisplay(this@HomeActivity)

        @JavascriptInterface
        fun lower(json: String) {
            LowerView.lastShown = json
            runOnUiThread {
                lower?.view?.tell()
                LowerActivity.live?.tell()
            }
        }

        @JavascriptInterface
        fun themes(): String = JSONArray(assets.list("front/themes").orEmpty().toList()).toString()

        @JavascriptInterface
        fun icon(): String = AppIcon.label(this@HomeActivity)

        @JavascriptInterface
        fun pickIcon() = runOnUiThread { AppIcon.pick(this@HomeActivity) { callPage("Front.reload()") } }

        @JavascriptInterface
        fun hasAccess(): Boolean = this@HomeActivity.hasAccess()

        @JavascriptInterface
        fun askAccess() = runOnUiThread {
            // Some devices have only the list of every app, and some neither.
            val opened = listOf(
                Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:$packageName")),
                Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION),
            ).any { page -> runCatching { startActivity(page) }.isSuccess }
            if (!opened) android.widget.Toast.makeText(this@HomeActivity,
                "Couldn't open the setting. Allow access to all files for Furoshiki in Android settings.", android.widget.Toast.LENGTH_LONG).show()
        }

        /**
         * A console's BIOS (firmware, keys) folder for its core's settings: what it is called, the
         * folder in use, whether it was chosen, and what is amiss; empty for a console with none.
         */
        @JavascriptInterface
        fun biosFolder(console: String): String {
            if (console !in Places.BIOS_FOLDERS) return ""
            val chosen = Places.chosenBios(this@HomeActivity, console)
            val folder = chosen ?: Places.bios(this@HomeActivity, console)?.path
            return JSONObject()
                .put("name", when (console) { "psvita" -> "Firmware folder"; "switch" -> "Keys folder"; else -> "BIOS folder" })
                .put("folder", folder?.let { Bios.shown(it) } ?: "")
                .put("chosen", chosen != null)
                .put("state", Places.biosState(this@HomeActivity, console)?.name?.lowercase() ?: "")
                .put("problem", Bios.problem(this@HomeActivity, console) ?: "")
                .toString()
        }

        /** Asks for a folder to take [console]'s BIOS from. */
        @JavascriptInterface
        fun chooseBiosFolder(console: String) {
            if (console !in Places.BIOS_FOLDERS) return
            biosFor = console
            runOnUiThread { runCatching { pickBiosFolder.launch(null) } }
        }

        /** Looks for [console]'s BIOS in the game folders again, the folder chosen for it forgotten. */
        @JavascriptInterface
        fun forgetBiosFolder(console: String) {
            Places.setChosenBios(this@HomeActivity, console, null)
        }

        /** A console's GPU drivers (GpuDrivers.about), for one game or, with "", all of them; empty where the core opens none. */
        @JavascriptInterface
        fun gpuDrivers(console: String, game: String): String =
            if (GpuDrivers.supported(this@HomeActivity, console)) GpuDrivers.about(this@HomeActivity, console, game).toString() else ""

        /** The drivers that a source has for this GPU: the page is handed them (Front.driverReleases). */
        @JavascriptInterface
        fun findDrivers(source: String) {
            val from = GpuDrivers.SOURCES.firstOrNull { it.id == source } ?: return
            thread(name = "GpuDrivers") {
                try {
                    val found = GpuDrivers.fetchReleases(from, GpuDrivers.Gpu(GpuDrivers.gpuName()))
                    driverReleases = found.associateBy { it.id }
                    val list = JSONArray(found.map { JSONObject().put("id", it.id).put("name", it.name) })
                    callPage("Front.driverReleases(${JSONObject.quote(source)}, $list)")
                } catch (e: java.io.IOException) {
                    callPage("Front.driverReleases(${JSONObject.quote(source)}, null, ${JSONObject.quote(e.message ?: e.javaClass.simpleName)})")
                }
            }
        }

        /** Downloads one of the drivers last listed and uses it. */
        @JavascriptInterface
        fun fetchDriver(release: String, console: String, game: String) {
            val wanted = driverReleases[release] ?: return
            installDriver(console, game) { GpuDrivers.install(this@HomeActivity, wanted) }
        }

        /** A driver from a file, chosen with Android's picker. */
        @JavascriptInterface
        fun importDriver(console: String, game: String) {
            driverFor = console to game
            runOnUiThread { runCatching { pickDriver.launch(arrayOf("application/zip", "application/octet-stream", "application/x-zip-compressed")) } }
        }

        @JavascriptInterface
        fun deleteDriver(id: String) = GpuDrivers.delete(this@HomeActivity, id)

        /** The variables for Mesa drivers, typed. */
        @JavascriptInterface
        fun askDriverVariables(console: String) = runOnUiThread { askDriverVariablesNow(console) }


        /** The games the last look found, each with what was read of it. */
        @JavascriptInterface
        fun games(): String {
            val list = JSONArray()
            for (key in Places.libraryKeys(this@HomeActivity)) {
                try {
                    // One entry a game, its discs as one, also in a list made before that was so.
                    val found = ScanService.oneEntryAGame(JSONArray(Places.gamesFile(this@HomeActivity, key).readText()), ScanService.records(this@HomeActivity))
                    for (i in 0 until found.length()) list.put(found.get(i))
                } catch (_: Exception) {
                    // Not looked through yet.
                }
            }
            // Games the user removed stay off the shelf.
            val removed = removedPaths()
            if (removed.isNotEmpty()) {
                for (i in list.length() - 1 downTo 0) {
                    if (list.optJSONObject(i)?.optString("path") in removed) list.remove(i)
                }
            }
            // The titles other apps play (Add a title), read as their companion.
            val apps = io.github.sommepo.furoshiki.companion.AppTitles.list(this@HomeActivity)
            for (i in 0 until apps.length()) {
                val app = apps.getJSONObject(i)
                val id = app.optString("id")
                AppArt.coverOf(this@HomeActivity, id)?.let { app.put("cover", it.path) }
                Covers.spineOf(this@HomeActivity, app.optString("console"), id)?.let { app.put("spine", it.path) }
                list.put(app)
            }
            val read = database.gameTotals().associateBy { it.game }
            // A game saved and quit: the state its next start offers.
            val states = ResumeNotes.offered(this@HomeActivity, (0 until list.length()).mapNotNull { list.optJSONObject(it) })
            for (i in 0 until list.length()) {
                val game = list.getJSONObject(i)
                states[game.optString("id")]?.let { game.put("state", it) }
                val totals = read[game.getString("id")] ?: continue
                game.put("chars", totals.counters.characters).put("activeMs", totals.counters.activeMs)
                totals.lastDay?.let { game.put("last", it) }
            }
            return list.toString()
        }

        /** Settings › Library, *Supported games not in library*: whether the shelf shows them too. */
        @JavascriptInterface
        fun showsMissing(): Boolean = MissingGames.shown(this@HomeActivity)

        @JavascriptInterface
        fun showMissing(on: Boolean) {
            MissingGames.show(this@HomeActivity, on)
            if (on) MissingGames.refresh(this@HomeActivity, asked = true) { callPage("Front.reload()") }
        }

        /** The games with a published script that are not in the library, as the page's games are; none while not shown. */
        @JavascriptInterface
        fun missing(): String {
            if (!MissingGames.shown(this@HomeActivity)) return "[]"
            MissingGames.refresh(this@HomeActivity) { callPage("Front.reload()") }
            return MissingGames.list(this@HomeActivity).toString()
        }

        /**
         * The consoles whose BIOS is missing or still zipped, each with what to do about it
         * (Bios.problem): the page says it on those consoles' games and in the setup's games step.
         */
        @JavascriptInterface
        fun bios(): String {
            val out = JSONObject()
            for (key in Places.BIOS_FOLDERS.keys) {
                if (key !in Places.CORES) continue
                runCatching { Bios.problem(this@HomeActivity, key) }.getOrNull()?.let { out.put(key, it) }
            }
            return out.toString()
        }

        /**
         * The kinds of file a scan takes as games, by console: what each emulator said of itself at
         * the last scan (`types` in core-<key>.json, which ScanService goes by). Empty before a first scan.
         */
        @JavascriptInterface
        fun gameTypes(): String {
            val list = JSONArray()
            for (key in Places.CORES.keys) {
                val types = runCatching { JSONObject(Places.coreFile(this@HomeActivity, key).readText()).getJSONArray("types") }.getOrNull() ?: continue
                list.put(JSONObject().put("name", Places.shortName(key)).put("types", types))
            }
            return list.toString()
        }

        /**
         * Whether a dictionary is installed (a game's names dictionary apart): the setup's
         * dictionary step is done only then, or when it is skipped. The library is shared with the
         * game's process and read again when that one changed it (shared/dict/library.cpp).
         */
        @JavascriptInterface
        fun hasDictionary(): Boolean = runCatching {
            io.github.sommepo.furoshiki.reader.dict.DictionaryStore.get(applicationContext).database.dictionaries().any { it.scope.isEmpty() }
        }.getOrDefault(false)

        /** A reading goal in characters ("daily", "weekly", "monthly", "yearly"), 0 while not set. */
        @JavascriptInterface
        fun goal(kind: String): Int {
            val value = getSharedPreferences("home", MODE_PRIVATE).getInt("goal_$kind", 0)
            if (kind == "daily") {
                val prefs = androidx.preference.PreferenceManager.getDefaultSharedPreferences(this@HomeActivity)
                if (prefs.getInt(io.github.sommepo.furoshiki.reader.ReaderSettings.KEY_DAILY_GOAL, -1) != value) {
                    prefs.edit().putInt(io.github.sommepo.furoshiki.reader.ReaderSettings.KEY_DAILY_GOAL, value).apply()
                }
            }
            return value
        }

        @JavascriptInterface
        fun setGoal(kind: String, characters: Int) {
            if (kind !in setOf("daily", "weekly", "monthly", "yearly")) return
            val clamped = characters.coerceIn(0, 100_000_000)
            getSharedPreferences("home", MODE_PRIVATE).edit().putInt("goal_$kind", clamped).apply()
            if (kind == "daily") {
                androidx.preference.PreferenceManager.getDefaultSharedPreferences(this@HomeActivity).edit()
                    .putInt(io.github.sommepo.furoshiki.reader.ReaderSettings.KEY_DAILY_GOAL, clamped).apply()
            }
            SharedStats.shareGoals(this@HomeActivity)
        }

        /** The shared statistics folder (SharedStats), and how many other devices it held at the last look. */
        @JavascriptInterface
        fun statsFolder(): String = JSONObject().put("path", SharedStats.folder(this@HomeActivity).path)
            .put("devices", sharedDevices).put("access", hasAccess()).toString()

        @JavascriptInterface
        fun askStatsFolder() = runOnUiThread { typeStatsFolder() }

        /** Today, the whole, the last thirty days, a year of days and the games, with the other devices' reading added. */
        @JavascriptInterface
        fun stats(): String {
            val today = ReadingRules.readingDay(System.currentTimeMillis())
            // The side text is made from the figures as added up, other devices' reading included.
            val counters = { chars: Long, activeMs: Long ->
                JSONObject().put("chars", chars).put("activeMs", activeMs)
                    .put("text", SessionSummary.format(io.github.sommepo.furoshiki.reader.stats.ReadingCounters(activeMs = activeMs, characters = chars)))
            }
            val games = JSONArray()
            for (game in database.gameTotals()) {
                games.put(counters(game.counters.characters, game.counters.activeMs).put("title", game.title).put("id", game.game))
            }
            // The other devices' reading (SharedStats: the shared folder with access to shared
            // storage, and the save sync service's records), read again only as it changes.
            val others = sharedFigures()
            sharedDevices = others.second
            // Every day read, for the last thirty days, a year of days for the Statistics page
            // (its weeks, streak and peak days) and the days read.
            val byDay = java.util.TreeMap<String, LongArray>()
            for ((day, c) in database.dailyHistory(null, 100_000)) byDay.getOrPut(day) { LongArray(2) }.let { it[0] += c.characters; it[1] += c.activeMs }
            for (one in others.first) byDay.getOrPut(one.day) { LongArray(2) }.let { it[0] += one.chars; it[1] += one.activeMs }
            if (others.second > 0) {
                // The other devices' games beside this one's, added up by ID.
                val seen = HashMap<String, JSONObject>()
                for (i in 0 until games.length()) games.getJSONObject(i).let { seen[it.optString("id")] = it }
                val added = HashSet<String>()
                for (one in others.first) {
                    val game = seen.getOrPut(one.game) {
                        JSONObject().put("id", one.game).put("title", one.title).put("chars", 0L).put("activeMs", 0L).also { games.put(it) }
                    }
                    game.put("chars", game.optLong("chars") + one.chars).put("activeMs", game.optLong("activeMs") + one.activeMs)
                    added.add(one.game)
                }
                for (id in added) seen[id]?.let { game ->
                    game.put("text", counters(game.optLong("chars"), game.optLong("activeMs")).getString("text"))
                }
            }
            val days = JSONArray()
            for ((day, sums) in byDay.descendingMap().entries.take(30)) days.put(JSONObject().put("day", day).put("chars", sums[0]))
            val year = JSONArray()
            for ((day, sums) in byDay.descendingMap().entries.take(400)) {
                year.put(JSONObject().put("day", day).put("chars", sums[0]).put("ms", sums[1]))
            }
            val own = database.totals()
            val todayOwn = database.dayTotals(today)
            val otherAll = others.first.fold(longArrayOf(0, 0)) { sum, one -> sum[0] += one.chars; sum[1] += one.activeMs; sum }
            val otherToday = others.first.filter { it.day == today.toString() }.fold(longArrayOf(0, 0)) { sum, one -> sum[0] += one.chars; sum[1] += one.activeMs; sum }
            val withOthers = { c: io.github.sommepo.furoshiki.reader.stats.ReadingCounters, add: LongArray ->
                counters(c.characters + add[0], c.activeMs + add[1])
            }
            return JSONObject().put("today", withOthers(todayOwn, otherToday))
                .put("total", withOthers(own, otherAll)).put("days", days).put("games", games)
                .put("year", year).put("day", today.toString()).put("devices", others.second)
                .put("daysRead", byDay.values.count { it[0] > 0 }).toString()
        }

        /** The rows of history.js ([ReadingHistory.rows]). */
        @JavascriptInterface
        fun readingHistory(view: String, key: String, from: String): String {
            val titles = database.gameTotals().associate { it.game to it.title }
            return ReadingHistory.rows(view, key, from, database.readingRecords(), sharedFigures().first, titles).toString()
        }

        /** Takes [records], a list of session and day, out of the statistics; the number [undoReading] takes. */
        @JavascriptInterface
        fun deleteReading(records: String): Long {
            val list = JSONArray(records).let { all -> List(all.length()) { i -> all.getJSONArray(i).let { it.getLong(0) to it.getString(1) } } }
            return changeReading { it.deleteReading(list, System.currentTimeMillis()) }
        }

        @JavascriptInterface
        fun undoReading(deletion: Long) = changeReading { it.restoreReading(deletion) }

        @JavascriptInterface
        fun restoreReading() = changeReading { it.restoreReading() }

        /** The characters of deleted reading that can still be put back. */
        @JavascriptInterface
        fun deletedReading(): Long = database.deletedCharacters(System.currentTimeMillis())

        private fun <T> changeReading(change: (ReaderDatabase) -> T): T =
            io.github.sommepo.furoshiki.reader.ReaderSession.changeReading(this@HomeActivity, change)
                .also { sharedDue = true } // the shared folder's record of this device is written again

        @JavascriptInterface
        fun folders(): String = JSONArray(Places.folders(this@HomeActivity)).toString()

        @JavascriptInterface
        fun addFolder() = runOnUiThread { pickFolder.launch(null) }

        @JavascriptInterface
        fun removeFolder(path: String) = runOnUiThread {
            Places.setFolders(this@HomeActivity, Places.folders(this@HomeActivity) - path)
            this@HomeActivity.scan()
            callPage("Front.reload()")
        }

        @JavascriptInterface
        fun scan() = runOnUiThread { this@HomeActivity.scan() }

        @JavascriptInterface
        fun play(path: String, console: String, game: String) = runOnUiThread { startGame(path, console, game) }

        /** What the shelf calls each game, by its path (HomeScreen.titleOf). */
        @JavascriptInterface
        fun shelfNames(names: String) = HomeScreen.setNames(this@HomeActivity, names)

        /** The game held in play ended, its place saved: this app's, or another app's by its companion. */
        @JavascriptInterface
        fun quitPlaying() = runOnUiThread {
            if (!HomeScreen.gameProcess(this@HomeActivity)) {
                HomeScreen.setPlaying(this@HomeActivity, null)
                callPage("Front.reload()")
                return@runOnUiThread
            }
            if (HomeScreen.playing(this@HomeActivity)?.let { HomeScreen.isCompanion(it) } == false) {
                startActivity(
                    HomeScreen.apart(this@HomeActivity, Intent(this@HomeActivity, GameActivity::class.java))
                        .addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT).putExtra(GameActivity.EXTRA_QUIT, true)
                )
                return@runOnUiThread
            }
            startActivity(
                Intent(this@HomeActivity, io.github.sommepo.furoshiki.companion.CompanionActivity::class.java)
                    .putExtra(io.github.sommepo.furoshiki.companion.CompanionActivity.EXTRA_QUIT, true)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            )
        }

        /** *Add a title*: a game [label] plays, its name asked for here. */
        @JavascriptInterface
        fun addTitle(app: String, activity: String, label: String) = runOnUiThread { askTitle(app, activity, label) }

        /** Add game's folder: chosen, added and looked through, then shown (Front.found) before it is kept. */
        @JavascriptInterface
        fun addFolderToCheck() = runOnUiThread {
            checkFolder = true
            pickFolder.launch(null)
        }

        /** Add game's folder not kept: out of the game folders again, and the library looked through. */
        @JavascriptInterface
        fun takeFolderBack(path: String) = runOnUiThread {
            Places.setFolders(this@HomeActivity, Places.folders(this@HomeActivity) - path)
            this@HomeActivity.scan()
            callPage("Front.reload()")
        }

        /** A game found in a game folder, taken off the shelf; its files stay where they are. */
        @JavascriptInterface
        fun removeGame(path: String) {
            if (path.isEmpty()) return
            setRemoved(removedPaths() + path)
            callPage("Front.reload()")
        }

        /**
         * The PC games a Furoshiki script reads, for Add game: `[{id, title, inLibrary}]`, by the
         * scripts of the PC engine consoles.
         */
        @JavascriptInterface
        fun pcGames(): String {
            val out = JSONArray()
            val scripted = runCatching { io.github.sommepo.furoshiki.reader.ReaderCatalog.games(applicationContext) }.getOrDefault(emptyList())
            for (key in Places.CORES.keys.filter { Places.isPcEngine(it) }) {
                val owned = runCatching {
                    val all = JSONArray(Places.gamesFile(this@HomeActivity, key).readText())
                    (0 until all.length()).map { all.getJSONObject(it).optString("id").uppercase() }.toSet()
                }.getOrDefault(emptySet())
                val seen = mutableSetOf<String>()
                for (game in scripted) {
                    val console = game.console.ifEmpty { GameScriptsActivity.consoleOfId(game.titleId) }
                    if (console != key || !seen.add(game.titleId.uppercase())) continue
                    out.put(JSONObject().put("id", game.titleId).put("title", game.title).put("console", key)
                        .put("inLibrary", game.titleId.uppercase() in owned))
                }
            }
            return out.toString()
        }

        /** A title added for another app, taken off the shelf (what was read of it stays). */
        @JavascriptInterface
        fun forgetTitle(id: String) {
            io.github.sommepo.furoshiki.companion.AppTitles.remove(this@HomeActivity, id)
            callPage("Front.reload()")
        }

        /** The game in play behind the page as `{path, console, game}`, or empty. */
        @JavascriptInterface
        fun playing(): String = HomeScreen.playing(this@HomeActivity)?.toString().orEmpty()

        // ---- The home screen of the device (HomeScreen, Device) ----

        /** "off", "on", or "waiting" while Android still has another home app chosen. */
        @JavascriptInterface
        fun homeScreen(): String = when {
            HomeScreen.chosen(this@HomeActivity) -> "on"
            HomeScreen.offered(this@HomeActivity) -> "waiting"
            else -> "off"
        }

        /** Offers Furoshiki as the home app, or takes the offer back; Android's own page chooses. */
        @JavascriptInterface
        fun setHomeScreen(on: Boolean) = runOnUiThread {
            HomeScreen.offer(this@HomeActivity, on)
            if (on && !HomeScreen.chosen(this@HomeActivity)) Device.open(this@HomeActivity, "home")
            callPage("Front.reload()")
        }

        @JavascriptInterface
        fun status(): String = Device.status(this@HomeActivity).put("storage", Device.storage(this@HomeActivity)).toString()

        /** The volume of games and the brightness, 0 to 100. */
        @JavascriptInterface
        fun setVolume(level: Int) = Device.setVolume(this@HomeActivity, level)

        @JavascriptInterface
        fun setBrightness(level: Int) = Device.setBrightness(this@HomeActivity, level)

        @JavascriptInterface
        fun apps(): String = AppList.of(this@HomeActivity).toString()

        /** Another app opened: on the second display where [below]. */
        @JavascriptInterface
        fun openAppOn(name: String, activity: String, below: Boolean) =
            runOnUiThread { AppList.open(this@HomeActivity, name, activity, below) }

        @JavascriptInterface
        fun pinApp(id: String, on: Boolean) = AppList.pin(this@HomeActivity, id, on)

        /** One of Android's own screens, by a name of ours (Device.open). */
        @JavascriptInterface
        fun system(what: String) = runOnUiThread { Device.open(this@HomeActivity, what) }

        /** Whether games without a script are listed too, and that changed (the folders are looked through again). */
        @JavascriptInterface
        fun allGames(): Boolean = getSharedPreferences("home", MODE_PRIVATE).getBoolean(Places.KEY_ALL_GAMES, true)

        @JavascriptInterface
        fun setAllGames(all: Boolean) {
            getSharedPreferences("home", MODE_PRIVATE).edit().putBoolean(Places.KEY_ALL_GAMES, all).apply()
            runOnUiThread { scan() }
        }

        /** A game on the launcher's home screen: tapped, it starts at once. */
        @JavascriptInterface
        fun pin(path: String, console: String, game: String, title: String) = runOnUiThread {
            val shortcuts = getSystemService(android.content.pm.ShortcutManager::class.java)
            if (shortcuts == null || !shortcuts.isRequestPinShortcutSupported) {
                callPage("say(${JSONObject.quote("Couldn't add to the Home screen: your launcher doesn't support shortcuts")})")
                return@runOnUiThread
            }
            val start = Intent(this@HomeActivity, HomeActivity::class.java).setAction(Places.ACTION_PLAY)
                .putExtra(GameActivity.EXTRA_PATH, path).putExtra(GameActivity.EXTRA_CONSOLE, console)
                .putExtra(GameActivity.EXTRA_GAME, game)
            val shortcut = android.content.pm.ShortcutInfo.Builder(this@HomeActivity, "game:$console:$game")
                .setShortLabel(title.take(24)).setLongLabel(title)
                .setIcon(android.graphics.drawable.Icon.createWithResource(this@HomeActivity, applicationInfo.icon))
                .setIntent(start).build()
            shortcuts.requestPinShortcut(shortcut, null)
        }

        // ---- What a title is: its record, the study tracker's figures, what was read of it here ----

        /** The title records by game ID (tools/titles-index.py: English names, people, box pictures), or `{}`. */
        @JavascriptInterface
        fun titles(): String = runCatching { asset("titles.json") }.getOrDefault("{}")

        /** What was read of a game on this device: its last thirty days, the newest first, and how many lines are kept. */
        @JavascriptInterface
        fun reading(game: String): String {
            val days = JSONArray()
            for ((day, c) in database.dailyHistory(game, 30)) days.put(JSONObject().put("day", day).put("chars", c.characters))
            // The last line read, for the secondary display's selected-title view: a line read while
            // the statistics were paused is not where the reading stands.
            val last = runCatching { database.lastReadLine(game)?.line?.text }.getOrNull().orEmpty()
            return JSONObject().put("days", days).put("lines", database.lineCount(game)).put("last", last).toString()
        }

        /** The Log: the lines read of a game, as the reader kept them. */
        @JavascriptInterface
        fun openLog(game: String) = startOnLower(
            // On the second display where there is one, as the settings screens: the shelf stays above.
            HomeScreen.apart(
                this@HomeActivity,
                Intent(this@HomeActivity, io.github.sommepo.furoshiki.reader.ui.ReaderBacklogActivity::class.java)
                    .putExtra(io.github.sommepo.furoshiki.reader.ui.ReaderBacklogActivity.EXTRA_GAME, game)
            )
        )


        // ---- Buttons for the keys, widescreen, the services, what a row is called ----

        // ---- Over a game: the page opened from its menu, and back to it ----

        /** What the game's menu asked to open (`{what, console, game}`), once; empty when nothing. */
        @JavascriptInterface
        fun opening(): String {
            val asked = opening ?: return ""
            opening = null
            return asked.toString()
        }

        /**
         * Back from what the game's menu opened: the game in front again, where one is in play in
         * this app (not another app's game); false when there is none, and Back goes on as usual.
         */
        @JavascriptInterface
        fun backToGame(): Boolean {
            val playing = HomeScreen.playing(this@HomeActivity) ?: return false
            if (playing.optString("console") == io.github.sommepo.furoshiki.companion.AppTitles.CONSOLE) return false
            if (!HomeScreen.gameProcess(this@HomeActivity)) return false
            runOnUiThread { gameInFront() }
            return true
        }

        // ---- Settings the page keeps for the game's process: the toolbar, RetroAchievements' hardcore
        // mode, the controller's layout, the Steam Controller's pads, box art's sources ----

        /** The toolbar over a game (LowerKeys): the second display's keys, or the drawer along the foot. */
        @JavascriptInterface
        fun toolbar(): Boolean = LowerKeys.wanted(this@HomeActivity)

        @JavascriptInterface
        fun setToolbar(on: Boolean) {
            LowerKeys.want(this@HomeActivity, on)
        }

        /** RetroAchievements' hardcore mode ("1"), handed to the core as a game starts. */
        @JavascriptInterface
        fun achievementsHardcore(): Boolean = Places.playSettings(this@HomeActivity).raw("achievements.hardcore") == "1"

        @JavascriptInterface
        fun setAchievementsHardcore(on: Boolean) {
            Places.playSettings(this@HomeActivity).set("achievements.hardcore", if (on) "1" else "")
        }

        /** The letters the controller's face buttons have: "auto", "xbox", "nintendo" or "playstation" (FaceButtons). */
        @JavascriptInterface
        fun padLayout(): String = FaceButtons.layout(this@HomeActivity)

        @JavascriptInterface
        fun setPadLayout(layout: String) = FaceButtons.setLayout(this@HomeActivity, layout)

        /** Whose button marks games show: "console", "controller", or "" while it was never chosen. */
        @JavascriptInterface
        fun padMarks(): String = ReaderSettings.fresh(this@HomeActivity).getString(PadNames.KEY_MARKS, null).orEmpty()

        @JavascriptInterface
        fun setPadMarks(marks: String) {
            if (marks != PadNames.MARKS_CONSOLE && marks != PadNames.MARKS_CONTROLLER) return
            ReaderSettings.fresh(this@HomeActivity).edit().putString(PadNames.KEY_MARKS, marks).commit()
        }

        /** The setup's example: `{system, console, own, names}`, each answer's marks and the connected controller's names by place. */
        @JavascriptInterface
        fun padMarksExample(): String {
            // The four face buttons as a row says them, and what the popup's page marks its buttons with.
            fun marked(one: PadNames.Names) = JSONObject().put("marks", JSONArray(listOf(one.south, one.east, one.west, one.north)))
                .put("keys", PadNames.popupKeys(one, true))
            val own = PadNames.connected(this@HomeActivity)
            val console = io.github.sommepo.furoshiki.reader.NativeLogic.marksExample(own.family == PadNames.PLAYSTATION)
            val names = JSONObject().put("south", own.south).put("east", own.east).put("west", own.west).put("north", own.north)
                .put("l1", own.l1).put("r1", own.r1).put("l2", own.l2).put("r2", own.r2)
            return JSONObject().put("system", if (console == "ps2") "PS2" else "3DS")
                .put("console", marked(PadNames.onConsole(own, console))).put("own", marked(own)).put("names", names).toString()
        }

        /**
         * The Steam Controller's pads as Furoshiki reads them (steam/SteamPad.Tuning): `{attached,
         * values}`, the rows shown only while one is plugged in.
         */
        @JavascriptInterface
        fun steamPads(): String = io.github.sommepo.furoshiki.steam.SteamSettings.json(this@HomeActivity).toString()

        /** Android's question about the Steam Controller again, after it was turned down. */
        @JavascriptInterface
        fun allowSteam() = runOnUiThread { steam.askAgain() }

        @JavascriptInterface
        fun setSteamPad(key: String, value: String) = io.github.sommepo.furoshiki.steam.SteamSettings.set(this@HomeActivity, key, value)

        /** Where box art is looked for (ArtSources): `{vndb, collections, screenscraper, ready, account}`, `ready` where ScreenScraper can be asked. */
        @JavascriptInterface
        fun artSources(): String {
            val now = ArtSources.load(this@HomeActivity)
            return JSONObject().put("vndb", now.vndb).put("collections", now.collections).put("screenscraper", now.screenScraper)
                .put("ready", now.screenScraperReady).put("account", now.ssUser).toString()
        }

        @JavascriptInterface
        fun setArtSource(which: String, on: Boolean) {
            val now = ArtSources.load(this@HomeActivity)
            when (which) {
                "vndb" -> now.copy(vndb = on)
                "collections" -> now.copy(collections = on)
                "screenscraper" -> now.copy(screenScraper = on)
                else -> null
            }?.save(this@HomeActivity)
        }

        /** How far the box art of the games not in the library is (MissingArt.work). */
        @JavascriptInterface
        fun missingArtWork(): String = MissingArt.work()

        /** Finds the box art of [games], which are not in the library: `[{id, console, title}]`. */
        @JavascriptInterface
        fun findMissingArt(games: String) {
            MissingArt.find(this@HomeActivity, JSONArray(games), { callPage("window.Front?.artFound?.()") }) { found, all ->
                callPage("say('Found box art for $found of $all games'); window.Front?.reload()")
            }
        }

        @JavascriptInterface
        fun stopMissingArt() = MissingArt.stop()

        /** Opens the ScreenScraper account dialog (username, password, developer ID, and developer password). */
        @JavascriptInterface
        fun askScreenScraper() = runOnUiThread { askScreenScraperAccount() }

        // ---- The box art window (front/boxart.js, BoxArt.kt) ----

        /** Every source's pictures for a game, sent to the page as each is known; returns the search's number. */
        @JavascriptInterface
        fun boxArtList(key: String, id: String, path: String, title: String, name: String): Int =
            BoxArt.list(this@HomeActivity, key, id, path, title, name,
                { search, one -> callPage("window.BoxArt && BoxArt.found($search, $one)") },
                { search, source, said -> callPage("window.BoxArt && BoxArt.state($search, ${JSONObject.quote(source)}, ${JSONObject.quote(said)})") })

        /** Keeps a picture (its address or a file taken here), the part (x, y, w, h) in fractions; the page hears `kept`. */
        @JavascriptInterface
        fun boxArtKeep(key: String, id: String, source: String, x: Double, y: Double, w: Double, h: Double) {
            Thread {
                val cover = BoxArt.keep(this@HomeActivity, key, id, source, x, y, w, h)
                callPage("window.BoxArt && BoxArt.kept(${JSONObject.quote(cover.orEmpty())})")
            }.apply { isDaemon = true }.start()
        }

        /** As boxArtKeep, the part kept as the game's spine; the page hears `kept` with `true`. */
        @JavascriptInterface
        fun boxArtKeepSpine(key: String, id: String, source: String, x: Double, y: Double, w: Double, h: Double) {
            Thread {
                val spine = BoxArt.keep(this@HomeActivity, key, id, source, x, y, w, h, spine = true)
                callPage("window.BoxArt && BoxArt.kept(${JSONObject.quote(spine.orEmpty())}, true)")
            }.apply { isDaemon = true }.start()
        }

        /** An image search for the game in the device's browser. */
        @JavascriptInterface
        fun boxArtWeb(query: String) = runOnUiThread {
            val address = "https://www.google.com/search?tbm=isch&q=" + Uri.encode(query)
            runCatching { startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(address)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) }
                .onFailure { callPage("window.BoxArt && BoxArt.said('No browser to open')") }
        }

        /** A picture file chosen with Android's picker; the page hears `picture`. */
        @JavascriptInterface
        fun boxArtFile() = runOnUiThread { pickPicture.launch("image/*") }

        /** A picture copied to the clipboard (a browser's Copy image), taken here; its path, or "". */
        @JavascriptInterface
        fun boxArtPaste(): String {
            val clip = getSystemService(android.content.ClipboardManager::class.java)?.primaryClip ?: return ""
            for (i in 0 until clip.itemCount) {
                val uri = clip.getItemAt(i).uri ?: continue
                BoxArt.take(this@HomeActivity, uri)?.let { return it }
            }
            return ""
        }

        // ---- Haptics, and every setting by its name (the page's "Search settings") ----

        /** Whether a card that lands and a step in the popup are felt (ReaderHaptics; the reader's own setting). */
        @JavascriptInterface
        fun haptics(): Boolean = ReaderSettings.fresh(this@HomeActivity).getBoolean(ReaderSettings.KEY_HAPTICS, true)

        @JavascriptInterface
        fun setHaptics(on: Boolean) {
            ReaderSettings.fresh(this@HomeActivity).edit().putBoolean(ReaderSettings.KEY_HAPTICS, on).commit()
        }

        /** *Reduce motion*: the reader's own setting too, so that the popup and the marks follow it. */
        @JavascriptInterface
        fun reducedMotion(): Boolean = ReaderSettings.fresh(this@HomeActivity).getBoolean(ReaderSettings.KEY_REDUCED_MOTION, false)

        @JavascriptInterface
        fun setReducedMotion(on: Boolean) {
            ReaderSettings.fresh(this@HomeActivity).edit().putBoolean(ReaderSettings.KEY_REDUCED_MOTION, on).commit()
        }

        /**
         * The page's theme, for the app's own screens and for a popup without a style of its own
         * (`ReaderSettings.popupTheme`). Written at once: a screen opened next is in another process.
         */
        @JavascriptInterface
        fun keepTheme(theme: String) {
            if (!theme.matches(Regex("[a-z0-9-]{1,32}"))) return
            val kept = ReaderSettings.fresh(this@HomeActivity)
            if (kept.getString(ReaderSettings.KEY_SHELF_THEME, null) == theme) return
            kept.edit().putString(ReaderSettings.KEY_SHELF_THEME, theme).commit()
        }

        /** Whether this device can tick at all: the row is for those that can. */
        @JavascriptInterface
        fun hasVibrator(): Boolean = getSystemService(android.os.Vibrator::class.java)?.hasVibrator() == true

        /** Every row of the reader's settings pages, as `[{section, page, key, title}]`, for the page's search. */
        @JavascriptInterface
        fun settingsIndex(): String {
            val list = JSONArray()
            for (found in runCatching { ReaderSettingsActivity.all(this@HomeActivity) }.getOrDefault(emptyList())) {
                list.put(
                    JSONObject().put("section", found.section.name).put("page", getString(found.section.title))
                        .put("key", found.key).put("title", found.title)
                )
            }
            return list.toString()
        }

        /** One of those rows: its page, opened at it. */
        @JavascriptInterface
        fun openSetting(section: String, key: String) {
            val found = ReaderSettingsActivity.Section.values().firstOrNull { it.name == section } ?: return
            startOnLower(HomeScreen.apart(this@HomeActivity, ReaderSettingsActivity.intent(this@HomeActivity, found, key)))
        }

        private fun wideSettings() = Wide.settings(Places.CORES.keys.associateWith { Places.coreSettings(this@HomeActivity, it) })

        /** Widescreen as one row: `{value, choices, consoles}`; no choices where no core has a wide picture. */
        @JavascriptInterface
        fun wide(): String {
            val wide = wideSettings()
            val names = wide.keys.map { key ->
                runCatching { JSONObject(Places.coreFile(this@HomeActivity, key).readText()).optString("short", key) }.getOrDefault(key)
            }
            return JSONObject().put("value", Wide.value(wide, Places.playSettings(this@HomeActivity)))
                .put("choices", JSONArray(Wide.choices(wide))).put("consoles", JSONArray(names)).toString()
        }

        @JavascriptInterface
        fun setWide(shape: String) = Wide.set(wideSettings(), Places.playSettings(this@HomeActivity), shape)

        // ---- OCR: which games have text areas set (ocr/OcrAreas); the rest is the OCR screen's ----

        /** The IDs (upper case) of the games read by OCR with an area set: their spine carries glasses. */
        @JavascriptInterface
        fun ocrSet(): String {
            val areas = io.github.sommepo.furoshiki.ocr.OcrAreas(java.io.File(filesDir, "ocr-areas.json"))
            return JSONArray(areas.games().filter { id -> areas.of(id).let { it.on && it.areas.isNotEmpty() } }).toString()
        }


        /** A published build's update (Updater.kt): `{mine, version, newer, checked}`, or "" in any other build. */
        @JavascriptInterface
        fun release(): String = Updater.row(this@HomeActivity)

        @JavascriptInterface
        fun checkRelease() = runOnUiThread { this@HomeActivity.checkRelease(asked = true) }

        /** Share log (LogReport): the report written and the share sheet opened, off the main thread. */
        @JavascriptInterface
        fun shareLog() {
            Thread({
                val shared = runCatching { LogReport.share(this@HomeActivity) }
                    .onFailure { android.util.Log.w("Furoshiki", "share log: ${it.message}") }.getOrDefault(false)
                if (!shared) callPage("say(\"Couldn't write the log\")")
            }, "ShareLog").start()
        }

        @JavascriptInterface
        fun installRelease() = runOnUiThread { this@HomeActivity.installRelease() }

        /** Returns custom UI row label overrides as `{"Page/Name": "label"}` (matching desktop `program/labels.json`). */
        @JavascriptInterface
        fun labels(): String = runCatching { labelsFile.readText() }.getOrDefault("{}")

        /** A label set; an empty one puts the row back; an empty key puts every row back. */
        @JavascriptInterface
        fun setLabel(key: String, label: String) {
            val kept = runCatching { JSONObject(labelsFile.readText()) }.getOrDefault(JSONObject())
            when {
                key.isEmpty() -> labelsFile.delete()
                label.isBlank() -> labelsFile.replaceText(kept.apply { remove(key) }.toString(1))
                else -> labelsFile.replaceText(kept.put(key, label.trim()).toString(1))
            }
        }

        @JavascriptInterface
        fun askLabel(key: String, now: String) = runOnUiThread {
            val themed = asking()
            val field = android.widget.EditText(themed).apply {
                setText(now)
                isSingleLine = true
                selectAll()
            }
            val box = android.widget.FrameLayout(themed).apply {
                val pad = (20 * resources.displayMetrics.density).toInt()
                setPadding(pad, pad / 2, pad, 0)
                addView(field)
            }
            SheetBuilder(themed)
                .setTitle(key.substringAfter('/'))
                .setMessage("Custom label. Leave empty to restore the default.")
                .setView(box)
                .setPositiveButton(android.R.string.ok) { _, _ ->
                    setLabel(key, field.text.toString())
                    callPage("Front.reload()")
                }
                .setNegativeButton(android.R.string.cancel, null)
                .show()
        }

        @JavascriptInterface
        fun copyLabels() = runOnUiThread {
            getSystemService(android.content.ClipboardManager::class.java)
                .setPrimaryClip(android.content.ClipData.newPlainText("Furoshiki labels", labels()))
        }

        /**
         * The setup's steps for this device, in order (front.js, runSetup): the game folders
         * always; dictionaries and Anki unless the build sets them up itself or the older
         * "Getting started" screen already asked (its flag is only read now: the page keeps
         * which steps are done, so the list stays the same through a setup); GameNative's folder where its app is installed.
         */
        @JavascriptInterface
        fun setupSteps(): String {
            val asked = getSharedPreferences("home", MODE_PRIVATE).getBoolean(KEY_OFFERED, false) || setUpByItself()
            // Both upgrades and new profiles use the same skippable step. Older builds
            // recorded their separate upgrade prompt in preferences.
            val needCores = !setUpByItself() &&
                !getSharedPreferences("home", MODE_PRIVATE).getBoolean(KEY_CORES_MIGRATION_OFFERED, false)
            return JSONArray(
                listOfNotNull(
                    "folders",
                    "cores".takeIf { needCores },
                    "dictionaries".takeIf { !asked },
                    "anki".takeIf { !asked },
                    "marks".takeIf { hasController() },
                    "gamenative".takeIf { hasGameNative() },
                )
            ).toString()
        }

        @JavascriptInterface
        fun coresOffer(): String {
            runOnUiThread { prefetchCoreIndexIfNeeded() }
            return coresOfferJson().toString()
        }

        @JavascriptInterface
        fun installCores(idsCsv: String) {
            val ids = ArrayList(idsCsv.split(',').map { it.trim() }.filter { it.isNotEmpty() })
            if (ids.isEmpty()) {
                open("cores")
                return
            }
            scriptsOpened = true
            scriptsBefore = scriptsStamp()
            startOnLower(
                HomeScreen.apart(
                    this@HomeActivity,
                    Intent(this@HomeActivity, CoresActivity::class.java)
                        .putStringArrayListExtra(CoresActivity.EXTRA_AUTO_INSTALL, ids)
                        .putExtra(CoresActivity.EXTRA_RETURN_ON_INSTALL, true)
                )
            )
        }

        @JavascriptInterface
        fun hasGameNative(): Boolean = this@HomeActivity.hasGameNative()

        /** Whether a controller is there (the device's own or one plugged in): the page shows its button hints then. */
        @JavascriptInterface
        fun hasController(): Boolean = android.view.InputDevice.getDeviceIds().any { id ->
            val device = android.view.InputDevice.getDevice(id) ?: return@any false
            !device.isVirtual && device.sources and android.view.InputDevice.SOURCE_GAMEPAD == android.view.InputDevice.SOURCE_GAMEPAD
        }

        /** This build's version: the release it is (a published build), else the app's own. */
        @JavascriptInterface
        fun version(): String = Updater.mine.ifEmpty { BuildConfig.VERSION_NAME }

        /** RetroAchievements' user where one is logged in, else empty. */
        @JavascriptInterface
        fun achievementsUser(): String = Places.playSettings(this@HomeActivity).raw("achievements.user")

        /** Asks for the login and keeps the token it gives (the password is sent once and not kept); or logs out. */
        @JavascriptInterface
        fun achievementsLogin() = runOnUiThread { askAchievements() }


        /** The consoles whose cores have said what they understand, in the order they are played. */
        @JavascriptInterface
        fun consoles(): String {
            val list = JSONArray()
            for (key in Places.CORES.keys) {
                val file = Places.coreFile(this@HomeActivity, key)
                if (!file.isFile) continue
                val about = JSONObject(file.readText())
                list.put(
                    JSONObject().put("key", key).put("short", about.optString("short", key))
                        .put("system", about.optString("system"))
                )
            }
            return list.toString()
        }

        /**
         * A layer of the settings: a console's what its core understands, all consoles' what
         * they have in common, each once.
         */
        @JavascriptInterface
        fun layer(console: String, game: String): String {
            val settings = if (console.isNotEmpty()) {
                Places.coreSettings(this@HomeActivity, console)
            } else {
                Places.CORES.keys.flatMap { Places.coreSettings(this@HomeActivity, it) }
                    .filter { it.common }.distinctBy { it.key }
            }
            val shown = settings.filter { it.onPage } +
                if (console.isNotEmpty()) Places.ankiSettings(this@HomeActivity) else emptyList()
            return Places.playSettings(this@HomeActivity).page(shown, console, game).toString()
        }

        /** The deck or the extra tags of a console's or a game's cards, chosen or typed. */
        @JavascriptInterface
        fun askAnki(key: String, console: String, game: String, title: String) = runOnUiThread {
            if (key == PlaySetting.ANKI_DECK) askAnkiDeck(console, game, title) else askAnkiTags(console, game)
        }

        /** Sets a setting in a layer; an empty value takes it out. */
        @JavascriptInterface
        fun setSetting(key: String, value: String, console: String, game: String): Boolean =
            Places.playSettings(this@HomeActivity).set(key, value, console, game)

        /** The Game scripts screen with one console's published list. */
        @JavascriptInterface
        fun openScripts(console: String) {
            scriptsOpened = true
            scriptsBefore = scriptsStamp()
            // On the second display as the other settings screens. ScriptsActivity only passes
            // on to GameScriptsActivity, so the task is watched under both names.
            startOnLower(
                HomeScreen.apart(this@HomeActivity, Intent(this@HomeActivity, ScriptsActivity::class.java).putExtra(ScriptsActivity.EXTRA_CONSOLE, console)),
                setOf(ScriptsActivity::class.java.name, GameScriptsActivity::class.java.name),
            )
        }

        // ---- The controller mapping screen (map.js; the model is ButtonMap, in the reader's settings) ----

        /** The controller's keys handed to the page as they come, or as the page's names again. */
        /** "nintendo" where the device's own buttons carry Nintendo letters at Android's places (FaceButtons), else "". */
        @JavascriptInterface
        fun faceLetters(): String = FaceButtons.letters(this@HomeActivity)

        @JavascriptInterface
        fun listenRaw(on: Boolean) {
            rawKeys = on
            triggerDown.fill(false)
            hatDown.fill(false)
            stickDown = emptySet()
        }

        /** What each of [ids] (a JSON list of action ids) is on in [console]'s layer ("" for all consoles). */
        @JavascriptInterface
        fun buttonMap(console: String, ids: String): String {
            GameActivity.migratePadMap(this@HomeActivity)
            // What "Shortcut buttons" had is this screen's now (one place for a shortcut).
            ActionKeys.migrate(this@HomeActivity)
            FaceButtons.forgetHandSwap(this@HomeActivity)
            val values = ReaderSettings.fresh(this@HomeActivity).all
            val layer = console.ifEmpty { null }
            // The game's own buttons: the controller's button (an input's id) that presses each.
            val pad = JSONObject()
            for (button in ButtonMap.PAD_BUTTONS) {
                val binding = ButtonMap.padBinding(values, button, layer)
                pad.put(button, JSONObject().put("source", binding.source).put("own", binding.own).put("changed", binding.changed))
            }
            val actions = JSONObject()
            val list = JSONArray(ids)
            for (i in 0 until list.length()) {
                val id = list.getString(i)
                val binding = ButtonMap.binding(values, id, layer)
                val combo = ButtonMap.combo(values, id, layer)
                actions.put(
                    id,
                    JSONObject().put("button", binding.button).put("own", binding.own)
                        .put("combo", combo.combo ?: "").put("comboOwn", combo.own),
                )
            }
            return JSONObject().put("actions", actions).put("pad", pad).put("own", layer != null && ButtonMap.hasOwn(values, console)).toString()
        }

        /** Puts an action on a button; false for a button it cannot be on (the pointer's). */
        @JavascriptInterface
        fun assignButton(action: String, button: Int, console: String): Boolean =
            ButtonMap.assign(ReaderSettings.fresh(this@HomeActivity), action, button, console.ifEmpty { null })

        /** Clear: the action off its button and its combo. */
        @JavascriptInterface
        fun clearButton(action: String, console: String) {
            val preferences = ReaderSettings.fresh(this@HomeActivity)
            ButtonMap.clear(preferences, action, console.ifEmpty { null })
            ButtonMap.setCombo(preferences, action, null, console.ifEmpty { null })
        }

        /**
         * The action on the next of the preset combos (none after the last), beside its button.
         * Says `{"combo": "select+l1" or "", "was": the action that had that combo, or ""}`.
         */
        @JavascriptInterface
        fun nextCombo(action: String, console: String): String {
            val preferences = ReaderSettings.fresh(this@HomeActivity)
            val layer = console.ifEmpty { null }
            val values = ButtonMap.read(preferences)
            val next = ButtonMap.nextCombo(ButtonMap.combo(values, action, layer).combo)
            val codes = next?.let { ButtonMap.comboCodes(it) }
            val was = ButtonMap.chords(values, layer).firstOrNull { codes != null && it.a == codes.first && it.b == codes.second }
                ?.action?.takeIf { it != action } ?: ""
            ButtonMap.setCombo(values, action, next, layer)
            ButtonMap.write(preferences, values)
            return JSONObject().put("combo", next ?: "").put("was", was).toString()
        }

        /**
         * The action put on [combo] ("select+l1"; empty: off every combo), beside its button.
         * Says `{"combo": combo or "", "was": the action that had that combo, or ""}`.
         */
        @JavascriptInterface
        fun setCombo(action: String, combo: String, console: String): String {
            val preferences = ReaderSettings.fresh(this@HomeActivity)
            val layer = console.ifEmpty { null }
            val values = ButtonMap.read(preferences)
            val next = combo.ifEmpty { null }
            val codes = next?.let { ButtonMap.comboCodes(it) }
            if (next != null && codes == null) return JSONObject().put("combo", "").put("was", "").toString()
            val was = ButtonMap.chords(values, layer).firstOrNull { codes != null && it.a == codes.first && it.b == codes.second }
                ?.action?.takeIf { it != action } ?: ""
            ButtonMap.setCombo(values, action, next, layer)
            ButtonMap.write(preferences, values)
            return JSONObject().put("combo", next ?: "").put("was", was).toString()
        }

        /** The console's [button] pressed by the controller's key [code]; what was on it takes the other's. */
        @JavascriptInterface
        fun assignPad(button: String, code: Int, console: String): Boolean {
            val input = ButtonMap.padInput(code) ?: return false
            return ButtonMap.assignPad(ReaderSettings.fresh(this@HomeActivity), button, input, console.ifEmpty { null })
        }

        /** The input wizard's answers ({console button: key code}), written at once. */
        @JavascriptInterface
        fun setPads(json: String, console: String) {
            val asked = org.json.JSONObject(json)
            val given = asked.keys().asSequence().mapNotNull { button ->
                ButtonMap.padInput(asked.optInt(button, -1))?.let { button to it }
            }.toMap()
            ButtonMap.setPads(ReaderSettings.fresh(this@HomeActivity), given, console.ifEmpty { null })
        }

        @JavascriptInterface
        fun clearPad(button: String, console: String) =
            ButtonMap.clearPad(ReaderSettings.fresh(this@HomeActivity), button, console.ifEmpty { null })

        @JavascriptInterface
        fun sameAsAll(console: String) {
            if (console.isNotEmpty()) ButtonMap.sameAsAll(ReaderSettings.fresh(this@HomeActivity), console)
        }

        /** The recommended dictionaries that are not installed, and which of them are chosen at first. */
        @JavascriptInterface
        fun recommended(): String {
            val titles = runCatching {
                io.github.sommepo.furoshiki.reader.dict.DictionaryStore.get(applicationContext).database.dictionaries().map { it.title }
            }.getOrDefault(emptyList())
            val missing = RecommendedDictionaries.missing(titles)
            val chosen = RecommendedDictionaries.chosenAtFirst(missing, titles)
            return JSONArray(missing.map { entry ->
                JSONObject().put("file", entry.file).put("name", entry.name).put("mb", RecommendedDictionaries.megabytes(listOf(entry)))
                    .put("kind", getString(when (entry.kind) {
                        RecommendedDictionaries.KANJI -> R.string.reader_dict_recommended_kanji
                        RecommendedDictionaries.FREQUENCY -> R.string.reader_dict_recommended_frequency
                        else -> R.string.reader_dict_recommended_words
                    })).put("on", entry in chosen)
            }).toString()
        }

        /** Other words that find a setting, by the name of its row in small letters. */
        @JavascriptInterface
        fun searchWords(): String = SearchWords.json(this@HomeActivity)

        @JavascriptInterface
        fun open(screen: String) {
            // A core's own page, from its options: "core:ps2", by its console.
            if (screen.startsWith("core:")) {
                scriptsOpened = true
                scriptsBefore = scriptsStamp()
                startOnLower(
                    HomeScreen.apart(
                        this@HomeActivity,
                        Intent(this@HomeActivity, CoresActivity::class.java).putExtra(CoresActivity.EXTRA_CONSOLE, screen.substringAfter(':'))
                    )
                )
                return
            }
            // One page of the reader's settings: "settings:POPUP", by its section's name.
            if (screen.startsWith("settings:")) {
                val section = ReaderSettingsActivity.Section.values().firstOrNull { it.name == screen.substringAfter(':') } ?: return
                // The popup's settings on the second display: the popup as they make it, on the first.
                if (section == ReaderSettingsActivity.Section.POPUP && secondDisplay() != null) runOnUiThread {
                    runCatching {
                        startActivity(
                            Intent(this@HomeActivity, PopupPreviewActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
                            android.app.ActivityOptions.makeBasic().setLaunchDisplayId(display?.displayId ?: 0).toBundle()
                        )
                    }
                }
                startOnLower(HomeScreen.apart(this@HomeActivity, ReaderSettingsActivity.intent(this@HomeActivity, section)))
                return
            }
            // "Search settings": the reader's settings with the search asked at once.
            if (screen == "find") {
                startOnLower(HomeScreen.apart(this@HomeActivity, ReaderSettingsActivity.findIntent(this@HomeActivity)))
                return
            }
            // The setup's recommended dictionaries, the chosen ones by their files
            // ("dictionaries:recommended:a.zip,b.zip"): the dictionaries screen, their download started.
            if (screen.startsWith("dictionaries:recommended:")) {
                val files = screen.substringAfterLast(':').split(',').filter { it.isNotEmpty() }.toTypedArray()
                startOnLower(
                    HomeScreen.apart(
                        this@HomeActivity,
                        Intent(this@HomeActivity, DictionaryManagerActivity::class.java).putExtra(DictionaryManagerActivity.EXTRA_RECOMMENDED, files)
                    )
                )
                return
            }
            val activity = when (screen) {
                "settings" -> ReaderSettingsActivity::class.java
                "dictionaries" -> DictionaryManagerActivity::class.java
                "anki" -> AnkiSetupActivity::class.java
                "scripts" -> {
                    scriptsOpened = true
                    scriptsBefore = scriptsStamp()
                    GameScriptsActivity::class.java
                }
                "statistics" -> ReaderStatsActivity::class.java
                "saves" -> SavesActivity::class.java
                "ocr" -> io.github.sommepo.furoshiki.ocr.OcrActivity::class.java
                "licences" -> LicencesActivity::class.java
                "cores" -> {
                    // Back from it, the games are looked for again where a core came, went or changed.
                    scriptsOpened = true
                    scriptsBefore = scriptsStamp()
                    CoresActivity::class.java
                }
                else -> return
            }
            // Saves lays itself out over both screens (its list here, the game in hand on the
            // second display), so it opens on this display like a page of one screen.
            if (screen == "saves") {
                runOnUiThread { startActivity(HomeScreen.apart(this@HomeActivity, Intent(this@HomeActivity, activity)).putExtra(ReaderScreen.EXTRA_FROM_PAGE, secondDisplay() == null)) }
                return
            }
            startOnLower(HomeScreen.apart(this@HomeActivity, Intent(this@HomeActivity, activity)))
        }

        /**
         * Launches a settings screen on the secondary display when available so the primary display
         * keeps showing the shelf (or a live preview); launches normally on single-display devices.
         */
        private fun startOnLower(intent: Intent, names: Set<String> = setOfNotNull(intent.component?.className)) =
            runOnUiThread { startOnLowerNow(intent, names) }

        private fun startOnLowerNow(intent: Intent, names: Set<String>) {
            val lower = LowerActivity.live?.display?.displayId ?: this@HomeActivity.lower?.display?.displayId
                ?: secondDisplay()?.displayId
            if (lower == null || lower == display?.displayId) {
                startActivity(intent.putExtra(ReaderScreen.EXTRA_FROM_PAGE, true))
                return
            }
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_MULTIPLE_TASK)
            // The second display's own page is a window over every activity there: it steps
            // aside while the page of settings is open, and comes back when that page is left.
            val target = names
            onLower = target
            this@HomeActivity.lower?.putAside()
            // The page of settings may run in another of the app's processes: its task is
            // watched (the app's own tasks), and once it is gone the shelf comes back.
            val tasks = getSystemService(android.app.ActivityManager::class.java)
            val main = android.os.Handler(android.os.Looper.getMainLooper())
            var seen = false
            var waited = 0
            val watch = object : Runnable {
                override fun run() {
                    if (isDestroyed || isFinishing) return
                    waited++
                    val open = runCatching {
                        tasks.appTasks.any { it.taskInfo.baseActivity?.className in names || it.taskInfo.topActivity?.className in names }
                    }.getOrDefault(false)
                    if (open) seen = true
                    if (open || (!seen && waited < 20)) {
                        main.postDelayed(this, 500)
                        return
                    }
                    // Back to the shelf: its second display's page again (made anew if the shelf
                    // let it go meanwhile), and the shelf in front, so the controller works it.
                    if (onLower == target) onLower = null
                    // The shelf was not paused while that screen was on the second display, so
                    // it is not resumed either: the cores that screen installed or removed are
                    // read here, before the page asks for them.
                    if (scriptsOpened) Places.refreshCores(this@HomeActivity)
                    // The page reads again what that screen may have changed (and its setup goes on).
                    callPage("if (window.Front) Front.reload()")
                    backFromScripts()
                    if (this@HomeActivity.lower == null) showLower() else bringLower()
                    // As the home screen, the second display's page gives the keys back by itself.
                    if (!isHome) runCatching { tasks.moveTaskToFront(taskId, 0) }
                }
            }
            main.postDelayed(watch, 500)
            runCatching { startActivity(intent, android.app.ActivityOptions.makeBasic().setLaunchDisplayId(lower).toBundle()) }
                .onFailure { onLower = null; bringLower(); startActivity(intent) }
        }
    }
}
