// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.companion

import android.app.Activity
import android.os.Bundle

/**
 * Shows nothing and ends at once. Started on the main display by the companion on the second one, it
 * makes the main display the one with the keys again, with the app that was in front there still in front.
 */
open class FocusActivity : Activity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        finish()
    }
}
