// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import java.io.ByteArrayOutputStream
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URL
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/** What a request sends and where, on connections that stand in for the network. */
@RunWith(RobolectricTestRunner::class)
class NetTest {
    private class Stub(url: URL, private val code: Int, private val answer: String, private val location: String?) : HttpURLConnection(url) {
        val sent = HashMap<String, String>()
        val body = ByteArrayOutputStream()
        override fun connect() {}
        override fun disconnect() {}
        override fun usingProxy() = false
        override fun setRequestProperty(key: String, value: String) { sent[key] = value }
        override fun getOutputStream() = body
        override fun getResponseCode() = code
        override fun getHeaderField(name: String?) = if (name == "Location") location else null
        override fun getInputStream() = answer.byteInputStream()
    }

    private val real = Net.connectionOpener
    private val asked = ArrayList<Stub>()

    private fun serve(vararg pages: Pair<String, Triple<Int, String, String?>>) {
        val all = pages.toMap()
        Net.connectionOpener = { url ->
            val (code, answer, location) = all[url.toString()] ?: Triple(404, "", null)
            Stub(url, code, answer, location).also { asked += it }
        }
    }

    @After
    fun back() {
        Net.connectionOpener = real
    }

    @Test
    fun aKeyStaysWithTheHostItWasMeantFor() {
        serve(
            "https://one.example/a" to Triple(302, "", "/b"),
            "https://one.example/b" to Triple(302, "", "https://two.example/c"),
            "https://two.example/c" to Triple(200, "there", null),
        )
        assertEquals("there", Net.text("https://one.example/a", mapOf("Authorization" to "Bearer x", "Accept" to "text/plain")))
        assertEquals(listOf("Bearer x", "Bearer x", null), asked.map { it.sent["Authorization"] })
        assertEquals(listOf("text/plain", "text/plain", "text/plain"), asked.map { it.sent["Accept"] })
    }

    @Test
    fun aPostIsNotSentOn() {
        serve("https://one.example/a" to Triple(307, "", "https://two.example/c"))
        assertEquals(307, assertThrows(Net.HttpException::class.java) { Net.text("https://one.example/a", body = "{}".toByteArray()) }.code)
        assertEquals("POST", asked.single().requestMethod)
        assertEquals("{}", asked.single().body.toString())
    }

    @Test
    fun anErrorAndALargeAnswerAreNotAnswers() {
        serve("https://one.example/big" to Triple(200, "12345", null))
        assertEquals(404, assertThrows(Net.HttpException::class.java) { Net.bytes("https://one.example/none") }.code)
        assertEquals("12345", Net.text("https://one.example/big", limit = 5))
        assertThrows(IOException::class.java) { Net.text("https://one.example/big", limit = 4) }
    }

    @Test
    fun aCircleOfRedirectsEnds() {
        serve("https://one.example/a" to Triple(301, "", "/a"))
        assertThrows(IOException::class.java) { Net.text("https://one.example/a") }
        assertEquals(9, asked.size)
        assertNull(asked.last().sent["Authorization"])
    }
}
