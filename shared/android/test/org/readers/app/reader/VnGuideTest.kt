// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

/** shared/guides/vn_guide.h through the bridge; its rules have their own tests (shared/guides/tests). */
class VnGuideTest {
    private val guide = """{"title":"T","routes":[{"id":"a","title":"A","reviewed":true},{"id":"b","title":"B","reviewed":true,"prerequisites":["a"]}]}"""
    private val route = """[{"simpleJp":"見る","enGuide":"Look"},{"simpleJp":"話す"}]"""

    @Test
    fun aGuideIsReadAndItsPlaceKept() {
        assertEquals("yuno", NativeLogic.guideSlug("""{"guides":{"v1377":"yuno"}}""", "v1377"))
        assertEquals("yuno/route_a.json", NativeLogic.guideRoutePath("yuno", "a"))
        assertEquals("https://kanjieater.github.io/VN-Guide/yuno/", NativeLogic.guidePage("yuno"))
        assertArrayEquals(arrayOf("T", "", "a", "A", "", "b", "B", "A"), NativeLogic.guideRead(guide))
        assertNull(NativeLogic.guideRead("{}"))
        assertArrayEquals(arrayOf("見る", "Look", "話す", ""), NativeLogic.guideSteps(route))
        assertEquals("a", NativeLogic.guideRouteIn("", guide))
        val place = NativeLogic.guideWithDone(NativeLogic.guideWithRoute("", "b"), "b", route, 1)
        assertEquals("b", NativeLogic.guideRouteIn(place, guide))
        assertEquals(1, NativeLogic.guideDone(place, "b", route))
        assertEquals(0, NativeLogic.guideDone(place, "a", route))
    }
}
