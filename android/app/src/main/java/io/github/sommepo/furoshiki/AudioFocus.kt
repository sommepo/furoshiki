// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager

/**
 * Manages Android audio focus on the primary display while a game runs (or on the home screen
 * when no other media is playing).
 *
 * On dual-screen devices such as the AYN Thor, the system game assistant tracks every app with
 * a secondary-display window in `sys.audio.uids` and routes them through secondary-display
 * volume, which can silence audio entirely. Requesting audio focus from a focused primary
 * display window causes `MultiDisplayVolumeControl` (in `com.odin.gameassistant`) to remove
 * the app's UID from that list and restore normal primary audio routing.
 */
object AudioFocus {
    private var request: AudioFocusRequest? = null

    private fun audio(context: Context) = context.getSystemService(AudioManager::class.java)

    /**
     * Requests audio focus. Active games ([game] = true) request full `AUDIOFOCUS_GAIN`;
     * the launcher only requests focus if no other app is playing music.
     *
     * On the AYN Thor, `MediaFocusControl` associates a focus request with whichever display
     * currently holds window manager focus (`mCurrWMFocusActivityInfo`). During `onResume`,
     * window focus may still belong to the secondary display, so callers pass [again] = true
     * once the primary window gains focus to re-file the request under the primary display and
     * ensure hardware volume keys control game audio.
     */
    fun take(context: Context, game: Boolean, again: Boolean = false) {
        val audio = audio(context) ?: return
        if (request != null && !again) return
        request?.let { held -> runCatching { audio.abandonAudioFocusRequest(held) } }
        request = null
        if (!game && audio.isMusicActive) return
        val asked = AudioFocusRequest.Builder(if (game) AudioManager.AUDIOFOCUS_GAIN else AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK)
            .setAudioAttributes(
                AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_GAME)
                    .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
                    .build(),
            )
            .setWillPauseWhenDucked(false)
            .setOnAudioFocusChangeListener { change ->
                // Taken by another app for good: let it be, and ask again when this one is back in front.
                if (change == AudioManager.AUDIOFOCUS_LOSS) request = null
            }
            .build()
        if (runCatching { audio.requestAudioFocus(asked) }.getOrDefault(AudioManager.AUDIOFOCUS_REQUEST_FAILED) ==
            AudioManager.AUDIOFOCUS_REQUEST_GRANTED
        ) {
            request = asked
        }
    }

    fun give(context: Context) {
        val held = request ?: return
        request = null
        runCatching { audio(context)?.abandonAudioFocusRequest(held) }
    }
}
