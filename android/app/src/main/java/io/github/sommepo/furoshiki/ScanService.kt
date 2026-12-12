// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.Service
import android.content.Intent
import android.os.IBinder
import android.os.Process
import android.util.Log
import io.github.sommepo.furoshiki.reader.Console
import io.github.sommepo.furoshiki.reader.ReaderCatalog
import io.github.sommepo.furoshiki.reader.ReaderNative
import io.github.sommepo.furoshiki.reader.ScriptStore
import java.io.File
import org.json.JSONArray
import org.json.JSONObject

/**
 * Scans game folders for a single console in a dedicated process where its core can be loaded,
 * writing discovered entries to [Places.gamesFile]. [HomeActivity] invokes this service one
 * console at a time; game identification is delegated to the core (`identify`).
 */
class ScanService : Service() {
    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val key = intent?.getStringExtra(EXTRA_CONSOLE).orEmpty()
        // Each scan process loads at most one core because cores cannot be unloaded. If a scan for
        // a different console arrives after this process loaded a core, reject it with EXTRA_AGAIN
        // so HomeActivity retries in a fresh process instead of misidentifying files with the wrong
        // core. A process that loaded none (every file read by the shared reader) takes the next.
        synchronized(ScanService) {
            if (claimed != null || busy) {
                if (claimed != key || busy) {
                    Log.w("Furoshiki", "$key: this look's process has ${claimed ?: "a look"} going, the look is asked again")
                    sendBroadcast(Intent(Places.SCANNED).setPackage(packageName).putExtra(EXTRA_CONSOLE, key).putExtra(EXTRA_AGAIN, true))
                }
                return START_NOT_STICKY
            }
            busy = true
        }
        Thread({
            val loaded = try {
                scan(key)
            } catch (e: Throwable) {
                Log.e("Furoshiki", "Looking through the games failed", e)
                true
            }
            synchronized(ScanService) { busy = false }
            sendBroadcast(Intent(Places.SCANNED).setPackage(packageName).putExtra(EXTRA_CONSOLE, key).putExtra(EXTRA_STAYS, !loaded && claimed == null))
            stopSelf()
            if (loaded || claimed != null) {
                // A core stays loaded for good, and the next console's is another process's. A
                // broadcast from a process that has just gone is dropped: it is left time to go out.
                Thread.sleep(BROADCAST_MS)
                Process.killProcess(Process.myPid())
            }
        }, "GameScan").start()
        return START_NOT_STICKY
    }

    /** The published scripts of [ids] that the device has not got, fetched and installed; quiet without a network. */
    private fun installScripts(ids: Set<String>) {
        val index = ScriptStore.DEFAULT_INDEX_URL
        val missing = ids - ReaderCatalog.games(this).map { it.titleId }.toSet()
        if (index.isEmpty() || missing.isEmpty()) return
        runCatching {
            val folder = ScriptStore.Folder(File(getExternalFilesDir(null), ReaderNative.PROFILE_USER_DIR))
            val list = ScriptStore.fetcher(index)
            // The console's engine scripts first: a game with no script of its own is read by its engine's.
            for (name in ScriptStore.installEngines(list, index, folder, ReaderNative::bundledScript)) {
                Log.i("Furoshiki", "Engine script installed: $name")
            }
            for (entry in ScriptStore.parseIndex(list)) {
                if (entry.id !in missing || entry.api > ScriptStore.API) continue
                runCatching {
                    val files = (listOf(entry.script) + entry.data).associate { it.file to ScriptStore.fetcher(ScriptStore.urlOf(it.file, index)) }.toMutableMap()
                    entry.names?.let { names ->
                        runCatching { ScriptStore.fetcher(ScriptStore.urlOf(names.file, index)) }.getOrNull()?.let { files[names.file] = it }
                    }
                    folder.install(entry, files)
                    Log.i("Furoshiki", "Script installed for ${entry.id}")
                }.onFailure { Log.w("Furoshiki", "No script for ${entry.id}: ${it.message}") }
            }
        }.onFailure { Log.w("Furoshiki", "The script list could not be read: ${it.message}") }
    }

    /**
     * Looks through the game folders for [key]'s games. Each file is read by the shared reader
     * first ([GameNative.readId]); the console's core is loaded and asked only for the files it
     * cannot read, and for its description when the one kept from an earlier look is not that
     * of the core installed now. Returns whether the core was loaded.
     */
    private fun scan(key: String): Boolean {
        val file = Places.CORES[key] ?: return false
        ReaderNative.appContext = applicationContext
        Console.use(key)
        val core = Places.corePath(this, file)
        val coreFile = File(core)
        if (!coreFile.isFile) return false
        GameNative.ensureLoaded()
        val stamp = "${coreFile.length()}:${coreFile.lastModified()}"
        var opened = false
        val open: () -> Boolean = {
            if (!opened) {
                synchronized(ScanService) {
                    if (claimed == null) claimed = key
                }
                CoreAssets.forConsole(this, key)
                val error = GameNative.open(
                    core, Places.console(this, key, "data"), Places.console(this, key, "saves"),
                    Places.console(this, key, "states"), Places.system(this, key)
                )
                if (error != null) Log.e("Furoshiki", "$key: $error")
                opened = error == null
                if (!opened) throw IllegalStateException("$key: $error")
            }
            true
        }
        // The core's description (its types, the console's names): kept from the last look while
        // the core's file is the same, else the core's own.
        val kept = runCatching { JSONObject(Places.coreFile(this, key).readText()) }.getOrNull()
        val info = if (kept != null && kept.optString(CORE_STAMP) == stamp && kept.has("types")) kept else {
            open()
            val about = GameNative.info() ?: return opened
            JSONObject(about).put(CORE_STAMP, stamp).also { Places.coreFile(this, key).writeText(it.toString()) }
        }
        val typesList = info.getJSONArray("types")
        val types = List(typesList.length()) { typesList.getString(it) }.toSet()
        val found = JSONArray()
        val seen = HashSet<String>()
        val all = getSharedPreferences("home", MODE_PRIVATE).getBoolean(Places.KEY_ALL_GAMES, true)
        // Identify all matching files first, then auto-download any missing published scripts so
        // builds that do not bundle scripts recognize supported games on the first scan.
        val saidOf = HashMap<String, Array<String>?>()
        var read = 0
        var asked = 0
        for (folder in Places.gameFolders(this)) {
            folder.walkTopDown().maxDepth(4)
                .filter { it.isFile && it.extension.lowercase() in types && it.path !in saidOf }
                .forEach { game ->
                    val shared = runCatching { GameNative.readId(game.path) }.getOrDefault(arrayOf("unknown"))
                    saidOf[game.path] = when (shared[0]) {
                        "found" -> { read++; if (shared[1] == key) arrayOf(shared[2], shared[3]) else null }
                        "none" -> { read++; null }
                        else -> { asked++; if (runCatching { open() }.getOrDefault(false)) GameNative.identify(game.path) else null }
                    }
                }
        }
        Log.i("Furoshiki", "$key: ${read + asked} files, $read read without the core, $asked asked of it")
        installScripts(saidOf.values.mapNotNull { it?.getOrNull(0) }.toSet())
        val titles = ReaderCatalog.games(this).associate { it.titleId to it.title }
        for (folder in Places.gameFolders(this)) {
            folder.walkTopDown().maxDepth(4)
                .filter { it.isFile && it.extension.lowercase() in types && seen.add(it.path) }
                // A disc image and its cue sheet are one game: the sheet is what is played.
                .filter {
                    "cue" !in types || it.extension.lowercase() != "bin" ||
                        !File(it.parentFile, it.nameWithoutExtension + ".cue").isFile
                }
                .forEach { game ->
                    val said = saidOf[game.path] ?: return@forEach
                    // Games with a script, under its title; with "all games" (the Settings page's
                    // row) the others too, under what the core says they are called.
                    val scripted = titles[said[0]]
                    // A name from the file or the disc is tidied (its dump's tags, "_ " for ": "); a script's is its own.
                    val title = scripted ?: io.github.sommepo.furoshiki.reader.TitleText.clean(
                        said.getOrNull(1)?.takeIf { all && it.isNotBlank() } ?: (if (all) game.nameWithoutExtension else return@forEach)
                    )
                    // Two discs of one game have one ID and one script: the file tells them apart.
                    val disc = DISC.find(game.name)?.takeUnless { "ディスク" in title }
                        ?.let { " (Disc ${it.groupValues[1]})" }.orEmpty()
                    val entry = JSONObject().put("id", said[0]).put("title", title + disc).put("path", game.path)
                        .put("script", scripted != null)
                        .put("console", key)
                        .put("system", Places.ENGINES[key] ?: info.getString("system"))
                        .put("short", Places.ENGINES[key] ?: info.getString("short"))
                    Covers.of(this, key, said[0], game)?.let { entry.put("cover", it.path) }
                    Covers.spineOf(this, key, said[0])?.let { entry.put("spine", it.path) }
                    // Where no spine is found, one drawn in its console's look (Spines): the page
                    // takes a built-in or found one before it.
                    if (!entry.has("spine")) Spines.drawn(this, key, said[0], title)?.let { entry.put("drawn", it.path) }
                    found.put(entry)
                }
        }
        // Preserve the previous list when a scan finds zero games only if a previously used volume
        // is not mounted yet or game folders are unreadable (e.g. right after boot). If all folders
        // are readable and truly empty for this core, overwrite the list.
        val games = oneEntryAGame(found, records(this))
        val keptList = games.length() == 0 && (onMissingVolume(key) || !foldersReady())
        if (keptList) {
            Log.w("Furoshiki", "$key: no game found while its games could not be looked at, its last list kept")
        } else {
            save(key, games)
        }
        // The list stands; what art it lacks comes after, as the network may be slow or absent.
        sendBroadcast(Intent(Places.SCANNED).setPackage(packageName).putExtra(EXTRA_LISTED, true))
        var fetched = false
        val sources = ArtSources.load(this)
        val looking = sources.vndb || sources.screenScraperReady
        val built = runCatching { JSONObject(assets.open("front/titles.json").bufferedReader().use { it.readText() }) }.getOrDefault(JSONObject())
        for (i in 0 until games.length()) {
            val game = games.getJSONObject(i)
            val id = game.getString("id")
            // A spine too, where none is built in or found, once a week at most: VNDB and
            // ScreenScraper have spines, the other sources none.
            val tried = File(Places.console(this, key, "spines"), ".tried-${Covers.safeId(id)}")
            val wantSpine = looking && !game.has("spine") && built.optJSONObject(id)?.optString("spine").isNullOrEmpty() &&
                System.currentTimeMillis() - tried.lastModified() > WEEK_MS
            if (game.has("cover") && !wantSpine) continue
            if (wantSpine) {
                tried.parentFile?.mkdirs()
                tried.writeText("")
            }
            val cleanTitle = Discs.withoutDisc(game.optString("title"))
            Covers.fetch(this, key, id, File(game.getString("path")), cleanTitle, wantCover = !game.has("cover"), wantSpine = wantSpine)?.let {
                game.put("cover", it.path)
                fetched = true
            }
            Covers.spineOf(this, key, id)?.let {
                if (!game.has("spine")) fetched = true
                game.put("spine", it.path)
            }
        }
        if (fetched && !keptList) save(key, games)
        return opened
    }

    /** Returns true if every configured game folder exists and is currently readable. */
    private fun foldersReady(): Boolean = Places.gameFolders(this).all { it.isDirectory && it.listFiles() != null }

    /**
     * Returns true if any game in the previous scan list lives on a removable storage volume that
     * is not mounted or readable yet (common immediately after device boot).
     */
    private fun onMissingVolume(key: String): Boolean = runCatching {
        val last = JSONArray(Places.gamesFile(this, key).readText())
        (0 until last.length()).any { at -> volumeMissing(last.getJSONObject(at).optString("path")) }
    }.getOrDefault(false)

    /** A path on a storage volume (/storage/<id>/…) that is not there or not readable yet. */
    private fun volumeMissing(path: String): Boolean {
        val parts = path.split('/')
        if (parts.size < 4 || parts[1] != "storage" || parts[2] == "emulated" || parts[2] == "self") return false
        val volume = File("/storage/${parts[2]}")
        return !volume.isDirectory || volume.listFiles() == null
    }

    private fun save(key: String, found: JSONArray) {
        val out = Places.gamesFile(this, key)
        val partial = File(out.path + ".new")
        partial.writeText(found.toString())
        if (!partial.renameTo(out)) partial.delete()
    }

    companion object {
        const val EXTRA_CONSOLE = "console"
        private const val WEEK_MS = 7L * 24 * 60 * 60 * 1000

        /** On [Places.SCANNED]: the page may show the list, and the look at this console goes on. */
        const val EXTRA_LISTED = "listed"

        /** On [Places.SCANNED]: this console was not looked at (its process had another's core): again, later. */
        const val EXTRA_AGAIN = "again"

        /** On [Places.SCANNED]: the process loaded no core and stays, so the next console may follow at once. */
        const val EXTRA_STAYS = "stays"

        /** The console whose core this process loaded, the only one it may look at from then on. */
        @Volatile
        private var claimed: String? = null

        /** A look is going in this process. */
        @Volatile
        private var busy = false

        /** In core-<key>.json: the core file's size and time when its description was written. */
        private const val CORE_STAMP = "core_stamp"
        private const val BROADCAST_MS = 300L

        /** Long enough after its last broadcast for a scan's process to have gone. */
        const val GONE_MS = 1000L
        private val DISC = Regex("\\(Disc (\\d+)\\)")

        /**
         * Collapses multi-disc games into a single entry using the first disc's metadata, stripped
         * title, disc count (`discs`), and ordered file list (`paths`) for [GameActivity].
         * Similarly named discs are merged only when their game IDs share the same title record in
         * [records] (`titles.json`), keeping separate-title multi-disc compilations distinct.
         */
        fun oneEntryAGame(found: JSONArray, records: Map<String, String> = emptyMap()): JSONArray {
            val groups = LinkedHashMap<String, MutableList<JSONObject>>()
            for (i in 0 until found.length()) {
                val entry = found.getJSONObject(i)
                val path = entry.optString("path")
                val id = entry.optString("id")
                val key = if (Discs.number(File(path).name) != null) Discs.groupKey(path) + "\u0000" + (records[id] ?: id) else "one:$path"
                groups.getOrPut(key) { ArrayList() }.add(entry)
            }
            val out = JSONArray()
            for (entries in groups.values) {
                if (entries.size == 1) {
                    out.put(entries[0])
                    continue
                }
                val ordered = entries.sortedBy { Discs.number(File(it.optString("path")).name) ?: Int.MAX_VALUE }
                val first = ordered[0]
                if (!first.has("cover")) ordered.firstNotNullOfOrNull { it.optString("cover").takeIf(String::isNotEmpty) }?.let { first.put("cover", it) }
                if (!first.has("spine")) ordered.firstNotNullOfOrNull { it.optString("spine").takeIf(String::isNotEmpty) }?.let { first.put("spine", it) }
                if (!first.has("spine") && !first.has("drawn")) ordered.firstNotNullOfOrNull { it.optString("drawn").takeIf(String::isNotEmpty) }?.let { first.put("drawn", it) }
                first.put("title", Discs.withoutDisc(first.optString("title")))
                first.put("discs", entries.size)
                first.put("paths", JSONArray(ordered.map { it.optString("path") }))
                out.put(first)
            }
            return out
        }

        @Volatile
        private var cachedRecords: Map<String, String>? = null

        /** Each game ID's title record (the app's titles.json, tools/titles-index.py), or none. */
        fun records(context: android.content.Context): Map<String, String> = cachedRecords ?: runCatching {
            val all = JSONObject(context.assets.open("front/titles.json").bufferedReader().use { it.readText() })
            all.keys().asSequence().associateWith { all.getJSONObject(it).optString("key", it) }
        }.getOrDefault(emptyMap()).also { if (it.isNotEmpty()) cachedRecords = it }

        /**
         * The discs of the game listed at [path] in [listed] (a console's list), in order: its
         * `paths`, or only [path] for a game on one disc and for a disc that is a game of its own.
         */
        fun discsOf(listed: JSONArray, path: String): List<String> {
            for (i in 0 until listed.length()) {
                val entry = listed.optJSONObject(i) ?: continue
                val paths = entry.optJSONArray("paths") ?: continue
                val all = List(paths.length()) { paths.getString(it) }
                if (path in all) return all
            }
            return listOf(path)
        }
    }
}
