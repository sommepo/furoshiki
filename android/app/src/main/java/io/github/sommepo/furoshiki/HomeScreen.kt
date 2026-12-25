// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.ActivityManager
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import io.github.sommepo.furoshiki.reader.replaceText
import java.io.File
import org.json.JSONObject

/**
 * Optional Android home launcher mode (Settings › Home screen) for dedicated handhelds.
 * Disabled by default: the launcher activity aliases ([HOME] for the primary display and
 * [LowerActivity] for the secondary display) are disabled in the manifest so phones are not
 * prompted to pick a launcher until enabled.
 *
 * In home launcher mode, the home page stays in its own task while games and reader screens launch
 * in a separate task (`.play` taskAffinity), so pressing Home returns to the library without
 * closing the running game.
 */
object HomeScreen {
    private const val HOME = "io.github.sommepo.furoshiki.ConsoleHome"

    /** Intent action that brings the home activity to the front to restore input focus on the primary display. */
    const val ACTION_FOCUS = "io.github.sommepo.furoshiki.FOCUS"

    /** Intent action that toggles launcher mode using the boolean extra "on". */
    const val ACTION_OFFER = "io.github.sommepo.furoshiki.HOME_SCREEN"

    private fun components(context: Context) =
        listOf(ComponentName(context.packageName, HOME), ComponentName(context, LowerActivity::class.java))

    /** Returns true if Furoshiki's launcher components are enabled (even if another home app is currently default). */
    fun offered(context: Context): Boolean =
        context.packageManager.getComponentEnabledSetting(components(context)[0]) ==
            PackageManager.COMPONENT_ENABLED_STATE_ENABLED

    fun offer(context: Context, on: Boolean) {
        val state = if (on) PackageManager.COMPONENT_ENABLED_STATE_ENABLED else PackageManager.COMPONENT_ENABLED_STATE_DEFAULT
        for (component in components(context)) {
            context.packageManager.setComponentEnabledSetting(component, state, PackageManager.DONT_KILL_APP)
        }
    }

    /** Returns true if Furoshiki is currently Android's default home launcher. */
    fun chosen(context: Context): Boolean {
        if (!offered(context)) return false
        val home = Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_HOME)
        val found = context.packageManager.resolveActivity(home, PackageManager.MATCH_DEFAULT_ONLY)
        return found?.activityInfo?.packageName == context.packageName
    }

    /** Marks a game or reader intent to open in its own task when Furoshiki is the default launcher. */
    fun apart(context: Context, intent: Intent): Intent {
        if (chosen(context)) intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        return intent
    }

    /** Returns the Home launcher intent to bring the library shelf to the front. */
    fun home(): Intent = Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_HOME).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)

    /** Intent extras for opening Settings or per-game settings from an active game ([openFromGame]). */
    const val EXTRA_OPEN = "open"
    const val EXTRA_OPEN_CONSOLE = "open_console"
    const val EXTRA_OPEN_GAME = "open_game"
    const val OPEN_SETTINGS = "settings"
    const val OPEN_GAME = "game"
    const val OPEN_CORE = "core"
    const val OPEN_LIBRARY = "library"
    const val OPEN_STATISTICS = "statistics"
    const val OPEN_POPUP_EDITOR = "popup-editor"

    /** Goes from a native screen back to the page, at one of its places; the screens over the page close. */
    fun openPage(activity: android.app.Activity, what: String) {
        val home = if (chosen(activity)) home()
        else Intent(activity, HomeActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP)
        activity.startActivity(home.putExtra(EXTRA_OPEN, what))
        activity.finish()
    }

    /**
     * Opens the home Settings or a game's console settings from the in-game menu so in-game
     * Settings exposes the same pages as the home screen. The game stays paused behind it, and
     * pressing Back returns to the game (`HomeActivity.backToGame`). When Furoshiki is the home
     * launcher, uses the Home intent to reach its separate task.
     */
    fun openFromGame(context: Context, what: String, console: String = "", game: String = "") {
        val intent = if (chosen(context)) home() else Intent(context, HomeActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT)
        context.startActivity(intent.putExtra(EXTRA_OPEN, what).putExtra(EXTRA_OPEN_CONSOLE, console).putExtra(EXTRA_OPEN_GAME, game))
    }

    // ---- Active game state shared across processes via a file ----

    private fun playingFile(context: Context) = File(context.filesDir, "playing.json")
    private fun nextFile(context: Context) = File(context.filesDir, "play-next.json")

    private fun game(path: String, console: String, game: String) =
        JSONObject().put("path", path).put("console", console).put("game", game).toString()

    /** Records the currently running game from the `:game` process, or clears it when [path] is null. */
    fun setPlaying(context: Context, path: String?, console: String = "", game: String = "") {
        runCatching {
            // Store the PID because the `:game` process can stay alive for non-game work (such as AppSetupService).
            if (path == null) playingFile(context).delete()
            else playingFile(context).replaceText(JSONObject(game(path, console, game)).put("pid", android.os.Process.myPid()).toString())
        }
    }

    /** Returns true if the `:game` process is currently running (may also host reader screens without a game). */
    fun gameProcess(context: Context): Boolean {
        val running = context.getSystemService(ActivityManager::class.java).runningAppProcesses.orEmpty()
        return running.any { it.processName == context.packageName + ":game" }
    }

    /** Returns the currently playing game as `{path, console, game}`, or null if none is active. */
    fun playing(context: Context): JSONObject? {
        val file = playingFile(context)
        if (!file.isFile) return null
        val kept = runCatching { JSONObject(file.readText()) }.getOrNull()
        val pid = kept?.optInt("pid", 0) ?: 0
        val running = context.getSystemService(ActivityManager::class.java).runningAppProcesses.orEmpty()
            .any { it.processName == context.packageName + ":game" && it.pid == pid }
        if (kept == null || !running) {
            // The game process exited without clearing playing.json; remove the stale marker.
            file.delete()
            return null
        }
        return kept
    }

    /** Queues the next game to launch once the currently running `:game` process exits. */
    fun setNext(context: Context, path: String, console: String, game: String) {
        nextFile(context).replaceText(game(path, console, game))
    }

    /** Reads and removes the queued next game, or returns null if none is pending. */
    fun takeNext(context: Context): JSONObject? {
        val file = nextFile(context)
        if (!file.isFile) return null
        val next = runCatching { JSONObject(file.readText()) }.getOrNull()
        file.delete()
        return next
    }
}
