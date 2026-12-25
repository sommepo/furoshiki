// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.content.Context
import android.view.ContextThemeWrapper
import androidx.test.core.app.ApplicationProvider
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.readers.app.reader.ui.LookupPopupView
import org.robolectric.RobolectricTestRunner

/** What the popup's page asks of the app: text for the clipboard and a dictionary's web links. */
@RunWith(RobolectricTestRunner::class)
class PopupHostTest {
    private val context = ApplicationProvider.getApplicationContext<Context>()
    private val popup = LookupPopupView(ContextThemeWrapper(context, androidx.appcompat.R.style.Theme_AppCompat))

    private fun say(message: JSONObject) {
        val receive = LookupPopupView::class.java.getDeclaredMethod("onPageMessage", JSONObject::class.java)
        receive.isAccessible = true
        receive.invoke(popup, message)
    }

    @Test
    fun copiedTextReachesTheHost() {
        val copied = mutableListOf<String>()
        popup.onCopy = { copied += it }
        say(JSONObject().put("type", "copy").put("text", "風呂敷"))
        say(JSONObject().put("type", "copy").put("text", ""))
        assertEquals(listOf("風呂敷"), copied)
    }

    /** A dictionary's page is not the app's own: it can open the web and nothing else. */
    @Test
    fun onlyWebAddressesAreOpened() {
        val opened = mutableListOf<String>()
        popup.onOpenAddress = { opened += it }
        for (address in listOf("https://example.org/a", "http://example.org/b", "javascript:alert(1)", "file:///sdcard/a", "intent://a#Intent;end", "")) {
            say(JSONObject().put("type", "open").put("address", address))
        }
        assertEquals(listOf("https://example.org/a", "http://example.org/b"), opened)
    }
}
