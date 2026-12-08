// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.content.Context
import java.io.File

/** Metadata parsed from header comments at the top of a text profile. */
data class ProfileInfo(
    val titleId: String,
    /** The game's name; the title ID when the profile does not say. */
    val title: String,
    /** What of the game's text is read, in a line; may be empty. */
    val reads: String,
    /** The version of the game the profile was written for; may be empty. */
    val version: String,
    /** True if loaded from a custom profile in app storage, overriding any bundled profile. */
    val own: Boolean,
    /**
     * Profile default for card line audio ("never", "ask", or "always"), used for
     * unvoiced games; empty if unspecified. Per-game settings override this value.
     */
    val audio: String = "",
    /**
     * How the game is played by touch alone ("-- reader: touch <how>"): [TOUCH_GAME], it takes
     * touches itself; [TOUCH_PRESS], the reader presses its buttons for the taps; empty, it is
     * not played by touch (taps are as without touch play).
     */
    val touch: String = "",
    /**
     * The console's buttons that playing by touch still needs, where a tap cannot do it
     * ("-- reader: buttons up down circle square"): shown as a column of round buttons while
     * Play by touch is on. Empty for most games.
     */
    val buttons: List<String> = emptyList(),
    /**
     * The console key of a game whose ID does not tell it ("-- reader: console system4"), such
     * as a PC engine's game, whose ID is the game's own name; empty if unspecified.
     */
    val console: String = ""
)

/**
 * Catalog of games with available text profiles, combining bundled assets and
 * custom overrides in app storage.
 */
object ReaderCatalog {
    /** A game's script: named after its ID, as the console writes it ([Console.GAME_ID]). */
    private val PROFILE_NAME get() = Regex(Console.GAME_ID.pattern.let { "($it)\\.lua" })

    /** Enough of a profile to hold the comments it begins with. */
    private const val HEAD_BYTES = 4096

    @Volatile
    private var known: Set<String>? = null

    @Volatile
    private var audioSaid: Map<String, String>? = null

    const val TOUCH_GAME = "game"
    const val TOUCH_PRESS = "press"

    @Volatile
    private var touchSaid: Map<String, String>? = null

    @Volatile
    private var buttonsSaid: Map<String, List<String>>? = null

    /**
     * Reads the lines "-- reader: <key> <value>" among the comments a profile begins with:
     * title, reads, version, audio, touch, buttons and console. Other lines, and other keys, are
     * passed over.
     */
    fun describe(titleId: String, source: String, own: Boolean): ProfileInfo {
        val said = HashMap<String, String>()
        for (raw in source.lineSequence()) {
            val line = raw.trim()
            if (line.isEmpty()) continue
            if (!line.startsWith("--")) break
            val text = line.removePrefix("--").trim()
            if (!text.startsWith("reader:")) continue
            val words = text.removePrefix("reader:").trim()
            val key = words.substringBefore(' ')
            val value = words.substringAfter(' ', "").trim()
            if (value.isNotEmpty()) said.putIfAbsent(key, value)
        }
        return ProfileInfo(
            titleId,
            said["title"] ?: titleId,
            said["reads"].orEmpty(),
            said["version"].orEmpty(),
            own,
            said["audio"].orEmpty().lowercase(),
            said["touch"].orEmpty().lowercase().takeIf { it == TOUCH_GAME || it == TOUCH_PRESS }.orEmpty(),
            said["buttons"].orEmpty().lowercase().split(' ').filter { it.isNotBlank() },
            said["console"].orEmpty().lowercase()
        )
    }

    /** Documentation filenames that are never game IDs, even for engines with word-like IDs. */
    private val RESERVED_NAMES = setOf("README", "LICENSE", "LICENCE", "COPYING", "NOTICE", "CHANGELOG")

    /** The title ID a profile file of this name is for, or null when it is not a profile. */
    fun titleIdOf(fileName: String): String? =
        PROFILE_NAME.matchEntire(fileName)?.groupValues?.get(1)?.takeUnless { it.uppercase() in RESERVED_NAMES }

    /** Returns all games with an available profile, sorted by title; custom profiles override bundled ones. */
    fun games(context: Context): List<ProfileInfo> {
        val games = LinkedHashMap<String, ProfileInfo>()
        for (file in userProfiles(context)) {
            val id = titleIdOf(file.name) ?: continue
            games[id] = describe(id, head(file.inputStream()), own = true)
        }
        for (id in bundledIds(context)) {
            if (id in games) continue
            val source = try {
                head(context.assets.open("${ReaderNative.PROFILE_ASSET_DIR}/$id.lua"))
            } catch (_: Exception) {
                ""
            }
            games[id] = describe(id, source, own = false)
        }
        known = games.keys.toSet()
        audioSaid = games.values.filter { it.audio.isNotEmpty() }.associate { it.titleId to it.audio }
        touchSaid = games.values.filter { it.touch.isNotEmpty() }.associate { it.titleId to it.touch }
        buttonsSaid = games.values.filter { it.buttons.isNotEmpty() }.associate { it.titleId to it.buttons }
        return games.values.sortedWith(compareBy(String.CASE_INSENSITIVE_ORDER) { it.title })
    }

    /** True when the game [titleId] (sixteen hexadecimal digits) has a profile. */
    fun covers(context: Context, titleId: String): Boolean {
        val ids = known ?: (bundledIds(context) + userProfiles(context).mapNotNull { titleIdOf(it.name) })
            .toSet().also { known = it }
        return titleId.uppercase() in ids
    }

    /** Returns the card audio default declared by the profile for [titleId], or null. */
    fun cardAudio(context: Context, titleId: String): ReaderSettings.CardAudio? {
        if (audioSaid == null) games(context)
        return ReaderSettings.CardAudio.of(audioSaid?.get(titleId.uppercase()))
    }

    /** Returns the touch-play mode declared by the profile for [titleId]: [TOUCH_GAME], [TOUCH_PRESS], or "". */
    fun touch(context: Context, titleId: String): String {
        if (titleId.isEmpty()) return ""
        if (touchSaid == null) games(context)
        return touchSaid?.get(titleId.uppercase()).orEmpty()
    }

    /** Returns extra console buttons declared by the profile for [titleId] during touch play. */
    fun buttons(context: Context, titleId: String): List<String> {
        if (titleId.isEmpty()) return emptyList()
        if (buttonsSaid == null) games(context)
        return buttonsSaid?.get(titleId.uppercase()).orEmpty()
    }

    /** Clears cached profile metadata so the next query rescans storage and assets. */
    fun forget() {
        known = null
        audioSaid = null
        touchSaid = null
        buttonsSaid = null
    }

    private fun bundledIds(context: Context): List<String> = try {
        context.assets.list(ReaderNative.PROFILE_ASSET_DIR).orEmpty().mapNotNull(::titleIdOf)
    } catch (_: Exception) {
        emptyList()
    }

    private fun userProfiles(context: Context): List<File> = try {
        context.getExternalFilesDir(null)
            ?.let { File(it, ReaderNative.PROFILE_USER_DIR).listFiles() }
            ?.filter { it.isFile }
            .orEmpty()
    } catch (_: Exception) {
        emptyList()
    }

    private fun head(stream: java.io.InputStream): String = stream.use {
        val bytes = ByteArray(HEAD_BYTES)
        var read = 0
        while (read < bytes.size) {
            val n = it.read(bytes, read, bytes.size - read)
            if (n < 0) break
            read += n
        }
        // A character cut in two at the end is in no line that matters: those end with a line break.
        String(bytes, 0, read, Charsets.UTF_8)
    }
}
