// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.ocr

import java.io.File
import javax.imageio.ImageIO
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Test

/**
 * VOCR6 with its spotter, textspot8, on the models themselves (in the folder READER_OCR_VOCR_DIR
 * names; skipped without it) and the README clip's Remember11 frame, and the spotter's order of
 * blocks without them. The desktop's shared/ocr tests read the same line.
 */
class VocrReaderTest {
    private val vocr = File(System.getProperty("ocr.vocr").orEmpty().ifEmpty { "none" })
    private val clip = generateSequence(File("").absoluteFile) { it.parentFile }
        .map { File(it, "home/publish/media/lookup-remember11.gif") }.firstOrNull { it.isFile }

    @Test
    fun darkTextIsToldFromLightText() {
        val w = 60
        val h = 20
        val dark = IntArray(w * h) { 230 }
        val light = IntArray(w * h) { 20 }
        for (y in 6 until 14) for (x in 8 until 52 step 3) {
            dark[y * w + x] = 20
            light[y * w + x] = 235
        }
        assertTrue(VocrReader.dark(dark, w, h))
        assertFalse(VocrReader.dark(light, w, h))
    }

    @Test
    fun charactersAreGroupedForTheirCells() {
        assertEquals(1, VocrReader.groupOf("。"))
        assertEquals(2, VocrReader.groupOf("「"))
        assertEquals(4, VocrReader.groupOf("っ"))
        assertEquals(7, VocrReader.groupOf("A"))
        assertEquals(0, VocrReader.groupOf("私"))
    }

    @Test
    fun blocksAreReadInOrder() {
        // A name above two lines of dialogue, and a column beside them.
        val boxes = Spotter.groupAndOrder(
            listOf(
                Spotter.Box(40, 100, 300, 24, false, 9),
                Spotter.Box(40, 70, 300, 24, false, 9),
                Spotter.Box(40, 30, 80, 24, false, 9, tag = 1),
                Spotter.Box(500, 10, 24, 200, true, 9),
            )
        )
        assertEquals(listOf(30, 70, 100), boxes.take(3).map { it.y })
        assertEquals(boxes[1].block, boxes[2].block)
        assertTrue(boxes[0].block != boxes[1].block)
        assertTrue(boxes[3].vertical && boxes[3].block == 2)
        val size = IntArray(2)
        val half = Spotter.halve(intArrayOf(10, 20, 30, 40, 50, 60), 3, 2, size)
        assertEquals(listOf(2, 1), size.toList())
        assertEquals(listOf(30, 45), half.toList())
    }

    @Test
    fun theDefaultEngineIsMeikiocr() {
        assertEquals(OcrSettings.MEIKIOCR, OcrModels.chosenReader(meikiHere = false, vocrHere = false, reader = ""))
        assertEquals(OcrSettings.MEIKIOCR, OcrModels.chosenReader(meikiHere = true, vocrHere = true, reader = ""))
        // VOCR6 stays where it is the only one downloaded.
        assertEquals(OcrSettings.VOCR, OcrModels.chosenReader(meikiHere = false, vocrHere = true, reader = ""))
        assertEquals(OcrSettings.VOCR, OcrModels.chosenReader(meikiHere = true, vocrHere = true, reader = OcrSettings.VOCR))
        // The one chosen where it is here, else the other one here.
        assertEquals(OcrSettings.MEIKIOCR, OcrModels.deviceReader(meikiHere = true, vocrHere = false, reader = OcrSettings.VOCR))
        assertEquals(OcrSettings.VOCR, OcrModels.deviceReader(meikiHere = false, vocrHere = true, reader = OcrSettings.MEIKIOCR))
        assertEquals(null, OcrModels.deviceReader(meikiHere = false, vocrHere = false, reader = ""))
    }

    @Test
    fun aGamesLineIsReadByVocr() {
        val spotter = File(vocr, OcrModels.VOCR_SPOTTER)
        val model = File(vocr, OcrModels.VOCR_MODEL)
        assumeTrue(spotter.isFile && model.isFile && clip != null)
        val image = ImageIO.read(clip)
        val whole = OcrPicture(image.width, image.height, image.getRGB(0, 0, image.width, image.height, null, 0, image.width))
        val area = whole.crop(0, whole.height * 2 / 3, whole.width, whole.height)
        Vocr(spotter.readBytes(), model.readBytes()).use { engine ->
            val started = System.nanoTime()
            val lines = engine.read(area, whole.width, whole.height)
            println("vocr on the lower third: ${lines.map { it.text }} in ${(System.nanoTime() - started) / 1_000_000} ms")
            val line = lines.single { "視線" in it.text }
            assertEquals("私は視線をそらし、彼の肩越しへと目を向けた。", line.text)
            assertEquals(line.text.codePointCount(0, line.text.length), line.glyphs.size)
            assertTrue(line.glyphs.zipWithNext().all { (a, b) -> a.left < b.left && a.right <= b.left + 1 })
            assertTrue(line.glyphs.all { it.left >= 0 && it.right <= area.width })
            // The same cells as the desktop's port gives for this line's box.
            println("cells: ${line.glyphs.take(6).map { "${it.text} ${it.left}-${it.right}" }}")
            assertTrue(engine.read(OcrPicture(320, 120, IntArray(320 * 120) { 0xFF102040.toInt() })).isEmpty())
            // The whole frame: the same line, at its place in the frame.
            val again = engine.read(whole).single { "視線" in it.text }
            assertEquals(line.text, again.text)
            assertTrue(again.glyphs.first().top >= whole.height * 2 / 3 - 4)
        }
    }
}
