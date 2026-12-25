// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.content.Context
import android.graphics.Typeface

/** The app's own faces and theme for what the shared screens draw, set once as the process starts. */
object ReaderFaces {
    /** Names and sentences. */
    var text: (Context) -> Typeface = { Typeface.DEFAULT }

    /** Values, headings and buttons, in small spaced capitals. */
    var mono: (Context) -> Typeface = { Typeface.MONOSPACE }

    /** A context with the reader's theme, for a panel over a screen that has another. */
    var themed: (Context) -> Context = { it }
}
