// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.opengl.EGL14
import android.opengl.GLES20
import android.os.Build
import io.github.sommepo.furoshiki.reader.Net
import java.io.File
import java.io.IOException
import java.util.zip.ZipFile
import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject

/**
 * The Vulkan drivers a user installs for the PlayStation 2 (ARMSX2), the Vita (Vita3K) and any core
 * installed from a file that has adrenotools' hooks beside it ([takes]): packages in adrenotools'
 * format, a zip with a driver's library and its `meta.json`. They come from the GitHub releases of
 * the projects in [SOURCES], which are those of ARMSX2's own app, or from a file.
 *
 * Each is unpacked into `files/gpu_drivers/<id>/`: Android loads no library from shared storage. The
 * consoles share the installed ones. Which one is used is a play setting ([setting]), for a console
 * or for one game. The core opens it only with its Vulkan renderer (the Vita has no other), and the
 * system's driver where it does not open.
 */
object GpuDrivers {
    const val PS2 = "ps2"
    const val VITA = "psvita"
    val CONSOLES = setOf(PS2, VITA)

    /** Play setting: an installed driver's id or [SYSTEM]; as a core setting, the library's path. */
    fun setting(console: String) = "$console.gpu_driver"
    /** Play setting: "1" adds [UBWC_HINT] to the driver's environment. */
    fun settingHint(console: String) = "$console.turnip_ubwc_hint"
    /** Play setting: the user's own variables for a Mesa driver, `NAME=value` separated by spaces. */
    fun settingVariables(console: String) = "$console.driver_variables"
    const val SYSTEM = "system"

    private const val META = "meta.json"
    private const val USUAL_LIBRARY = "libvulkan_freedreno.so"
    private const val MOST_UNPACKED = 256L shl 20

    class DriverError(message: String) : IOException(message)

    // ---- The GPU ----

    enum class Family { ADRENO, MALI, XCLIPSE }

    /** The GPU as its OpenGL driver names it: "Adreno (TM) 740", "Mali-G715-Immortalis MC11". */
    class Gpu(val name: String) {
        /** Its model number; 613 for the "A12" that one Adreno 613 calls itself, else 0 for no number. */
        val model: Int
        val family: Family?

        init {
            val marketing = ADRENO_MARKETING.find(name)?.groupValues?.get(1)?.toIntOrNull()
            family = when {
                name.contains("Adreno", ignoreCase = true) -> Family.ADRENO
                name.contains("Xclipse", ignoreCase = true) -> Family.XCLIPSE
                name.contains("Mali", ignoreCase = true) || name.contains("Immortalis", ignoreCase = true) -> Family.MALI
                else -> null
            }
            model = when (family) {
                Family.ADRENO -> if (marketing != null) ADRENO_MARKETING_MODELS[marketing] ?: 0
                    else ADRENO_MODEL.find(name)?.groupValues?.get(1)?.toIntOrNull() ?: 0
                Family.MALI -> MALI_MODEL.find(name)?.groupValues?.get(1)?.toIntOrNull() ?: 0
                else -> 0
            }
        }

        private companion object {
            val ADRENO_MARKETING = Regex("""Adreno[^A-Za-z0-9]*(?:TM[^A-Za-z0-9]*)?A(\d{1,2})(?!\d)""", RegexOption.IGNORE_CASE)
            val ADRENO_MARKETING_MODELS = mapOf(12 to 613)
            val ADRENO_MODEL = Regex("""Adreno\D*(\d{3,4})""", RegexOption.IGNORE_CASE)
            val MALI_MODEL = Regex("""\bG(\d+)""", RegexOption.IGNORE_CASE)
        }
    }

    @Volatile
    private var asked: String? = null

    /** The GPU's name as its OpenGL driver says it, or empty. Asked once: it makes an OpenGL context. */
    fun gpuName(): String = asked ?: askGpu().also { asked = it }

    private fun askGpu(): String {
        val display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY)
        try {
            val version = IntArray(2)
            if (!EGL14.eglInitialize(display, version, 0, version, 1)) return ""
            val configs = arrayOfNulls<android.opengl.EGLConfig>(1)
            val count = IntArray(1)
            val wants = intArrayOf(EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT, EGL14.EGL_SURFACE_TYPE, EGL14.EGL_PBUFFER_BIT, EGL14.EGL_NONE)
            if (!EGL14.eglChooseConfig(display, wants, 0, configs, 0, 1, count, 0) || count[0] == 0) return ""
            val context = EGL14.eglCreateContext(display, configs[0], EGL14.EGL_NO_CONTEXT, intArrayOf(EGL14.EGL_CONTEXT_CLIENT_VERSION, 2, EGL14.EGL_NONE), 0)
            val surface = EGL14.eglCreatePbufferSurface(display, configs[0], intArrayOf(EGL14.EGL_WIDTH, 1, EGL14.EGL_HEIGHT, 1, EGL14.EGL_NONE), 0)
            EGL14.eglMakeCurrent(display, surface, surface, context)
            val name = GLES20.glGetString(GLES20.GL_RENDERER).orEmpty()
            EGL14.eglMakeCurrent(display, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT)
            EGL14.eglDestroySurface(display, surface)
            EGL14.eglDestroyContext(display, context)
            return name
        } catch (_: Exception) {
            return ""
        } finally {
            EGL14.eglTerminate(display)
        }
    }

    // ---- Where drivers come from ----

    /** A project whose GitHub releases hold driver packages for one [family] of GPUs. */
    class Source(val id: String, val name: String, val repository: String, val family: Family)

    private val MALISX2 = Source("malisx2", "ARMSX2 MaliSX2", "bmdhacks/malisx2", Family.MALI)
    private val ARMSX2_TURNIP = Source("armsx2-turnip", "ARMSX2 Turnip", "bmdhacks/armsx2-turnip", Family.ADRENO)
    private val KIMCHI = Source("kimchi", "KIMCHI AdrenoTools", "K11MCH1/AdrenoToolsDrivers", Family.ADRENO)
    private val PURPLE = Source("purple", "Mr. Purple Turnip", "MrPurple666/purple-turnip", Family.ADRENO)
    private val GAMEHUB = Source("gamehub", "GameHub Adreno 8xx", "crueter/GameHub-8Elite-Drivers", Family.ADRENO)
    private val STEVEN = Source("stevenmxz", "StevenMXZ Adreno Tools", "StevenMXZ/Adreno-Tools-Drivers", Family.ADRENO)

    val SOURCES = listOf(
        MALISX2,
        ARMSX2_TURNIP,
        KIMCHI,
        PURPLE,
        STEVEN,
        GAMEHUB,
        Source("freedreno", "PojavLauncher freedreno", "PojavLauncherTeam/freedreno-builder", Family.ADRENO),
        Source("exynostools", "ExynosTools", "WearyConcern1165/ExynosTools", Family.XCLIPSE),
        Source("mdiex", "MdiEx", "avavo/MdiEx", Family.XCLIPSE),
    )

    /**
     * The Mali models that MaliSX2 drives, each with its first release that works there (null: any).
     * On another model it finds no GPU, and no game starts. The G620 and G625 are left out: two
     * chips have each of those names, and it drives one of them.
     */
    private val MALISX2_MODELS: Map<Int, String?> =
        listOf(31, 51, 52, 76, 57, 68, 77, 78, 310, 510, 610, 710, 615, 715).associateWith { null } +
            listOf(720, 725, 925).associateWith { "0.8.0" }

    /** The Adreno 8xx models in ARMSX2 Turnip's own device table; it has every 6xx and 7xx. */
    private val TURNIP_8XX = setOf(810, 825, 829, 830, 840, 845, 850)

    /** The sources for [gpu], the recommended one first. None for a GPU of no known family. */
    fun sourcesFor(gpu: Gpu, console: String): List<Source> {
        if (!opens(gpu, console)) return emptyList()
        val fitting = SOURCES.filter { it.family == gpu.family && (it !== MALISX2 || gpu.model in MALISX2_MODELS) }
        val first = recommended(gpu, console) ?: return fitting
        return listOf(first) + (fitting - first)
    }

    /** Whether [console]'s core offers drivers on [gpu]: Vita3K has none for a Mali. */
    fun opens(gpu: Gpu, console: String): Boolean = console != VITA || gpu.family != Family.MALI

    /** The emulator's own recommendation for [gpu], or null where the system's driver is the one to use. */
    fun recommended(gpu: Gpu, console: String): Source? = when (console) {
        VITA -> KIMCHI.takeIf { gpu.family == Family.ADRENO }
        PS2 -> recommendedByArmsx2(gpu)
        else -> recommendedForOthers(gpu)?.first
    }

    /** What the name of the recommended release has in it, or empty where any release of [recommended] will do. */
    fun recommendedRelease(gpu: Gpu, console: String): String =
        if (console in CONSOLES) "" else recommendedForOthers(gpu)?.second.orEmpty()

    /** For a core installed from a file: the source, and the release where one is known to work better than the newest. */
    private fun recommendedForOthers(gpu: Gpu): Pair<Source, String>? = when {
        gpu.family != Family.ADRENO -> null
        gpu.model in 600..639 -> PURPLE to "EOL-24.3.4"
        gpu.model in 640..699 -> PURPLE to "T19"
        gpu.model in 700..710 -> KIMCHI to "25.2.0_r5"
        gpu.model in 711..799 -> PURPLE to "T23"
        gpu.model in 800..899 -> GAMEHUB to ""
        else -> KIMCHI to ""
    }

    private fun recommendedByArmsx2(gpu: Gpu): Source? = when (gpu.family) {
        Family.MALI -> MALISX2.takeIf { gpu.model in MALISX2_MODELS }
        Family.ADRENO -> when {
            gpu.model in 600..799 || gpu.model in TURNIP_8XX -> ARMSX2_TURNIP
            gpu.model >= 800 -> STEVEN
            else -> KIMCHI
        }
        else -> null
    }

    /** One package to download. */
    class Release(val id: String, val name: String, val address: String, val sha256: String)

    /** The packages in [json], GitHub's list of [source]'s releases, without those that do not work on [gpu]. */
    fun releases(source: Source, gpu: Gpu, json: String): List<Release> {
        val list = JSONArray(json)
        val out = ArrayList<Release>()
        for (at in 0 until list.length()) {
            val release = list.getJSONObject(at)
            val tag = release.optString("tag_name")
            val title = release.optString("name").ifEmpty { tag }
            if (source === MALISX2 && tooOld(tag.ifEmpty { title }, MALISX2_MODELS[gpu.model])) continue
            val assets = release.optJSONArray("assets") ?: continue
            val zips = (0 until assets.length()).map { assets.getJSONObject(it) }
                .filter { it.optString("name").endsWith(".zip", ignoreCase = true) && it.optString("browser_download_url").startsWith("https://") }
            for (zip in zips) {
                val file = zip.getString("name").dropLast(4)
                out += Release(
                    idOf("${source.id}-$tag-$file"),
                    // A release with a package for each chip: the package's own name says which it is.
                    if (zips.size > 1) file.replace('_', ' ').trim() else title,
                    zip.getString("browser_download_url"), zip.optString("digest").substringAfter("sha256:", ""),
                )
            }
        }
        return out.distinctBy { it.id }
    }

    private fun tooOld(release: String, first: String?): Boolean {
        if (first == null) return false
        fun numbers(text: String) = Regex("""(\d+)\.(\d+)\.(\d+)""").find(text)?.groupValues?.drop(1)?.map { it.toInt() } ?: listOf(0, 0, 0)
        val (has, needs) = numbers(release) to numbers(first)
        val differs = has.indices.firstOrNull { has[it] != needs[it] } ?: return false
        return has[differs] < needs[differs]
    }

    /** What [source] has for this device. Off the main thread. */
    fun fetchReleases(source: Source, gpu: Gpu): List<Release> = try {
        releases(source, gpu, Net.text("https://api.github.com/repos/${source.repository}/releases",
            mapOf("Accept" to "application/vnd.github+json"), readMs = 15_000))
    } catch (_: JSONException) {
        throw DriverError("Unexpected response from GitHub. Try again later.")
    }

    // ---- The installed ones ----

    class Installed(val id: String, val name: String, val library: File)

    private fun folder(context: Context) = File(context.filesDir, "gpu_drivers")

    fun installed(context: Context): List<Installed> = installedIn(folder(context))

    fun installedIn(drivers: File): List<Installed> = drivers.listFiles().orEmpty()
        .filter { it.isDirectory && !it.name.endsWith(NEW) }
        .mapNotNull { read(it) }.sortedBy { it.name.lowercase() }

    private fun read(driver: File): Installed? = try {
        val about = JSONObject(File(driver, META).readText())
        val library = File(driver, about.optString("libraryName").ifEmpty { USUAL_LIBRARY })
        Installed(driver.name, about.optString("name").ifEmpty { driver.name }, library).takeIf { library.isFile }
    } catch (_: Exception) {
        null
    }

    /** A name for a driver's folder: the dynamic linker is given its path. */
    fun idOf(text: String): String = text.replace(Regex("[^A-Za-z0-9._-]+"), "_").trim('.', '_').lowercase()

    /** Downloads [release] and installs it. Off the main thread. */
    fun install(context: Context, release: Release): Installed {
        val zip = File.createTempFile("driver", ".zip", context.cacheDir)
        try {
            Net.download(release.address, zip)
            if (release.sha256.isNotEmpty() && !CoreStore.sha256(zip).equals(release.sha256, ignoreCase = true)) {
                throw DriverError("The download was corrupted. Try again.")
            }
            return installFile(folder(context), zip, release.id, release.name)
        } finally {
            zip.delete()
        }
    }

    /** Installs the package that [open] reads, a file the user chose, called [name]. Off the main thread. */
    fun install(context: Context, name: String, open: () -> java.io.InputStream): Installed {
        val zip = File.createTempFile("driver", ".zip", context.cacheDir)
        try {
            open().use { input -> zip.outputStream().use { input.copyTo(it) } }
            val base = name.removeSuffix(".zip").removeSuffix(".ZIP").ifEmpty { "driver" }
            return installFile(folder(context), zip, idOf("file-$base"), base)
        } finally {
            zip.delete()
        }
    }

    private const val NEW = ".new"

    /** Unpacks [zip] as the driver [id] in [drivers], in place of one of that id. */
    fun installFile(drivers: File, zip: File, id: String, name: String, android: Int = Build.VERSION.SDK_INT): Installed {
        val partial = File(drivers, id + NEW)
        try {
            unpack(zip, partial)
            describe(partial, name)
            if (read(partial) == null) throw DriverError("This file isn't a valid GPU driver. Try another one.")
            val needs = JSONObject(File(partial, META).readText()).optInt("minApi", 0)
            if (needs > android) throw DriverError("This driver needs a newer version of Android. Try another one.")
            // As the cores' libraries: code that the app cannot write to any more.
            partial.listFiles().orEmpty().filter { it.name.endsWith(".so") }.forEach { it.setWritable(false, false) }
            val to = File(drivers, id)
            to.deleteRecursively()
            if (!partial.renameTo(to)) throw DriverError("Unable to save the files. Check your free space and try again.")
            return read(to) ?: throw DriverError("Unable to save the files. Check your free space and try again.")
        } catch (e: java.util.zip.ZipException) {
            throw DriverError("This file isn't a valid GPU driver. Try another one.")
        } catch (e: JSONException) {
            throw DriverError("This file isn't a valid GPU driver. Try another one.")
        } finally {
            partial.deleteRecursively()
        }
    }

    /** The files of a driver package into the new folder [into], without the folders they are in. */
    fun unpack(zip: File, into: File) {
        into.deleteRecursively()
        into.mkdirs()
        var room = MOST_UNPACKED
        val buffer = ByteArray(1 shl 16)
        ZipFile(zip).use { archive ->
            for (entry in archive.entries()) {
                val name = entry.name.substringAfterLast('/')
                if (entry.isDirectory || name.isEmpty() || name == "." || name == ".." || '\\' in name) continue
                archive.getInputStream(entry).use { input ->
                    File(into, name).outputStream().use { out ->
                        while (true) {
                            val got = input.read(buffer)
                            if (got < 0) break
                            room -= got
                            if (room < 0) throw DriverError("This file is too large to be a GPU driver. Try another one.")
                            out.write(buffer, 0, got)
                        }
                    }
                }
            }
        }
    }

    /** Writes the `meta.json` that a package with only a library lacks (freedreno-builder's). */
    private fun describe(driver: File, name: String) {
        val meta = File(driver, META)
        if (meta.isFile) return
        val libraries = driver.listFiles().orEmpty().map { it.name }.filter { it.endsWith(".so") }.sorted()
        val library = libraries.firstOrNull { it == USUAL_LIBRARY } ?: libraries.firstOrNull() ?: return
        meta.writeText(JSONObject().put("schemaVersion", 1).put("name", name).put("libraryName", library).toString())
    }

    /** Games and consoles set to it use the next choice after theirs from then on ([using]). */
    fun delete(context: Context, id: String) {
        installed(context).firstOrNull { it.id == id }?.library?.parentFile?.deleteRecursively()
    }

    // ---- The one in use ----

    /** What a game uses: its own choice, else the console's; a driver deleted since is passed over. Null is the system's. */
    fun using(game: String, console: String, installed: List<Installed>): Installed? {
        for (choice in listOf(game, console)) {
            if (choice == SYSTEM) return null
            installed.firstOrNull { it.id == choice }?.let { return it }
        }
        return null
    }

    fun using(context: Context, console: String, game: String): Installed? {
        val kept = Places.playSettings(context)
        val key = setting(console)
        return using(if (game.isEmpty()) "" else kept.raw(key, console, game), kept.raw(key, console), installed(context))
    }

    private fun hasHooks(context: Context, console: String): Boolean {
        val core = Places.CORES[console] ?: return false
        return File(File(Places.corePath(context, core)).parentFile, "libhook_impl.so").isFile
    }

    /** Whether [console]'s core is handed a driver: the two that always take one, or a core from a file that brings the hooks. */
    fun takes(context: Context, console: String): Boolean =
        console in CONSOLES || (Places.extraCore(console) != null && hasHooks(context, console))

    /** Whether [console]'s installed core opens drivers here: it has the hooks for it in its own folder. */
    fun supported(context: Context, console: String): Boolean =
        takes(context, console) && hasHooks(context, console) && opens(Gpu(gpuName()), console)

    /** Hands a starting game's driver to the core; its variables go into this process, which plays only that game. */
    fun start(context: Context, console: String, game: String) {
        val driver = using(context, console, game)
        val kept = Places.playSettings(context)
        val key = setting(console)
        // A core with drivers of its own lists them as this setting, and is told which of them was chosen.
        val own = if (Places.coreSettings(context, console).any { it.key == key }) kept.raw(key, console, game).ifEmpty { kept.raw(key, console) } else ""
        GameNative.applySetting(key, driver?.library?.path ?: own)
        if (driver == null) return
        for ((name, value) in variables(kept.raw(settingVariables(console), console), kept.raw(settingHint(console), console) == "1")) {
            runCatching { android.system.Os.setenv(name, value, true) }
        }
    }

    // ---- Mesa's variables ----

    /** Newer Turnip builds draw glitches on a Snapdragon 8 Gen 2 (Adreno 740) without it. */
    private const val UBWC_HINT = "enable_tp_ubwc_flag_hint"
    private const val FEATURES = "FD_DEV_FEATURES"
    // Mesa's own only: the process's other variables are the app's.
    private val VARIABLE = Regex("""((?:FD|TU|IR3|MESA)_[A-Z0-9_]+)=(\S*)""")

    /** Whether [text] is only variables that a Mesa driver reads. */
    fun variablesFit(text: String): Boolean = text.split(Regex("""\s+""")).filter { it.isNotEmpty() }.all { VARIABLE.matches(it) }

    fun variables(text: String, hint: Boolean): Map<String, String> {
        val out = LinkedHashMap<String, String>()
        for (word in text.split(Regex("""\s+"""))) VARIABLE.matchEntire(word)?.let { out[it.groupValues[1]] = it.groupValues[2] }
        if (hint) {
            val features = out[FEATURES].orEmpty().split(':').filter { it.isNotEmpty() }
            if (features.none { it.substringBefore('=') == UBWC_HINT }) out[FEATURES] = (features + "$UBWC_HINT=1").joinToString(":")
        }
        return out
    }

    /** What the settings page shows for [console], or for one game of it. */
    fun about(context: Context, console: String, game: String): JSONObject {
        val gpu = Gpu(gpuName())
        val kept = Places.playSettings(context)
        val renderer = Places.coreSettings(context, console).firstOrNull { it.key == "picture.renderer" }?.let { kept.value(it, console, game).value }
        val all = installed(context)
        return JSONObject()
            .put("gpu", gpu.name)
            .put("vulkan", renderer == null || renderer == "vulkan")
            .put("chosen", kept.raw(setting(console), console, game))
            .put("using", using(context, console, game)?.id ?: SYSTEM)
            .put("shared", using(context, console, "")?.name.orEmpty())
            .put("installed", JSONArray(all.map { JSONObject().put("id", it.id).put("name", it.name) }))
            .put("recommended", recommended(gpu, console)?.id.orEmpty())
            .put("release", recommendedRelease(gpu, console))
            .put("sources", JSONArray(sourcesFor(gpu, console).map { JSONObject().put("id", it.id).put("name", it.name) }))
            .put("hint", kept.raw(settingHint(console), console) == "1")
            .put("variables", kept.raw(settingVariables(console), console))
    }
}
