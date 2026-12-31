// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import java.io.File
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class GpuDriversTest {
    @get:Rule
    val folder = TemporaryFolder()

    private fun gpu(name: String) = GpuDrivers.Gpu(name)

    private fun zip(vararg files: Pair<String, String>): File = folder.newFile().also { file ->
        ZipOutputStream(file.outputStream()).use { out ->
            for ((name, text) in files) {
                out.putNextEntry(ZipEntry(name))
                out.write(text.toByteArray())
            }
        }
    }

    @Test
    fun `a GPU is recognised by its OpenGL name`() {
        assertEquals(740, gpu("Adreno (TM) 740").model)
        assertEquals(613, gpu("Adreno (TM) A12").model)
        assertEquals(0, gpu("Adreno (TM) A32").model)
        assertEquals(715, gpu("Mali-G715-Immortalis MC11").model)
        assertEquals(78, gpu("Mali-G78AE MC20").model)
        assertEquals(GpuDrivers.Family.XCLIPSE, gpu("Samsung Xclipse 940").family)
        assertNull(gpu("PowerVR B-Series BXM-8-256").family)
        assertNull(gpu("").family)
    }

    @Test
    fun `the recommended source is the one ARMSX2 names`() {
        fun pick(name: String) = GpuDrivers.recommended(gpu(name), GpuDrivers.PS2)?.id
        assertEquals("armsx2-turnip", pick("Adreno (TM) 650"))
        assertEquals("armsx2-turnip", pick("Adreno (TM) 750"))
        assertEquals("armsx2-turnip", pick("Adreno (TM) 830"))
        assertEquals("stevenmxz", pick("Adreno (TM) 812"))
        assertEquals("kimchi", pick("Adreno (TM) 506"))
        assertEquals("malisx2", pick("Mali-G610 MC4"))
        assertNull(pick("Mali-G72 MP3"))
        assertNull(pick("Mali-G620 MC6"))
        assertNull(pick("Samsung Xclipse 940"))
    }

    @Test
    fun `only drivers for the GPU's maker are offered`() {
        assertEquals("armsx2-turnip", GpuDrivers.sourcesFor(gpu("Adreno (TM) 750"), GpuDrivers.PS2).first().id)
        assertTrue(GpuDrivers.sourcesFor(gpu("Adreno (TM) 750"), GpuDrivers.PS2).all { it.family == GpuDrivers.Family.ADRENO })
        assertEquals(listOf("malisx2"), GpuDrivers.sourcesFor(gpu("Mali-G57 MC2"), GpuDrivers.PS2).map { it.id })
        assertTrue(GpuDrivers.sourcesFor(gpu("Mali-G72 MP3"), GpuDrivers.PS2).isEmpty())
        assertEquals(listOf("exynostools", "mdiex"), GpuDrivers.sourcesFor(gpu("Samsung Xclipse 940"), GpuDrivers.PS2).map { it.id })
        assertTrue(GpuDrivers.sourcesFor(gpu("PowerVR"), GpuDrivers.PS2).isEmpty())
    }

    @Test
    fun `the Vita has Vita3K's own source first and none on a Mali`() {
        val sources = GpuDrivers.sourcesFor(gpu("Adreno (TM) 750"), GpuDrivers.VITA)
        assertEquals("kimchi", sources.first().id)
        assertEquals(sources.toSet(), GpuDrivers.sourcesFor(gpu("Adreno (TM) 750"), GpuDrivers.PS2).toSet())
        assertTrue(GpuDrivers.sourcesFor(gpu("Mali-G610 MC4"), GpuDrivers.VITA).isEmpty())
        assertFalse(GpuDrivers.opens(gpu("Mali-G610 MC4"), GpuDrivers.VITA))
        assertTrue(GpuDrivers.opens(gpu("Mali-G610 MC4"), GpuDrivers.PS2))
        assertTrue(GpuDrivers.opens(gpu("Samsung Xclipse 940"), GpuDrivers.VITA))
    }

    @Test
    fun `a core from a file has a release recommended for the GPU`() {
        fun pick(name: String) = GpuDrivers.recommended(gpu(name), "other")?.id to GpuDrivers.recommendedRelease(gpu(name), "other")
        assertEquals("purple" to "T23", pick("Adreno (TM) 740"))
        assertEquals("purple" to "T19", pick("Adreno (TM) 650"))
        assertEquals("gamehub" to "", pick("Adreno (TM) 830"))
        assertEquals(null to "", pick("Mali-G610 MC4"))
        assertEquals("purple", GpuDrivers.sourcesFor(gpu("Adreno (TM) 740"), "other").first().id)
        assertEquals("", GpuDrivers.recommendedRelease(gpu("Adreno (TM) 740"), GpuDrivers.PS2))
    }

    private fun release(tag: String, name: String, vararg assets: String) =
        """{"tag_name":"$tag","name":"$name","assets":[${assets.joinToString(",") {
            """{"name":"$it","browser_download_url":"https://example.org/$tag/$it","digest":"sha256:ab"}"""
        }}]}"""

    @Test
    fun `releases are the zips, without those too old for the GPU`() {
        val source = GpuDrivers.SOURCES.first { it.id == "malisx2" }
        val json = "[" + listOf(
            release("v0.8.1", "malisx2 0.8.1", "malisx2-0.8.1-62af.zip", "malisx2-0.8.1-62af.zip.sha256", "malisx2-0.8.1-aarch64.tar.gz"),
            release("v0.7.3", "malisx2 0.7.3", "malisx2-0.7.3-f9d6.zip"),
        ).joinToString(",") + "]"
        val all = GpuDrivers.releases(source, gpu("Mali-G610 MC4"), json)
        assertEquals(listOf("malisx2 0.8.1", "malisx2 0.7.3"), all.map { it.name })
        assertEquals("malisx2-v0.8.1-malisx2-0.8.1-62af", all[0].id)
        assertEquals("ab", all[0].sha256)
        assertEquals(listOf("malisx2 0.8.1"), GpuDrivers.releases(source, gpu("Mali-G720-Immortalis MC12"), json).map { it.name })
    }

    @Test
    fun `a release with several packages names each by its file`() {
        val source = GpuDrivers.SOURCES.first { it.id == "kimchi" }
        val json = "[" + release("v26-rc7", "Revision 7", "Turnip_v26_R7.zip", "Turnip_v26_R7_Gmem.zip") + "]"
        assertEquals(listOf("Turnip v26 R7", "Turnip v26 R7 Gmem"), GpuDrivers.releases(source, gpu("Adreno (TM) 750"), json).map { it.name })
    }

    @Test
    fun `a package is installed with its files at the top`() {
        val drivers = folder.newFolder()
        val package_ = zip("pack/meta.json" to """{"name":"Turnip 1","libraryName":"vulkan.x.so","minApi":28}""", "pack/vulkan.x.so" to "code")
        val driver = GpuDrivers.installFile(drivers, package_, "one", "ignored", android = 34)
        assertEquals("Turnip 1", driver.name)
        assertEquals(File(drivers, "one/vulkan.x.so"), driver.library)
        assertEquals(listOf("one"), drivers.list()!!.toList())
        assertEquals(listOf("one"), GpuDrivers.installedIn(drivers).map { it.id })
    }

    @Test
    fun `a bare library is given its description`() {
        val drivers = folder.newFolder()
        val driver = GpuDrivers.installFile(drivers, zip("libvulkan_freedreno.so" to "code"), "bare", "Mesa 24", android = 34)
        assertEquals("Mesa 24", driver.name)
        assertEquals("libvulkan_freedreno.so", driver.library.name)
    }

    @Test
    fun `what is no driver is refused, and the one installed stays`() {
        val drivers = folder.newFolder()
        GpuDrivers.installFile(drivers, zip("libvulkan_freedreno.so" to "code"), "kept", "Kept", android = 34)
        val text = folder.newFile().apply { writeText("not a zip") }
        for (bad in listOf(text, zip("readme.txt" to "hello"), zip("meta.json" to "{", "a.so" to "x"),
            zip("meta.json" to """{"libraryName":"missing.so"}"""), zip("meta.json" to """{"libraryName":"a.so","minApi":99}""", "a.so" to "x"))) {
            assertThrows(GpuDrivers.DriverError::class.java) { GpuDrivers.installFile(drivers, bad, "kept", "Bad", android = 34) }
        }
        assertEquals(listOf("Kept"), GpuDrivers.installedIn(drivers).map { it.name })
        assertEquals(listOf("kept"), drivers.list()!!.toList())
    }

    @Test
    fun `a game's choice wins, and a deleted driver is passed over`() {
        val one = GpuDrivers.Installed("one", "One", File("one"))
        val two = GpuDrivers.Installed("two", "Two", File("two"))
        val all = listOf(one, two)
        assertNull(GpuDrivers.using("", "", all))
        assertEquals(one, GpuDrivers.using("", "one", all))
        assertEquals(two, GpuDrivers.using("two", "one", all))
        assertNull(GpuDrivers.using("system", "one", all))
        assertEquals(one, GpuDrivers.using("gone", "one", all))
        assertNull(GpuDrivers.using("two", "system", listOf(one)))
    }

    @Test
    fun `only Mesa's variables are kept, the hint joined to the user's features`() {
        assertEquals(mapOf("TU_DEBUG" to "sysmem"), GpuDrivers.variables("TU_DEBUG=sysmem  LD_PRELOAD=x PATH=/", false))
        assertEquals("enable_tp_ubwc_flag_hint=1", GpuDrivers.variables("", true)["FD_DEV_FEATURES"])
        assertEquals("a=1:enable_tp_ubwc_flag_hint=1", GpuDrivers.variables("FD_DEV_FEATURES=a=1", true)["FD_DEV_FEATURES"])
        assertEquals("enable_tp_ubwc_flag_hint=0", GpuDrivers.variables("FD_DEV_FEATURES=enable_tp_ubwc_flag_hint=0", true)["FD_DEV_FEATURES"])
        assertTrue(GpuDrivers.variablesFit(""))
        assertTrue(GpuDrivers.variablesFit("TU_DEBUG=sysmem,nolrz MESA_LOADER=1"))
        assertFalse(GpuDrivers.variablesFit("LD_PRELOAD=x"))
    }
}
