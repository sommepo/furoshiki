package io.github.sommepo.furoshiki

import io.github.sommepo.furoshiki.reader.NativeLogic
import io.github.sommepo.furoshiki.reader.TestData
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class ConsoleRulesTest {
    /** The cases of shared/testdata/console_ids.json. */
    @Test fun theConsoleOfAnId() {
        val cases = TestData.read("console_ids").getJSONArray("ids")
        for (i in 0 until cases.length()) {
            val case = cases.getJSONArray(i)
            assertEquals(case.getString(0), case.getString(1), NativeLogic.consoleOfId(case.getString(0)))
        }
        assertEquals("ps1", GameScriptsActivity.consoleOfId("SCPS-10053"))
    }

    /** The same file's cases of a game known by its ID alone, and the names on cards. */
    @Test fun thePlaceOfAGame() {
        val data = TestData.read("console_ids")
        val places = data.getJSONArray("places")
        for (i in 0 until places.length()) {
            val case = places.getJSONArray(i)
            val listed = case.getJSONArray(1).let { list -> List(list.length()) { list.getJSONArray(it) } }
            val found = NativeLogic.placeOfGame(
                case.getString(0), listed.map { it.getString(0) }.toTypedArray(), listed.map { it.getString(1) }.toTypedArray()
            )
            assertEquals(case.toString(), listOf(case.getString(2), case.getString(3)), found.toList())
        }
        val names = data.getJSONArray("names")
        for (i in 0 until names.length()) {
            val case = names.getJSONArray(i)
            assertEquals(case.getString(1), NativeLogic.consoleName(case.getString(0)))
        }
    }

    @Test fun onlyConsolesWithATelevisionTakeTheFilter() {
        assertTrue(NativeLogic.takesCrt("ps1"))
        for (console in listOf("3ds", "nds", "psvita")) assertFalse(console, NativeLogic.takesCrt(console))
    }

    /** Text past U+FFFF crosses the bridge both ways as it is. */
    @Test fun rareCharactersCrossTheBridge() {
        assertEquals("𠮟る😀", NativeLogic.withoutDisc("𠮟る😀 (Disc 2)"))
    }
}
