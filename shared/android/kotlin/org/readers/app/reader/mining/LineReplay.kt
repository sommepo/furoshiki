// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.mining

import android.content.Context
import android.widget.Toast
import org.readers.app.R
import org.readers.app.reader.ReaderSession
import org.readers.app.reader.ReaderSettings

/** Plays a line's audio again, for the backlog's rows: a second press stops it. */
class LineReplay(private val context: Context) {
    private var playing = -1L
    private var gone = false

    /** Plays the line [id], whose recording began at [position] as it was stored; stops it when it is the one playing. */
    fun toggle(id: Long, position: Long) {
        val media = ReaderSession.media
        if (media == null) {
            Toast.makeText(context, R.string.reader_backlog_replay_no_game, Toast.LENGTH_SHORT).show()
            return
        }
        if (media.isPlaying && playing == id) {
            media.stopPlaying()
            playing = -1L
            return
        }
        if (!ReaderSettings(context).captureAudio) {
            Toast.makeText(context, R.string.reader_backlog_replay_audio_off, Toast.LENGTH_SHORT).show()
            return
        }
        val start = ReaderSession.recentLine(id)?.line?.audioPosition ?: position
        playing = id
        media.playLine(id, start, ReaderSession.audioEndFor(id), ReaderSession.audioFloorFor(id)) { played ->
            if (gone || playing != id) return@playLine
            if (!played) {
                playing = -1L
                Toast.makeText(context, R.string.reader_backlog_replay_none, Toast.LENGTH_SHORT).show()
            }
        }
    }

    /** What asked for it goes: the sound stops with it. */
    fun release() {
        gone = true
        if (playing >= 0) ReaderSession.media?.stopPlaying()
        playing = -1L
    }
}
