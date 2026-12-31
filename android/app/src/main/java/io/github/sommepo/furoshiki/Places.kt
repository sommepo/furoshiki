// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.os.Environment
import io.github.sommepo.furoshiki.reader.replaceText
import io.github.sommepo.furoshiki.reader.mining.Miner
import java.io.File
import io.github.sommepo.furoshiki.reader.NativeLogic
import org.json.JSONArray
import org.json.JSONObject

/** Where the app keeps things, as the desktop program's `program/consoles/<key>` has them. */
object Places {
    /** In the "home" preferences: games without a script are listed too (they play, unread). */
    const val KEY_ALL_GAMES = "all_games"

    /** A pinned shortcut's intent: the game to start at once. */
    const val ACTION_PLAY = "io.github.sommepo.furoshiki.PLAY"

    const val SYSTEM_PSP = "ppsspp"
    private const val SD_ID = "00000000000000000000000000000000"

    /** Consoles that require BIOS or key files and their subfolder names under `Games/BIOS`. */
    val BIOS_FOLDERS = mapOf(
        "ps1" to "PS1", "ps2" to "PS2", "psvita" to "Vita",
    )
    const val SCANNED = "io.github.sommepo.furoshiki.SCANNED"

    /**
     * What each console is called: on a tab or in a short place first ("PS Vita", never the key
     * "PSVITA"), then in a sentence ("Nintendo 3DS"). The page has the same in front.js (LOOKS).
     */
    val NAMES = mapOf(
        "psp" to ("PSP" to "PSP"), "dc" to ("Dreamcast" to "Dreamcast"), "3ds" to ("3DS" to "Nintendo 3DS"),
        "nds" to ("DS" to "Nintendo DS"), "ps1" to ("PS1" to "PlayStation"), "ps2" to ("PS2" to "PlayStation 2"),
        "psvita" to ("PS Vita" to "PS Vita"),
        "system4" to ("System 4" to "System 4"),
        "bgi" to ("BGI" to "BGI"),
        "lucifen" to ("Lucifen" to "Lucifen"),
        "nscripter" to ("NScripter" to "NScripter"),
        "siglus" to ("Siglus" to "Siglus"),
        "pc98" to ("PC-98" to "PC-98"),
        "switch" to ("Switch" to "Nintendo Switch"),
    )

    /**
     * A core that plays a PC game engine's games (xsystem4's System 4, OpenBGI's BGI, Lucifen, KiriKiri, NScripter, CatSystem2, Siglus), not a
     * console's: its games are PC games, each engine with its own place in the game lists.
     */
    fun isPcEngine(key: String): Boolean = key == "system4" || key == "bgi" || key == "lucifen" || key == "kirikiri" ||
        key == "nscripter" || key == "catsystem2" || key == "siglus"

    /** Whether [key]'s games are played with a mouse: a finger on the picture, and the reader's cursor, are that mouse. */
    fun hasMouse(key: String): Boolean = isPcEngine(key) || key == "pc98"

    /** The engine a PC engine core plays, as a game's details say it ("System 4"); empty for a console. */
    val ENGINES: Map<String, String> = mapOf(
        "system4" to "System 4",
        "bgi" to "BGI",
        "lucifen" to "Lucifen",
        "kirikiri" to "KiriKiri",
        "nscripter" to "NScripter",
        "catsystem2" to "CatSystem2",
        "siglus" to "Siglus",
    )

    fun shortName(key: String): String = NAMES[key]?.first ?: extraCore(key)?.shortName?.ifEmpty { key } ?: key
    fun fullName(key: String): String = NAMES[key]?.second ?: extraCore(key)?.system?.ifEmpty { key } ?: key

    /**
     * The cores this APK may carry: the file in the app's library folder, by console key. A
     * published APK carries no PC engine core (System 4, BGI): they are downloaded in Settings ›
     * Cores, and found under the same file names there ([corePath]).
     */
    private val packaged = linkedMapOf(
        "psp" to "libreader_core_ppsspp.so", "dc" to "libreader_core_flycast.so", "3ds" to "libreader_core_azahar.so",
        "ps1" to "libreader_core_station.so", "ps2" to "libreader_core_armsx2.so",
        "psvita" to "libreader_core_vita3k.so", "nds" to "libreader_core_melonds.so",
        "system4" to "libreader_core_xsystem4.so",
        "bgi" to "libreader_core_openbgi.so",
        "lucifen" to "libreader_core_lucifen.so",
        "nscripter" to "libreader_core_nscripter.so",
        "siglus" to "libreader_core_siglus.so",
        "pc98" to "libreader_core_pc98.so",
    )

    // Each process takes its own snapshot. A scan process may outlive a change in Settings.
    class Registry(installed: Collection<CoreStore.Installed>, program: String) {
        val extra = installed.filter {
            it.key !in packaged && CoreStore.coreFile(it.id) !in packaged.values &&
                NativeLogic.coreRuns(it.apiVersion, it.minProgram, program)
        }.associateBy { it.key }
        val files = packaged + extra.mapValues { CoreStore.coreFile(it.value.id) }
    }

    @Volatile private var registry = Registry(emptyList(), "dev")
    val CORES get() = registry.files
    fun extraCore(key: String) = registry.extra[key]

    fun refreshCores(context: Context, installed: Collection<CoreStore.Installed> = CoreStore.installed(CoreStore.folder(context)).values) {
        registry = Registry(installed, CoreStore.program())
    }

    /** Include games already scanned for systems whose core has since been removed. */
    fun libraryKeys(context: Context): Set<String> = CORES.keys + context.filesDir.list().orEmpty()
        .filter { it.startsWith("games-") && it.endsWith(".json") }
        .map { it.removePrefix("games-").removeSuffix(".json") }.filter(CoreStore::usableId)

    private fun root(context: Context): File = context.getExternalFilesDir(null) ?: context.filesDir

    fun console(context: Context, key: String, folder: String): String {
        // A save folder chosen on the Saves screen ([setChosenSaves]) replaces the app's own.
        val chosen = if (folder == "saves") chosenSaves(context, key) else null
        return (if (chosen != null) File(chosen) else File(root(context), "consoles/$key/$folder")).apply { mkdirs() }.path
    }

    /**
     * Whether [key]'s save folder can be used: the app's own always; a chosen one when it is a
     * directory that a file can be written in (not on a card that was taken out, nor in a place
     * the app may no longer write to).
     */
    fun savesUsable(context: Context, key: String): Boolean {
        return writable(File(chosenSaves(context, key) ?: return true))
    }

    /**
     * Whether a file can be made in [folder]. The file tried has a name made up for this try
     * (createTempFile never takes an existing file's), so nothing of the user's is written over
     * or removed.
     */
    fun writable(folder: File): Boolean = runCatching {
        folder.mkdirs()
        val probe = File.createTempFile(".furoshiki-write-test-", null, folder)
        probe.delete()
        folder.isDirectory
    }.getOrDefault(false)

    /** The app's own saves folder for [key], whatever folder is chosen for it. */
    fun ownSaves(context: Context, key: String): String = File(root(context), "consoles/$key/saves").path

    /**
     * Whether [key]'s save folder can be chosen. Not the Vita's: Vita3K keeps its games' saves on
     * its memory card in the core's data folder, with the firmware it installed.
     */
    fun savesChoosable(key: String): Boolean = key != "psvita"

    private fun savesChoicesFile(context: Context) = File(context.filesDir, "save-folders.json")

    /** The folder chosen for [key]'s saves, or null for the app's own. */
    fun chosenSaves(context: Context, key: String): String? = try {
        if (!savesChoosable(key)) null
        else JSONObject(savesChoicesFile(context).readText()).optString(key).takeIf { it.isNotEmpty() }
    } catch (_: Exception) {
        null
    }

    /** Chooses [path] as [key]'s save folder; null goes back to the app's own. */
    fun setChosenSaves(context: Context, key: String, path: String?) {
        val all = try { JSONObject(savesChoicesFile(context).readText()) } catch (_: Exception) { JSONObject() }
        if (path.isNullOrEmpty()) all.remove(key) else all.put(key, path)
        if (!savesChoicesFile(context).replaceText(all.toString())) throw java.io.IOException("save-folders.json could not be written")
    }

    /** Where a console's core keeps its games' saves, as the desktop program's save sync has it. */
    fun savedata(context: Context, key: String): String {
        val saves = console(context, key, "saves")
        return when (key) {
            // PPSSPP's own rule for where that is, which depends on the folder's name.
            "psp" -> {
                repairPsp(saves)
                File(NativeLogic.pspFolder(saves), "SAVEDATA").apply { mkdirs() }.path
            }
            // The SD card's title folder: Azahar's libretro build keeps its folders in Azahar/.
            "3ds" -> File(saves, "Azahar/sdmc/Nintendo 3DS/$SD_ID/$SD_ID/title").apply { mkdirs() }.path
            // Vita3K's own memory card, in the core's data folder.
            "psvita" -> File(console(context, key, "data"), "fs/ux0/user/00/savedata").apply { mkdirs() }.path
            else -> saves
        }
    }

    private val pspRepaired = HashMap<String, Int>()

    /** What [repairPsp] did, for a screen to tell the player once ([takePspRepair]). */
    private var pspRepair: Pair<String, IntArray>? = null

    /**
     * Saves copied to a folder named PSP were put where the PSP core does not look
     * (shared/saves/psp_stick.h): brought to where it does, once for a folder. How many could not
     * be copied. Off the main thread where it can be: it may copy files.
     */
    fun repairPsp(saves: String, again: Boolean = false): Int = synchronized(pspRepaired) {
        pspRepaired[saves]?.let { if (!again) return it }
        val done = runCatching { NativeLogic.repairPspStick(saves) }.getOrElse {
            android.util.Log.w("Furoshiki", "psp saves: ${it.message}")
            intArrayOf(0, 0, 0, 1)
        }
        if (done.any { it > 0 }) {
            android.util.Log.i("Furoshiki", "psp saves: added, replaced, older, failed ${done.joinToString()} in $saves")
            pspRepair = saves to done
        }
        // One that failed is tried again by the next start, or with [again].
        done[3].also { pspRepaired[saves] = it }
    }

    /** The message about PSP saves brought to where the core looks, once; null with nothing to say. */
    fun takePspRepair(): String? = synchronized(pspRepaired) {
        val (saves, done) = pspRepair ?: return null
        pspRepair = null
        pspRepairSaid(Bios.shown(saves), done)
    }

    /** [done] is added, replaced, older and failed ([NativeLogic.repairPspStick]). */
    fun pspRepairSaid(saves: String, done: IntArray): String {
        val (added, replaced, older, failed) = done.toList()
        fun saves(n: Int) = if (n == 1) "1 PSP save" else "$n PSP saves"
        return listOfNotNull(
            "Restored ${saves(added + replaced)}.".takeIf { added + replaced > 0 },
            "The replaced ones are in $saves/Replaced saves.".takeIf { replaced > 0 },
            "Older saves are still in $saves/PSP/SAVEDATA.".takeIf { older > 0 },
            "Couldn't copy ${saves(failed)} from $saves/PSP/SAVEDATA.".takeIf { failed > 0 },
        ).joinToString(" ")
    }

    /**
     * Where [key]'s save files are, for a look that must leave the disk as it is: unlike
     * [console] and [savedata], no folder is made.
     */
    fun savesPlace(context: Context, key: String): File = savesPlace(root(context), key, chosenSaves(context, key))

    /** [savesPlace] under the app's files folder [root], with the folder chosen for the saves, if any. */
    fun savesPlace(root: File, key: String, chosen: String?): File = when {
        // Vita3K's own memory card, in the core's data folder ([savedata]).
        key == "psvita" -> File(root, "consoles/$key/data/fs/ux0/user/00/savedata")
        chosen != null -> File(chosen)
        else -> File(root, "consoles/$key/saves")
    }

    /** Whether [folder] has a file anywhere in it: folders alone, however many, are not saves. */
    fun holdsFiles(folder: File): Boolean = folder.isDirectory && folder.walkTopDown().any { it.isFile }

    /**
     * The core that plays the game at [path]: [key]'s own, except for a game that another engine
     * build of the same console plays (Dohna Dohna, which the main System 4 core does not run).
     */
    fun coreFor(key: String, path: String): String? {
        return CORES[key]
    }


    fun corePath(context: Context, file: String): String {
        // A core installed into the app's own files folder (cores/<id>/, as downloaded cores will
        // be) wins over the one packaged in the APK. Internal storage, not external: external
        // storage is mounted noexec. A core that loads its own helper libraries from beside itself
        // (Eden's driver hooks) needs them in that folder too.
        val id = file.removePrefix("libreader_core_").removeSuffix(".so")
        return resolveCore(CoreStore.folder(context), File(context.applicationInfo.nativeLibraryDir), id).path
    }

    fun resolveCore(cores: File, built: File, id: String): File {
        val file = CoreStore.coreFile(id)
        val installed = File(cores, "$id/$file")
        return if (installed.isFile || File(cores, "$id.disabled").isFile) installed else File(built, file)
    }

    /** A recognised PC engine whose game IDs still need its downloadable core. */
    fun engineHint(context: Context, key: String) = File(context.filesDir, "engine-hint-$key")

    /** What the last look through a console's games found (ScanService). */
    fun gamesFile(context: Context, key: String) = File(context.filesDir, "games-$key.json")

    /** What a console's core said of itself at the last look (ScanService). */
    fun coreFile(context: Context, key: String) = File(context.filesDir, "core-$key.json")

    /** The settings for playing, in layers ([PlaySettings]). */
    fun playSettings(context: Context) = PlaySettings(File(context.filesDir, "settings.json"))

    /** Each setting's group on a console's page (cores/setting_groups.json, in the assets). */
    private var settingGroups: Map<String, String>? = null

    private fun settingGroups(context: Context): Map<String, String> = settingGroups ?: try {
        PlaySetting.groups(JSONObject(context.assets.open("front/setting_groups.json").bufferedReader().use { it.readText() }))
    } catch (_: Exception) {
        emptyMap()
    }.also { settingGroups = it }

    /** The settings of a console's or a game's cards ([PlaySetting.anki]). */
    fun ankiSettings(context: Context): List<PlaySetting> = PlaySetting.anki(settingGroups(context))

    /** Where the cards of [game] go, where that is not as Anki setup has it. */
    fun ankiPlace(context: Context, console: String, game: String): Miner.Companion.Place {
        val kept = playSettings(context)
        val (deck, tags) = ankiSettings(context).map { kept.value(it, console, game).value }
        return Miner.Companion.Place(deck, tags, console)
    }

    /** The answers of [ankiPlaceOf], and the state of the files they were read from. */
    private val ankiPlaces = HashMap<String, Miner.Companion.Place>()
    private var ankiPlacesFrom: List<Long> = emptyList()

    /**
     * The same for a game known by its ID alone (a line of a backlog). Its console is the one it has
     * settings under or is listed for, since the ID of a PC game does not say its engine. Asked for
     * every word of a lookup, so the files are read again only once they changed.
     */
    @Synchronized
    fun ankiPlaceOf(context: Context, id: String): Miner.Companion.Place {
        val lists = libraryKeys(context).associateWith { gamesFile(context, it) }
        val from = (lists.values + File(context.filesDir, "settings.json")).flatMap { listOf(it.lastModified(), it.length()) }
        if (from != ankiPlacesFrom) {
            ankiPlaces.clear()
            ankiPlacesFrom = from
        }
        return ankiPlaces.getOrPut(id) {
            val games = playSettings(context).games() + lists.flatMap { (key, file) ->
                runCatching { JSONArray(file.readText()) }.getOrDefault(JSONArray()).let { list ->
                    List(list.length()) { key to list.optJSONObject(it)?.optString("id").orEmpty() }
                }
            }
            val (console, game) = NativeLogic.placeOfGame(
                id, games.map { it.first }.toTypedArray(), games.map { it.second }.toTypedArray()
            )
            ankiPlace(context, console, game)
        }
    }

    /** What a console's core understands, from the last look. */
    fun coreSettings(context: Context, key: String): List<PlaySetting> = try {
        PlaySetting.list(key, JSONObject(coreFile(context, key).readText()), settingGroups(context))
    } catch (_: Exception) {
        emptyList()
    }

    private fun foldersFile(context: Context) = File(context.filesDir, "folders.json")

    /** Custom game folder paths added in settings. */
    fun folders(context: Context): List<String> = try {
        val list = JSONArray(foldersFile(context).readText())
        List(list.length()) { list.getString(it) }
    } catch (_: Exception) {
        emptyList()
    }

    fun setFolders(context: Context, folders: List<String>) {
        foldersFile(context).replaceText(JSONArray(folders).toString())
    }

    /**
     * Returns all existing game root folders: configured custom folders plus default `Games` and
     * `Reader Games` directories on internal and removable storage.
     */
    fun gameFolders(context: Context): List<File> {
        val roots = ArrayList<File>()
        roots.add(Environment.getExternalStorageDirectory())
        File("/storage").listFiles()?.filter { it.name != "emulated" && it.name != "self" }?.let { roots.addAll(it) }
        val usual = roots.flatMap { listOf(File(it, "Games"), File(it, "Reader Games")) }
        return (folders(context).map { File(it) } + usual).filter { it.isDirectory }.distinctBy { it.path }
    }

    /**
     * Returns the system directory passed to a core. For PS1, prefers the discovered
     * `Games/BIOS/PS1` folder containing BIOS files.
     */
    fun system(context: Context, key: String): String {
        val own = if (key == "ps1") bios(context, key) else null
        return (own ?: File(console(context, key, "system"))).path
    }

    /**
     * Where [key]'s BIOS, firmware or keys are looked for. A folder chosen for it (Settings ›
     * Cores, [setChosenBios]) is the only one. Otherwise every `BIOS/<System>` folder in the game
     * folders, as deep as the game scan looks (ScanService: four levels), the shallowest first:
     * a game folder of "Furoshiki" finds Furoshiki/Games/BIOS/PS1 as it finds the games beside it.
     */
    fun biosFolders(context: Context, key: String): List<File> {
        val name = BIOS_FOLDERS[key] ?: extraCore(key)?.key ?: return emptyList()
        chosenBios(context, key)?.let { chosen -> return listOf(File(chosen)).filter { it.isDirectory } }
        // The game folders are walked once for every console: the walk finds each "BIOS"
        // folder, and a console's own is then one listing of those.
        val found = ArrayList<Pair<Int, File>>()
        for (bios in biosRoots(context)) {
            bios.listFiles()?.filter { it.isDirectory && it.name.equals(name, ignoreCase = true) }?.forEach {
                found += it.path.count { c -> c == '/' } to it
            }
        }
        return found.sortedBy { it.first }.map { it.second }.distinctBy { it.canonicalPath }
    }

    /** Every "BIOS" folder in the game folders, as deep as the game scan looks. */
    private fun biosRoots(context: Context): List<File> {
        val now = System.currentTimeMillis()
        biosWalk?.let { (at, found) -> if (now - at < BIOS_WALK_KEPT_MS) return found }
        val found = ArrayList<File>()
        for (root in gameFolders(context)) {
            root.walkTopDown().maxDepth(3)
                .onEnter { it == root || (!it.name.startsWith(".") && it.name != "Android") }
                .filter { it.isDirectory && it.name.equals("BIOS", ignoreCase = true) }
                .forEach { found += it }
        }
        biosWalk = now to found
        return found
    }

    /** The BIOS folders are looked for again at the next asking: after the game folders changed. */
    fun forgetBios() {
        biosWalk = null
    }

    /** biosRoots' last walk and when it was made: cards ask for it often, for each console. */
    @Volatile
    private var biosWalk: Pair<Long, List<File>>? = null
    private const val BIOS_WALK_KEPT_MS = 30_000L

    private fun biosChoicesFile(context: Context) = File(context.filesDir, "bios-folders.json")

    /** The folder chosen for [key]'s BIOS, firmware or keys, or null to look for one. */
    fun chosenBios(context: Context, key: String): String? = try {
        JSONObject(biosChoicesFile(context).readText()).optString(key).takeIf { it.isNotEmpty() }
    } catch (_: Exception) {
        null
    }

    /** Chooses [path] as [key]'s BIOS folder; null goes back to looking in the game folders. */
    fun setChosenBios(context: Context, key: String, path: String?) {
        val all = try { JSONObject(biosChoicesFile(context).readText()) } catch (_: Exception) { JSONObject() }
        if (path.isNullOrEmpty()) all.remove(key) else all.put(key, path)
        biosChoicesFile(context).replaceText(all.toString())
        forgetBios()
    }

    /**
     * Returns the best BIOS folder for [key], or null: prefers the first directory containing a
     * usable BIOS file ([Bios.usable]), otherwise the first non-empty directory (e.g. containing
     * unpacked archives for diagnostic reporting).
     */
    fun bios(context: Context, key: String): File? {
        val folders = biosFolders(context, key)
        return folders.firstOrNull { folder -> folder.listFiles()?.any { Bios.usable(key, it) } == true }
            ?: folders.firstOrNull { it.list()?.isNotEmpty() == true }
    }

    /**
     * Whether [key] has the BIOS it cannot play without ([Bios]); null for a console that needs
     * none. A Vita whose firmware the emulator has already installed needs the file no longer.
     */
    fun biosState(context: Context, key: String): Bios.State? {
        if (key !in BIOS_FOLDERS) return null
        if (key == "psvita" && File(console(context, key, "data"), VITA_FIRMWARE_INSTALLED).isFile) return Bios.State.PRESENT
        return Bios.state(key, biosFolders(context, key))
    }

    /** What Vita3K looks for before it says a game needs the firmware (vita3k_core.cpp, NeedsFirmware). */
    private const val VITA_FIRMWARE_INSTALLED = "fs/vs0/sys/external/libc.suprx"

    /** Where the reader apps keep dictionaries to import: Games/Dictionaries, found by itself. */
    fun dictionaryFolder(context: Context): File? =
        gameFolders(context).map { File(it, "Dictionaries") }.firstOrNull { it.isDirectory }

    /** The path of a folder the file picker chose ("primary:Games", "1234-5678:Games"). */
    fun pathOfTree(documentId: String): String? {
        val colon = documentId.indexOf(':')
        if (colon < 0) return null
        val volume = documentId.substring(0, colon)
        val below = documentId.substring(colon + 1)
        val base = if (volume == "primary") Environment.getExternalStorageDirectory().path else "/storage/$volume"
        return if (below.isEmpty()) base else "$base/$below"
    }
}
