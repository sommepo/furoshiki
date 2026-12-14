// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.ocr

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.view.View
import android.widget.TextView
import androidx.test.core.app.ApplicationProvider
import io.github.sommepo.furoshiki.Places
import io.github.sommepo.furoshiki.reader.TestSupport
import java.io.File
import java.io.RandomAccessFile
import org.junit.After
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import org.robolectric.shadows.ShadowDialog

/**
 * Settings › OCR on a tablet held sideways: the games set up for OCR with the library's titles,
 * a game's sheet, and the engines with meikiocr not downloaded, downloading and downloaded. PNGs
 * of each are written when READER_PREVIEW_DIR is set.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(qualifiers = "w1280dp-h800dp-land-xhdpi")
class OcrScreenTest {
    private val context: Context get() = ApplicationProvider.getApplicationContext()
    private val width = 2560
    private val height = 1600

    @Before
    fun setUp() {
        TestSupport.installApplication()
        TestSupport.resetStores()
        OcrDownload.publish(OcrDownload.Status())
    }

    @After
    fun tearDown() {
        OcrDownload.publish(OcrDownload.Status())
        TestSupport.resetStores()
    }

    private fun root(activity: Activity): View = activity.findViewById(android.R.id.content)
    private fun text(activity: Activity) = TestSupport.allText(root(activity))

    private fun click(activity: Activity, said: String) {
        val view = TestSupport.find(root(activity), TextView::class.java) { it.text.toString().equals(said, ignoreCase = true) }
            ?: throw AssertionError("no \"$said\" in\n" + text(activity))
        var row: View = view
        while (!row.isClickable && row.parent is View) row = row.parent as View
        row.performClick()
        TestSupport.idle()
    }

    @Test
    fun theGamesSetUpForOcrAreListedWithTheirAreas() {
        Places.gamesFile(context, "ps2").writeText("""[{"id":"SLPS-25088","title":"ファイナルファンタジーX","path":"/sdcard/Games/PS2/ffx.iso"}]""")
        Places.gamesFile(context, "psp").writeText("""[{"id":"ULJM05887","title":"STEINS;GATE","path":"/sdcard/Games/PSP/sg.iso"}]""")
        OcrAreas(File(context.filesDir, "ocr-areas.json")).apply {
            set("SLPS-25088", OcrGame(on = true))
            set("ULJM05887", OcrGame(on = false, areas = listOf(OcrArea(.05f, .7f, .9f, .25f), OcrArea(.7f, .05f, .25f, .1f, ask = true))))
            set("SLPM-65001", OcrGame(on = true, areas = listOf(OcrArea(.05f, .7f, .9f, .25f))))
        }
        val activity = Robolectric.buildActivity(OcrActivity::class.java).setup().get()
        TestSupport.await("games") { text(activity).contains("STEINS;GATE") }
        val all = text(activity)
        assertTrue(all, all.contains("ファイナルファンタジーX"))
        assertTrue(all, all.contains("Lower third"))
        assertTrue(all, all.contains("2 text areas, 1 read on request"))
        // A game the library does not know is listed by its ID, under the console its ID says.
        assertTrue(all, all.contains("SLPM-65001"))
        TestSupport.snapshot(root(activity), width, height, "ocr-games")

        click(activity, "STEINS;GATE")
        val sheet = ShadowDialog.getLatestDialog()!!
        val inSheet = TestSupport.allText(sheet.window!!.decorView)
        assertTrue(inSheet, inSheet.contains("Turn OCR on"))
        assertTrue(inSheet, inSheet.contains("Clear text areas…"))
        TestSupport.snapshot(sheet.window!!.decorView, width, height, "ocr-game-sheet")
        TestSupport.find(sheet.window!!.decorView, TextView::class.java) { it.text.toString().equals("Turn OCR on", ignoreCase = true) }!!.performClick()
        TestSupport.await("turned on") { OcrAreas(File(context.filesDir, "ocr-areas.json")).of("ULJM05887").on }
    }

    @Test
    fun theEnginesSayMeikiocrsStateAndOfferItsDownload() {
        val activity = Robolectric.buildActivity(OcrActivity::class.java,
            Intent(context, OcrActivity::class.java).putExtra(OcrActivity.EXTRA_TAB, OcrActivity.ENGINES)).setup().get()
        TestSupport.idle()
        var all = text(activity)
        assertTrue(all, all.contains("meikiocr"))
        assertTrue(all, all.contains("Google Lens"))
        assertTrue(all, all.contains("Not downloaded"))
        assertTrue(all, all.contains("46 MB"))
        assertTrue(all, all.contains("Download"))
        TestSupport.snapshot(root(activity), width, height, "ocr-engines-not-downloaded")

        // Downloading: the strip with how far and Cancel; no Download button meanwhile.
        OcrDownload.publish(OcrDownload.Status(running = true, done = 19_000_000, total = 45_970_040))
        TestSupport.idle()
        all = text(activity)
        assertTrue(all, all.contains("19 MB of 46 MB"))
        assertTrue(all, all.contains("Cancel"))
        TestSupport.snapshot(root(activity), width, height, "ocr-engines-downloading")

        // Downloaded: the files in place at their sizes; Remove is offered.
        val folder = OcrModels.folder(context).apply { mkdirs() }
        for (file in OcrModels.files(context)) RandomAccessFile(File(folder, file.name), "rw").use { it.setLength(file.size) }
        OcrDownload.publish(OcrDownload.Status(result = OcrDownload.DONE))
        TestSupport.idle()
        all = text(activity)
        assertTrue(all, all.contains("Downloaded"))
        assertTrue(all, all.contains("meikiocr downloaded"))
        assertTrue(all, all.contains("Remove"))
        assertFalse(all, all.contains("No engine can read yet"))
        TestSupport.snapshot(root(activity), width, height, "ocr-engines-downloaded")

        // Google Lens chosen by a tap on its row.
        click(activity, "Google Lens")
        assertTrue(OcrSettings.read(context).engine == "lens")
    }
}
