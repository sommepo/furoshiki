// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.view.Surface
import androidx.annotation.Keep

/**
 * JNI bridge to `app/src/main/cpp/furoshiki_jni.cpp` for running a single emulator core
 * (`cores/reader_core.h`). Loaded only in game and scan processes, never in the main UI process.
 */
object GameNative {
    init {
        System.loadLibrary("furoshiki")
    }

    /** Triggers `init` to load `libfuroshiki.so` before any `ReaderNative` JNI calls. */
    fun ensureLoaded() = Unit

    /** Loads and initializes the core at [corePath]; returns an error message or null on success. */
    external fun open(corePath: String, data: String, saves: String, states: String, system: String): String?

    /** Returns core metadata as JSON (`key`, `name`, `system`, `short`, `types`, `settings`). */
    external fun info(): String?

    /** Returns `[gameId, title]` for [path], or null if not recognized by the loaded core. */
    external fun identify(path: String): Array<String>?

    /**
     * What the shared reader (shared/identify) says of [path] with no core loaded:
     * `["found", console, gameId, title]`, `["none"]` for a file that is no game, or `["unknown"]`
     * for a kind of file only its core can read.
     */
    external fun readId(path: String): Array<String>

    /** Extracts embedded cover art from [path] into [to]; returns true if written. */
    external fun gameArt(path: String, to: String): Boolean

    /** Returns the last fatal error reported by the core, or null. */
    external fun lastError(): String?

    /** Attaches the primary rendering surface, or detaches it when null. */
    external fun setSurface(surface: Surface?, width: Int, height: Int, scale: Float)

    /** Attaches the lower screen surface on dual-display devices, or clears it when null. */
    external fun setSecondSurface(surface: Surface?, width: Int, height: Int)

    /** Returns `[x, y, w, h, ...]` for the upper and lower screens in their respective windows. */
    external fun screenRects(): IntArray?

    /** Sends normalized touch coordinates (`0..1`) to [screen]. */
    external fun pointer(screen: Int, x: Float, y: Float, pressed: Boolean)

    /** Placing an OCR text area with a controller (shared/ocr/area_pad.h): starts again. */
    external fun areaPadOpen()

    /**
     * Goes on by [seconds] with the controller as it is: the area's new x, y, width and height,
     * or null when it has not changed.
     */
    external fun areaPadStep(
        moveX: Float, moveY: Float, sizeX: Float, sizeY: Float, padX: Int, padY: Int,
        seconds: Float, aspect: Float, x: Float, y: Float, width: Float, height: Float,
    ): FloatArray?

    /** The game's mouse on the first screen: where it is (`0..1`) and which of its buttons are down. */
    external fun mouse(x: Float, y: Float, left: Boolean, right: Boolean)

    /** Loads and starts the game at [path]; returns an error message or null on success. */
    external fun load(path: String): String?

    external fun pause(paused: Boolean)

    external fun stop()

    /** Updates controller state: core button bitmask, stick axes (`-32768..32767`), and triggers (`0..255`). */
    external fun setPad(buttons: Long, leftX: Int, leftY: Int, rightX: Int, rightY: Int, leftTrigger: Int, rightTrigger: Int)

    /** Returns the core's `READER_CORE_HAS_*` capability bitmask (bit 2: multi-disc, bit 16: savestate timestamps). */
    external fun features(): Int

    /** Returns the number of savestate slots supported by the core (1-based). */
    external fun stateSlots(): Int

    /** Returns the timestamp (ms) when savestate [slot] was written, `0` if empty, or `-1` if unsupported. */
    external fun stateSaved(slot: Int): Long

    external fun requiresBootDisc(id: String): Boolean
    external fun discCount(): Int
    external fun discCurrent(): Int
    external fun discLabel(index: Int): ByteArray
    /** The drive whose disk is changed, from 1, on a machine with several; else 0. */
    external fun discDrive(): Int
    external fun insertDisc(index: Int): Boolean
    /** Appends another disc path for the active game; returns 0 on success. */
    external fun addDisc(path: String): Int

    /** Returns available core patches for [gameId] as UTF-8 JSON (`[{"name","about","on"}]`). */
    external fun patches(gameId: String): ByteArray

    external fun saveState(slot: Int): Boolean

    external fun loadState(slot: Int): Boolean

    /**
     * The core's last answer about a savestate written ([what] 0) or loaded (1) in [slot]:
     * "serial\nresult\nmessage" (result 0: done), or null when it has not answered since it was
     * opened. The serial grows with every answer.
     */
    external fun stateReply(what: Int, slot: Int): String?

    /** Where the running core says [gameId] keeps its own saves: lines of "kind\tlabel\tpath". */
    external fun saveSpots(gameId: String): String

    /** The newest time a file of the saves in [spots] ([saveSpots]' lines) was written, 0 with none. */
    external fun newestSave(spots: String): Long

    /** Renames the states in [states] named after the game's [file] alone to the names with its [id]. */
    external fun adoptStates(states: String, file: String, id: String): Int

    /** Pushes updated CRT shader parameters to the core. */
    external fun sendCrt()

    external fun applySetting(key: String, value: String)

    /** The savestates in a console's states folder, as JSON (shared/saves, Saves::StatesJson). */
    external fun listStates(states: String): ByteArray

    /** The games' own saves of console [key] in its save folder, as JSON (Saves::SavesJson). */
    external fun listSaves(key: String, savedata: String): ByteArray

    /** What save sync knows of every game it was started for, as a JSON array ("[]" without save sync). */
    external fun saveSyncNotes(): ByteArray

    /** Puts one of save sync's backups of a game in place, in the background. */
    external fun restoreBackup(key: String, title: String, backup: String)

    /** Starts save sync for console [key] with its save directory, state directory, and device name. */
    external fun startSaveSync(key: String, savedata: String, data: String, device: String)

    /** Shows a message from save sync or from the running core over the active screen. */
    @Volatile
    var say: ((String) -> Unit)? = null

    @Keep
    @JvmStatic
    fun onSay(text: ByteArray) {
        say?.invoke(String(text, Charsets.UTF_8))
    }
}
