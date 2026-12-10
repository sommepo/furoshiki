// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import android.content.Context
import android.content.pm.ProviderInfo
import androidx.test.core.app.ApplicationProvider
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.readers.app.reader.anki.AnkiDroidClient
import org.readers.app.reader.anki.AnkiDroidClient.Companion.ANKIDROID
import org.readers.app.reader.anki.AnkiDroidClient.Companion.KUMA3
import org.readers.app.reader.anki.Duplicates
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf

/**
 * The Android Anki apps cards can go to: AnkiDroid and kuma3 Anki, which is AnkiDroid's code under
 * its own application id, so its provider, permission and package have other names.
 */
@RunWith(RobolectricTestRunner::class)
class AnkiAppsTest {
    private val context: Context = ApplicationProvider.getApplicationContext()

    @Before
    fun setUp() {
        AnkiDroidDeckTest.FakeAnkiDroid.reset()
        androidx.preference.PreferenceManager.getDefaultSharedPreferences(context).edit().clear().commit()
    }

    @Test
    fun kuma3NamesComeFromItsApplicationId() {
        assertEquals("io.github.pedrubik2000.kuma3.flashcards", KUMA3.authority)
        assertEquals("io.github.pedrubik2000.kuma3.permission.READ_WRITE_DATABASE", KUMA3.permission)
        assertEquals("com.ichi2.anki.flashcards", ANKIDROID.authority)
        assertEquals("com.ichi2.anki.permission.READ_WRITE_DATABASE", ANKIDROID.permission)
    }

    @Test
    fun theChosenAppIsUsedWhileItIsInstalled() {
        assertEquals(KUMA3, AnkiDroidClient.pickApp(KUMA3.packageName, listOf(ANKIDROID, KUMA3)))
        assertEquals(ANKIDROID, AnkiDroidClient.pickApp(ANKIDROID.packageName, listOf(ANKIDROID, KUMA3)))
    }

    @Test
    fun withNoChoiceTheInstalledAppIsUsed() {
        assertEquals(KUMA3, AnkiDroidClient.pickApp("", listOf(KUMA3)))
        assertEquals(ANKIDROID, AnkiDroidClient.pickApp("", listOf(ANKIDROID, KUMA3)))
        // A chosen app that was uninstalled gives way to the one that is there.
        assertEquals(ANKIDROID, AnkiDroidClient.pickApp(KUMA3.packageName, listOf(ANKIDROID)))
    }

    @Test
    fun withNothingInstalledTheChoiceIsKeptForTheMessages() {
        assertEquals(KUMA3, AnkiDroidClient.pickApp(KUMA3.packageName, emptyList()))
        assertEquals(ANKIDROID, AnkiDroidClient.pickApp("", emptyList()))
        assertEquals(ANKIDROID, AnkiDroidClient.pickApp("com.example.unknown", emptyList()))
    }

    @Test
    fun installedAppsAreFoundByTheirProviders() {
        assertTrue(AnkiDroidClient.installedApps(context).isEmpty())
        shadowOf(context.packageManager).addOrUpdateProvider(
            ProviderInfo().apply {
                authority = KUMA3.authority
                packageName = KUMA3.packageName
                name = "com.ichi2.anki.provider.CardContentProvider"
            }
        )
        assertEquals(listOf(KUMA3), AnkiDroidClient.installedApps(context))
        assertEquals(KUMA3, AnkiDroidClient.chosenApp(context))
    }

    @Test
    fun cardsGoToKuma3ThroughItsOwnProvider() {
        Robolectric.buildContentProvider(AnkiDroidDeckTest.FakeAnkiDroid::class.java)
            .create(ProviderInfo().apply { authority = KUMA3.authority })
        val client = AnkiDroidClient(context, KUMA3)
        val note = client.addNote(
            "Mining deck", "Lapis", mapOf("Expression" to "食べる", "Meaning" to "to eat"), emptyList(), Duplicates.ALLOW
        )
        assertEquals(listOf(3L, 3L), AnkiDroidDeckTest.FakeAnkiDroid.cards.getValue(note))
        assertTrue(AnkiDroidClient.unsynced)
    }

    @Test
    fun kuma3IsAskedToSyncWithAnkiDroidsAction() {
        val intent = AnkiDroidClient.syncIntent(KUMA3)
        assertEquals("com.ichi2.anki.DO_SYNC", intent.action)
        assertEquals(KUMA3.packageName, intent.`package`)
    }
}
