// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.app.Activity
import android.content.Intent
import android.graphics.Bitmap
import android.os.Handler
import android.os.Looper
import android.view.PixelCopy
import android.view.SurfaceView
import android.view.View
import org.readers.app.R
import org.readers.app.reader.ReaderNative
import org.readers.app.reader.ReaderCatalog
import org.readers.app.reader.ReaderSession
import org.readers.app.reader.ReaderSettings

/**
 * What the reader overlays need from the emulation screen: opening the reader's own screens on
 * the game's display, and knowing whether the second display is the reader's.
 */
class ReaderHost(
    private val activity: Activity,
    private val secondaryActive: () -> Boolean,
    /** Called before one of the reader's screens is opened over the game. */
    private val onLeaving: () -> Unit = {},
    /** The backlog shown by the app itself, not as a screen of its own (an app's companion). */
    private val backlog: (() -> Unit)? = null,
    /** The app's own settings page, where it has one (Furoshiki's): Settings opens it, not the reader's first page. */
    private val settings: (() -> Unit)? = null,
    /** Where questions open while a second display is the reader's: that display is the one that is touched. */
    private val place: () -> android.content.Context? = { null },
    /** Opens one of the reader's screens on that display; false where there is none, and it opens over the game. */
    private val below: (Intent) -> Boolean = { false },
) : ReaderOverlay.Host {
    override fun openBacklog() = backlog?.invoke() ?: openBacklogScreen()

    fun openBacklogScreen() = open(ReaderBacklogActivity::class.java)

    override fun openStatistics() = open(ReaderStatsActivity::class.java)

    override fun openSettings() = settings?.invoke() ?: open(ReaderSettingsActivity::class.java)

    override fun openPanelSettings() {
        start(ReaderSettingsActivity.intent(activity, ReaderSettingsActivity.Section.TEXT_PANEL, ReaderSettings.KEY_PANEL_ENABLED))
    }

    fun openPopupSettings() {
        start(ReaderSettingsActivity.intent(activity, ReaderSettingsActivity.Section.POPUP))
    }

    fun openAnkiSettings() {
        start(ReaderSettingsActivity.intent(activity, ReaderSettingsActivity.Section.CARDS))
    }

    override fun openDictionaries() = open(DictionaryManagerActivity::class.java)

    override fun openAnkiSetup() = open(AnkiSetupActivity::class.java)

    /**
     * Why a card could not be made, with a button that opens Anki setup: the game is left as it is
     * for any of the reader's screens ([open]), so it stands still behind the setup.
     */
    override fun offerAnkiSetup(message: String): Boolean {
        if (activity.isFinishing || activity.isDestroyed) return false
        return runCatching {
            SheetBuilder(themed)
                .setTitle(R.string.reader_card_failed_title)
                .setMessage(message)
                .setPositiveButton(R.string.reader_card_open_anki_setup) { _, _ -> openAnkiSetup() }
                .setNegativeButton(R.string.reader_card_not_now, null)
                .show()
        }.isSuccess
    }

    /**
     * Asks what the running game's cards do with their line's audio: what Reader settings say
     * for every game, or this game's own answer.
     */
    override fun chooseCardAudio() {
        val settings = ReaderSettings(activity)
        val game = ReaderSession.gameKey
        if (game.isEmpty()) return
        val names = activity.resources.getStringArray(R.array.reader_card_audio_entries)
        val values = activity.resources.getStringArray(R.array.reader_card_audio_values)
        fun name(choice: ReaderSettings.CardAudio) = names[values.indexOf(choice.value)]
        val choices = listOf<ReaderSettings.CardAudio?>(null) + ReaderSettings.CardAudio.values()
        val labels = choices.map { choice ->
            if (choice == null) {
                val said = ReaderCatalog.cardAudio(activity, game)
                if (said != null) {
                    activity.getString(R.string.reader_card_audio_as_game, name(said))
                } else {
                    activity.getString(R.string.reader_card_audio_as_general, name(settings.cardAudioGeneral))
                }
            } else {
                name(choice)
            }
        }
        SheetBuilder(themed)
            .setTitle(R.string.reader_card_audio_game)
            .setSingleChoiceItems(labels.toTypedArray(), choices.indexOf(settings.cardAudioOf(game))) { dialog, which ->
                settings.setCardAudioOf(game, choices[which])
                dialog.dismiss()
            }
            .show()
    }

    override fun gameActions(): List<String> = ReaderNative.actions()

    override fun chooseGameAction() {
        val actions = gameActions()
        if (actions.isEmpty()) return
        SheetBuilder(themed)
            .setTitle(R.string.reader_game_actions)
            .setItems(actions.toTypedArray()) { _, which ->
                val said = ReaderNative.runAction(which)
                if (!said.isNullOrEmpty()) {
                    SheetBuilder(themed)
                        .setTitle(actions[which])
                        .setMessage(said)
                        .setPositiveButton(android.R.string.ok, null)
                        .show()
                }
            }
            .show()
    }

    /**
     * The game's own screen is the emulator's and has none of the colours the reader's
     * dialogs are made with: a dialog built on it ended the app. They are built on the
     * reader's theme over it.
     */
    private val themed: android.content.Context
        get() = android.view.ContextThemeWrapper(place() ?: activity, R.style.Theme_Reader)

    override fun hasSecondaryScreen(): Boolean = secondaryActive()

    private fun open(screen: Class<*>) = start(Intent(activity, screen))

    private fun start(screen: Intent) {
        if (below(screen)) return
        onLeaving()
        activity.startActivity(screen)
    }

    /**
     * The reader entry of the in-game menu: what the panel's buttons offer, for when the panel
     * is not there. A dialog rather than a menu at [anchor]: next to the drawer item there is
     * no room for the list on a small landscape screen.
     */
    fun showMenu(@Suppress("UNUSED_PARAMETER") anchor: View, onClosed: () -> Unit = {}) {
        val settings = ReaderSettings(activity)
        fun toggle(label: Int, on: Boolean): String =
            (if (on) "\u2713  " else "     ") + activity.getString(label)
        // Sentence card and backlog are omitted here; they are accessed via controller shortcuts
        // and the LOG button under the trackpad.
        val entries = listOf<Pair<String, () -> Unit>>(
            activity.getString(R.string.reader_statistics) to { openStatistics() },
            activity.getString(R.string.reader_dictionaries) to { openDictionaries() },
            activity.getString(R.string.reader_anki_setup) to { openAnkiSetup() },
            activity.getString(R.string.reader_card_audio_game) to { chooseCardAudio() },
        ) + (
            if (gameActions().isNotEmpty()) {
                listOf(activity.getString(R.string.reader_game_actions) to { chooseGameAction() })
            } else {
                emptyList()
            }
        ) + listOf<Pair<String, () -> Unit>>(
            activity.getString(R.string.reader_even_more_settings) to { openSettings() },
            toggle(R.string.reader_pref_screen_text, settings.screenText) to {
                settings.preferences.edit()
                    .putBoolean(ReaderSettings.KEY_SCREEN_TEXT, !settings.screenText).apply()
            },
            toggle(R.string.reader_section_text_panel, settings.panelEnabled) to {
                settings.preferences.edit()
                    .putBoolean(ReaderSettings.KEY_PANEL_ENABLED, !settings.panelEnabled).apply()
            },
            activity.getString(R.string.reader_reload_profile) to { ReaderNative.reloadProfile() }
        )
        SheetBuilder(themed)
            .setTitle(R.string.reader_menu_title)
            .setItems(entries.map { it.first }.toTypedArray()) { _, which -> entries[which].second() }
            .setOnDismissListener { onClosed() }
            .show()
    }

    companion object {
        /**
         * Copies what [surface] shows into a bitmap at most [maxWidth] wide. Overlays and
         * on-screen controls are separate views and are not part of the copy.
         */
        fun copyFrame(surface: SurfaceView, maxWidth: Int, callback: (Bitmap?) -> Unit) {
            val width = surface.width
            val height = surface.height
            if (width <= 0 || height <= 0 || !surface.holder.surface.isValid) {
                callback(null)
                return
            }
            val scale = minOf(1f, maxWidth.toFloat() / width)
            val bitmap = Bitmap.createBitmap(
                (width * scale).toInt().coerceAtLeast(1),
                (height * scale).toInt().coerceAtLeast(1),
                Bitmap.Config.ARGB_8888
            )
            try {
                PixelCopy.request(
                    surface,
                    bitmap,
                    { result -> callback(if (result == PixelCopy.SUCCESS) bitmap else null) },
                    Handler(Looper.getMainLooper())
                )
            } catch (_: IllegalArgumentException) {
                callback(null) // the surface went away between the check and the request
            }
        }

        /** Hands the session a way to take screenshots of [surface] while it is on screen. */
        fun provideFrames(surface: SurfaceView) {
            // The popup blurs this picture behind itself where it is see-through (PopupBlur).
            PopupBlur.surface = java.lang.ref.WeakReference(surface)
            ReaderSession.media?.frameSource = { maxWidth, callback ->
                copyFrame(surface, maxWidth, callback)
            }
        }
    }
}
