// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.reader

import io.github.sommepo.furoshiki.GameScriptsActivity
import io.github.sommepo.furoshiki.CoreStore
import io.github.sommepo.furoshiki.Places
import io.github.sommepo.furoshiki.reader.ui.TouchButtons

/**
 * What the shared reader layer knows of the console: the twin of the desktop program's
 * engine/reader/core/console.h. A reader app's Console.kt says it at compile time for its one
 * console; this one holds a table, and GameActivity says which console this process plays
 * ([use]) before anything of the reader starts. The names are a fork's Console.kt's.
 *
 * Buttons are a core's: libretro's joypad bits (a south button B is 0, east A is 8).
 */
object Console {
    class Info(
        val key: String,
        val appName: String,
        val appKey: String,
        val mediaPrefix: String,
        val gameId: Regex,
        val scriptExample: String,
        val gamePage: (String) -> String,
        val scriptIndexUrl: String,
        val yes: Int,
        val no: Int,
        val up: Int,
        val down: Int,
        val left: Int,
        val right: Int,
        val pressMs: Long,
        val pickStepMs: Long,
        val touchAll: List<String>,
        val touchLeft: Set<String>,
        val touchFace: List<String>,
        val touchButtons: Map<String, TouchButtons.Button>,
        /** A libretro bit's button in the core's own numbers, where they are not libretro's. */
        val pad: IntArray? = null,
    )

    private val PSP = Info(
        key = "psp",
        appName = "PPSSPP Reader",
        appKey = "ppsspp-reader",
        mediaPrefix = "ppsspp_reader_",
        gameId = Regex("[A-Z]{4}[0-9]{5}"),
        scriptExample = "ULJS00219.lua",
        gamePage = { id -> "https://www.jp.playstation.com/software/title/${id.lowercase()}.html" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/psp/index.json",
        yes = 8, no = 0, up = 4, down = 5, left = 6, right = 7,
        pressMs = 80L,
        pickStepMs = 220L,
        touchAll = listOf("up", "down", "left", "right", "select", "l", "triangle", "circle", "cross", "square", "start", "r"),
        touchLeft = setOf("up", "down", "left", "right", "select", "l"),
        touchFace = listOf("triangle", "circle", "cross", "square"),
        touchButtons = mapOf(
            "up" to TouchButtons.Button(4, "▲", 0xFFE8ECF2.toInt()),
            "down" to TouchButtons.Button(5, "▼", 0xFFE8ECF2.toInt()),
            "left" to TouchButtons.Button(6, "◀", 0xFFE8ECF2.toInt()),
            "right" to TouchButtons.Button(7, "▶", 0xFFE8ECF2.toInt()),
            "circle" to TouchButtons.Button(8, "○", 0xFFFF6B6B.toInt()),
            "cross" to TouchButtons.Button(0, "×", 0xFF7DA7FF.toInt()),
            "square" to TouchButtons.Button(1, "□", 0xFFFF8FD8.toInt()),
            "triangle" to TouchButtons.Button(9, "△", 0xFF6EE7A8.toInt()),
            "start" to TouchButtons.Button(3, "START", 0xFFE8ECF2.toInt()),
            "select" to TouchButtons.Button(2, "SELECT", 0xFFE8ECF2.toInt()),
            "l" to TouchButtons.Button(10, "L", 0xFFE8ECF2.toInt()),
            "r" to TouchButtons.Button(11, "R", 0xFFE8ECF2.toInt()),
        ),
    )

    private val DREAMCAST = Info(
        key = "dc",
        appName = "Flycast Reader",
        appKey = "flycast-reader",
        mediaPrefix = "flycast_reader_",
        gameId = Regex("(?=[A-Z-]*[0-9])[A-Z0-9][A-Z0-9-]{3,9}"),
        scriptExample = "HDR-0164.lua",
        gamePage = { id -> "https://sega.jp/history/hard/dreamcast/software.html#${id.uppercase()}" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/dreamcast/index.json",
        yes = 0, no = 8, up = 4, down = 5, left = 6, right = 7,
        pressMs = 80L,
        pickStepMs = 220L,
        touchAll = listOf("up", "down", "left", "right", "l", "y", "a", "b", "x", "start", "r"),
        touchLeft = setOf("up", "down", "left", "right", "l"),
        touchFace = listOf("y", "b", "a", "x"),
        touchButtons = mapOf(
            "up" to TouchButtons.Button(4, "▲", 0xFFE8ECF2.toInt()),
            "down" to TouchButtons.Button(5, "▼", 0xFFE8ECF2.toInt()),
            "left" to TouchButtons.Button(6, "◀", 0xFFE8ECF2.toInt()),
            "right" to TouchButtons.Button(7, "▶", 0xFFE8ECF2.toInt()),
            "a" to TouchButtons.Button(0, "A", 0xFFFF6B6B.toInt()),
            "b" to TouchButtons.Button(8, "B", 0xFF7DA7FF.toInt()),
            "x" to TouchButtons.Button(1, "X", 0xFFFFD54F.toInt()),
            "y" to TouchButtons.Button(9, "Y", 0xFF6EE7A8.toInt()),
            "start" to TouchButtons.Button(3, "START", 0xFFE8ECF2.toInt()),
            // The triggers: libretro's L2 and R2.
            "l" to TouchButtons.Button(12, "L", 0xFFE8ECF2.toInt()),
            "r" to TouchButtons.Button(13, "R", 0xFFE8ECF2.toInt()),
        ),
    )

    private val THREE_DS = Info(
        key = "3ds",
        appName = "Azahar Reader",
        appKey = "azahar-reader",
        mediaPrefix = "azahar_reader_",
        gameId = Regex("[0-9A-F]{16}"),
        scriptExample = "0004000000088A00.lua",
        gamePage = { "" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/3ds/index.json",
        yes = 8, no = 0, up = 4, down = 5, left = 6, right = 7,
        pressMs = 80L,
        pickStepMs = 220L,
        touchAll = listOf("up", "down", "left", "right", "l", "zl", "r", "zr", "y", "a", "b", "x", "select", "start"),
        touchLeft = setOf("up", "down", "left", "right", "l", "zl"),
        touchFace = listOf("x", "a", "b", "y"),
        touchButtons = mapOf(
            "up" to TouchButtons.Button(4, "▲", 0xFFE8ECF2.toInt()),
            "down" to TouchButtons.Button(5, "▼", 0xFFE8ECF2.toInt()),
            "left" to TouchButtons.Button(6, "◀", 0xFFE8ECF2.toInt()),
            "right" to TouchButtons.Button(7, "▶", 0xFFE8ECF2.toInt()),
            "l" to TouchButtons.Button(10, "L", 0xFFE8ECF2.toInt()),
            "r" to TouchButtons.Button(11, "R", 0xFFE8ECF2.toInt()),
            "zl" to TouchButtons.Button(12, "ZL", 0xFFE8ECF2.toInt()),
            "zr" to TouchButtons.Button(13, "ZR", 0xFFE8ECF2.toInt()),
            "a" to TouchButtons.Button(8, "A", 0xFFE8ECF2.toInt()),
            "b" to TouchButtons.Button(0, "B", 0xFFE8ECF2.toInt()),
            "x" to TouchButtons.Button(9, "X", 0xFFE8ECF2.toInt()),
            "y" to TouchButtons.Button(1, "Y", 0xFFE8ECF2.toInt()),
            "start" to TouchButtons.Button(3, "START", 0xFFE8ECF2.toInt()),
            "select" to TouchButtons.Button(2, "SELECT", 0xFFE8ECF2.toInt()),
        ),
    )

    /** The Nintendo DS (melonDS Reader's core): its buttons are libretro's bits, as the 3DS's. */
    private val DS = Info(
        key = "nds",
        appName = "melonDS Reader",
        appKey = "melonds-reader",
        mediaPrefix = "melonds_reader_",
        gameId = Regex("[A-Z0-9]{4}"),
        scriptExample = "AWIJ.lua",
        gamePage = { "" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/nds/index.json",
        yes = 8, no = 0, up = 4, down = 5, left = 6, right = 7,
        pressMs = 80L,
        pickStepMs = 220L,
        touchAll = THREE_DS.touchAll - setOf("zl", "zr"),
        touchLeft = THREE_DS.touchLeft - "zl",
        touchFace = THREE_DS.touchFace,
        touchButtons = THREE_DS.touchButtons - setOf("zl", "zr"),
    )

    private val PLAYSTATION = Info(
        key = "ps1",
        appName = "Station Reader",
        appKey = "station-reader",
        mediaPrefix = "station_reader_",
        gameId = Regex("[A-Z]{4}-[0-9]{5}"),
        scriptExample = "SLPS-01794.lua",
        gamePage = { id -> "https://www.jp.playstation.com/software/title/${id.lowercase().replace("-", "")}.html" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/ps1/index.json",
        yes = 13, no = 14, up = 4, down = 6, left = 7, right = 5,
        pressMs = 100L,
        pickStepMs = 250L,
        touchAll = listOf(
            "up", "down", "left", "right", "select", "l1", "l2",
            "triangle", "circle", "cross", "square", "start", "r1", "r2",
        ),
        touchLeft = setOf("up", "down", "left", "right", "select", "l1", "l2"),
        touchFace = listOf("triangle", "circle", "cross", "square"),
        touchButtons = mapOf(
            "up" to TouchButtons.Button(4, "▲", 0xFFE8ECF2.toInt()),
            "down" to TouchButtons.Button(6, "▼", 0xFFE8ECF2.toInt()),
            "left" to TouchButtons.Button(7, "◀", 0xFFE8ECF2.toInt()),
            "right" to TouchButtons.Button(5, "▶", 0xFFE8ECF2.toInt()),
            "circle" to TouchButtons.Button(13, "○", 0xFFFF6B6B.toInt()),
            "cross" to TouchButtons.Button(14, "×", 0xFF7DA7FF.toInt()),
            "square" to TouchButtons.Button(15, "□", 0xFFFF8FD8.toInt()),
            "triangle" to TouchButtons.Button(12, "△", 0xFF6EE7A8.toInt()),
            "start" to TouchButtons.Button(3, "START", 0xFFE8ECF2.toInt()),
            "select" to TouchButtons.Button(0, "SELECT", 0xFFE8ECF2.toInt()),
            "l1" to TouchButtons.Button(10, "L1", 0xFFE8ECF2.toInt()),
            "l2" to TouchButtons.Button(8, "L2", 0xFFE8ECF2.toInt()),
            "r1" to TouchButtons.Button(11, "R1", 0xFFE8ECF2.toInt()),
            "r2" to TouchButtons.Button(9, "R2", 0xFFE8ECF2.toInt()),
        ),
        // DuckStation's DigitalController: south, west, select, start, up, down, left, right,
        // east, north, L1, R1, L2, R2, L3, R3 by libretro's bits.
        pad = intArrayOf(14, 15, 0, 3, 4, 6, 7, 5, 13, 12, 10, 11, 8, 9, 1, 2),
    )

    private val PS2 = Info(
        key = "ps2",
        appName = "ARMSX2 Reader",
        appKey = "armsx2-reader",
        mediaPrefix = "armsx2_reader_",
        gameId = Regex("[A-Z]{4}-[0-9]{5}"),
        scriptExample = "SLPM-65555.lua",
        gamePage = PLAYSTATION.gamePage,
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/ps2/index.json",
        yes = 5, no = 6, up = 0, down = 2, left = 3, right = 1,
        pressMs = 100L,
        pickStepMs = 250L,
        touchAll = PLAYSTATION.touchAll,
        touchLeft = PLAYSTATION.touchLeft,
        touchFace = PLAYSTATION.touchFace,
        touchButtons = mapOf(
            "up" to TouchButtons.Button(0, "▲", 0xFFE8ECF2.toInt()),
            "right" to TouchButtons.Button(1, "▶", 0xFFE8ECF2.toInt()),
            "down" to TouchButtons.Button(2, "▼", 0xFFE8ECF2.toInt()),
            "left" to TouchButtons.Button(3, "◀", 0xFFE8ECF2.toInt()),
            "triangle" to TouchButtons.Button(4, "△", 0xFF6EE7A8.toInt()),
            "circle" to TouchButtons.Button(5, "○", 0xFFFF6B6B.toInt()),
            "cross" to TouchButtons.Button(6, "×", 0xFF7DA7FF.toInt()),
            "square" to TouchButtons.Button(7, "□", 0xFFFF8FD8.toInt()),
            "select" to TouchButtons.Button(8, "SELECT", 0xFFE8ECF2.toInt()),
            "start" to TouchButtons.Button(9, "START", 0xFFE8ECF2.toInt()),
            "l1" to TouchButtons.Button(10, "L1", 0xFFE8ECF2.toInt()),
            "l2" to TouchButtons.Button(11, "L2", 0xFFE8ECF2.toInt()),
            "r1" to TouchButtons.Button(12, "R1", 0xFFE8ECF2.toInt()),
            "r2" to TouchButtons.Button(13, "R2", 0xFFE8ECF2.toInt()),
        ),
        // PCSX2's PadDualshock2::Inputs, by libretro's bits as above.
        pad = intArrayOf(6, 7, 8, 9, 0, 2, 3, 1, 5, 4, 10, 12, 11, 13, 14, 15),
    )

    private val VITA = Info(
        key = "psvita",
        appName = "Vita3K Reader",
        appKey = "vita3k-reader",
        mediaPrefix = "vita3k_reader_",
        gameId = Regex("[A-Z]{4}[0-9]{5}"),
        scriptExample = "PCSG00488.lua",
        gamePage = { id -> "https://github.com/Vita3K/compatibility/issues?q=$id" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/vita/index.json",
        yes = 13, no = 14, up = 4, down = 6, left = 7, right = 5,
        pressMs = 80L,
        pickStepMs = 220L,
        touchAll = listOf(
            "up", "down", "left", "right", "select", "l1",
            "triangle", "circle", "cross", "square", "start", "r1",
        ),
        touchLeft = setOf("up", "down", "left", "right", "select", "l1"),
        touchFace = listOf("triangle", "circle", "cross", "square"),
        touchButtons = PLAYSTATION.touchButtons.filterKeys { it != "l2" && it != "r2" } + mapOf(
            "l1" to TouchButtons.Button(8, "L", 0xFFE8ECF2.toInt()),
            "r1" to TouchButtons.Button(9, "R", 0xFFE8ECF2.toInt()),
        ),
        // Vita3K Reader's core has DuckStation's numbers but for L and R; the Vita has no more.
        pad = intArrayOf(14, 15, 0, 3, 4, 6, 7, 5, 13, 12, 8, 9, 10, 11, 1, 2),
    )


    /** R2 skips in the PC engines' cores; in System 4 it turns the mouse wheel forward. */
    private val R2 = mapOf("r2" to TouchButtons.Button(13, "R2", 0xFFE8ECF2.toInt()))

    /**
     * AliceSoft's System 4 games (xsystem4's core): a PC game, played by touch as with a mouse.
     * Its buttons are libretro's bits: A is Enter, B the right button, R holds Ctrl to skip,
     * L and R2 turn the mouse wheel (L opens the backlog).
     */
    private val SYSTEM4 = Info(
        key = "system4",
        appName = "xsystem4",
        appKey = "xsystem4",
        mediaPrefix = "xsystem4_",
        gameId = Regex("[A-Z0-9_]{2,32}"),
        scriptExample = "RANCE01.lua",
        gamePage = { "" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/system4/index.json",
        yes = 8, no = 0, up = 4, down = 5, left = 6, right = 7,
        pressMs = 80L,
        pickStepMs = 220L,
        touchAll = listOf("up", "down", "left", "right", "l", "r", "a", "b", "start", "r2"),
        touchLeft = setOf("up", "down", "left", "right", "l"),
        touchFace = listOf("r", "a", "b", "start"),
        touchButtons = THREE_DS.touchButtons.filterKeys { it in setOf("up", "down", "left", "right", "l", "r", "a", "b", "start") } + R2,
    )

    /**
     * BGI (Ethornell) games (OpenBGI's core): a PC game, played by touch as with a mouse. Its
     * buttons are libretro's bits: B (south) confirms, A (east) cancels, R reads on.
     */
    private val BGI = Info(
        key = "bgi",
        appName = "openbgi",
        appKey = "openbgi",
        mediaPrefix = "openbgi_",
        gameId = Regex("[A-Z0-9_]{2,32}"),
        scriptExample = "SUBARASHIKIHIBI10TH.lua",
        gamePage = { "" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/bgi/index.json",
        yes = 0, no = 8, up = 4, down = 5, left = 6, right = 7,
        pressMs = 80L,
        pickStepMs = 220L,
        touchAll = listOf("up", "down", "left", "right", "r", "b", "a", "start", "r2"),
        touchLeft = setOf("up", "down", "left", "right"),
        touchFace = listOf("r", "b", "a", "start"),
        touchButtons = THREE_DS.touchButtons.filterKeys { it in setOf("up", "down", "left", "right", "r", "a", "b", "start") } + R2,
    )

    /**
     * Lucifen games (the Lucifen core): a PC game, played by touch as with a mouse. Its
     * buttons are libretro's bits: B (south) confirms, A (east) cancels, R2 skips.
     */
    private val LUCIFEN = Info(
        key = "lucifen",
        appName = "lucifen",
        appKey = "lucifen",
        mediaPrefix = "lucifen_",
        gameId = Regex("[A-Z0-9_]{2,32}"),
        scriptExample = "ORE_TUBA.lua",
        gamePage = { "" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/lucifen/index.json",
        yes = 0, no = 8, up = 4, down = 5, left = 6, right = 7,
        pressMs = 80L,
        pickStepMs = 220L,
        touchAll = listOf("up", "down", "left", "right", "r", "b", "a", "start", "r2"),
        touchLeft = setOf("up", "down", "left", "right"),
        touchFace = listOf("r", "b", "a", "start"),
        touchButtons = THREE_DS.touchButtons.filterKeys { it in setOf("up", "down", "left", "right", "r", "a", "b", "start") } + R2,
    )

    /**
     * KiriKiri games (the KiriKiri core): a PC game, played by touch as with a mouse. Its
     * buttons are libretro's bits: B (south) confirms, A (east) is the right mouse button, R2 skips.
     */
    private val KIRIKIRI = Info(
        key = "kirikiri",
        appName = "kirikiri",
        appKey = "kirikiri",
        mediaPrefix = "kirikiri_",
        gameId = Regex("[A-Z0-9_]{2,32}"),
        scriptExample = "MY_GAME.lua",
        gamePage = { "" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/kirikiri/index.json",
        yes = 0, no = 8, up = 4, down = 5, left = 6, right = 7,
        pressMs = 80L,
        pickStepMs = 220L,
        touchAll = listOf("up", "down", "left", "right", "r", "b", "a", "start", "r2"),
        touchLeft = setOf("up", "down", "left", "right"),
        touchFace = listOf("r", "b", "a", "start"),
        touchButtons = THREE_DS.touchButtons.filterKeys { it in setOf("up", "down", "left", "right", "r", "a", "b", "start") } + R2,
    )

    /**
     * NScripter games (the NScripter core): a PC game, played by touch as with a mouse. Its
     * buttons are libretro's bits: B (south) confirms, A (east) is the right mouse button, L and R are
     * the mouse wheel (L opens the backlog), R2 skips.
     */
    private val NSCRIPTER = Info(
        key = "nscripter",
        appName = "nscripter",
        appKey = "nscripter",
        mediaPrefix = "nscripter_",
        gameId = Regex("[A-Z0-9_]{2,32}"),
        scriptExample = "MY_GAME.lua",
        gamePage = { "" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/nscripter/index.json",
        yes = 0, no = 8, up = 4, down = 5, left = 6, right = 7,
        pressMs = 80L,
        pickStepMs = 220L,
        touchAll = listOf("up", "down", "left", "right", "l", "b", "a", "start", "r2"),
        touchLeft = setOf("up", "down", "left", "right"),
        touchFace = listOf("l", "b", "a", "start"),
        touchButtons = THREE_DS.touchButtons.filterKeys { it in setOf("up", "down", "left", "right", "l", "a", "b", "start") } + R2,
    )

    /**
     * CatSystem2 games (the CatSystem2 core): a PC game, played by touch as with a mouse. Its
     * buttons are libretro's bits: B (south) confirms, A (east) is the right mouse button, L and R are
     * the mouse wheel (L opens the backlog), R2 skips.
     */
    private val CATSYSTEM2 = Info(
        key = "catsystem2",
        appName = "catsystem2",
        appKey = "catsystem2",
        mediaPrefix = "catsystem2_",
        gameId = Regex("[A-Z0-9_]{2,32}"),
        scriptExample = "MY_GAME.lua",
        gamePage = { "" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/catsystem2/index.json",
        yes = 0, no = 8, up = 4, down = 5, left = 6, right = 7,
        pressMs = 80L,
        pickStepMs = 220L,
        touchAll = listOf("up", "down", "left", "right", "l", "b", "a", "start", "r2"),
        touchLeft = setOf("up", "down", "left", "right"),
        touchFace = listOf("l", "b", "a", "start"),
        touchButtons = THREE_DS.touchButtons.filterKeys { it in setOf("up", "down", "left", "right", "l", "a", "b", "start") } + R2,
    )

    /**
     * Siglus games (the Siglus core): a PC game, played by touch as with a mouse. Its
     * buttons are libretro's bits: B (south) confirms, A (east) is the right mouse button, L and R are
     * the mouse wheel (L opens the backlog), R2 skips.
     */
    private val SIGLUS = Info(
        key = "siglus",
        appName = "siglus",
        appKey = "siglus",
        mediaPrefix = "siglus_",
        gameId = Regex("[A-Z0-9_]{2,32}"),
        scriptExample = "MY_GAME.lua",
        gamePage = { "" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/siglus/index.json",
        yes = 0, no = 8, up = 4, down = 5, left = 6, right = 7,
        pressMs = 80L,
        pickStepMs = 220L,
        touchAll = listOf("up", "down", "left", "right", "l", "b", "a", "start", "r2"),
        touchLeft = setOf("up", "down", "left", "right"),
        touchFace = listOf("l", "b", "a", "start"),
        touchButtons = THREE_DS.touchButtons.filterKeys { it in setOf("up", "down", "left", "right", "l", "a", "b", "start") } + R2,
    )

    /** The Saturn (Ymir's core): its six face buttons are libretro's B, A, R and Y, X, L; its triggers L2 and R2. */
    private val SATURN = Info(
        key = "saturn",
        appName = "Sega Saturn",
        appKey = "saturn",
        mediaPrefix = "saturn_",
        gameId = Regex("(?=[A-Z-]*[0-9])[A-Z0-9][A-Z0-9-]{3,9}"),
        scriptExample = "T-1234G.lua",
        gamePage = { "" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/saturn/index.json",
        yes = 0, no = 8, up = 4, down = 5, left = 6, right = 7,
        pressMs = 80L,
        pickStepMs = 220L,
        touchAll = listOf("up", "down", "left", "right", "l", "x", "y", "z", "a", "b", "c", "start", "r"),
        touchLeft = setOf("up", "down", "left", "right", "l"),
        touchFace = listOf("y", "c", "b", "a"),
        touchButtons = DREAMCAST.touchButtons + mapOf(
            "a" to TouchButtons.Button(0, "A", 0xFFE8ECF2.toInt()),
            "b" to TouchButtons.Button(8, "B", 0xFFE8ECF2.toInt()),
            "c" to TouchButtons.Button(11, "C", 0xFFE8ECF2.toInt()),
            "x" to TouchButtons.Button(1, "X", 0xFFE8ECF2.toInt()),
            "y" to TouchButtons.Button(9, "Y", 0xFFE8ECF2.toInt()),
            "z" to TouchButtons.Button(10, "Z", 0xFFE8ECF2.toInt()),
        ),
    )

    /**
     * The PC-98 (Neko Project II kai's core): its keys and mouse buttons on libretro's bits, as
     * np2kai/reader/core/input.cpp has them. A finger on the picture is the mouse.
     */
    private val PC98 = Info(
        key = "pc98",
        appName = "PC-98",
        appKey = "pc98",
        mediaPrefix = "pc98_",
        gameId = Regex("[A-Z0-9_]{2,40}"),
        scriptExample = "MY_GAME.lua",
        gamePage = { "" },
        scriptIndexUrl = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/pc98/index.json",
        yes = 8, no = 0, up = 4, down = 5, left = 6, right = 7,
        pressMs = 80L,
        pickStepMs = 220L,
        touchAll = listOf("up", "down", "left", "right", "return", "esc", "space", "right_click"),
        touchLeft = setOf("up", "down", "left", "right"),
        touchFace = listOf("return", "esc", "space", "right_click"),
        touchButtons = THREE_DS.touchButtons.filterKeys { it in setOf("up", "down", "left", "right") } + mapOf(
            "return" to TouchButtons.Button(8, "RETURN", 0xFFE8ECF2.toInt()),
            "esc" to TouchButtons.Button(0, "ESC", 0xFFE8ECF2.toInt()),
            "space" to TouchButtons.Button(9, "SPACE", 0xFFE8ECF2.toInt()),
            "right_click" to TouchButtons.Button(10, "R CLICK", 0xFFE8ECF2.toInt()),
        ),
    )

    private val TABLE = listOf(
        PSP, DREAMCAST, THREE_DS, PLAYSTATION, PS2, VITA, DS,
        SYSTEM4, BGI, LUCIFEN, KIRIKIRI, NSCRIPTER, CATSYSTEM2, SIGLUS, PC98,
    ).associateBy { it.key }

    /** Before a game: any console's ID, so that the reader's screens list every game's script. */
    private val ANY_GAME_ID = Regex(TABLE.values.joinToString("|") { "(?:${it.gameId.pattern})" })

    @Volatile
    private var chosen: Info? = null

    private val current: Info get() = chosen ?: PSP

    /** The standard controller layout, optionally mapped to the core's native bits. */
    internal fun fromManifest(core: CoreStore.Installed): Info {
        val pad = core.pad?.toIntArray()
        fun bit(index: Int) = pad?.get(index) ?: index
        val pattern = core.gameId.ifEmpty { "[A-Za-z0-9_-]+" }
        return Info(
            key = core.key, appName = core.name, appKey = core.id, mediaPrefix = core.id + "_",
            gameId = runCatching { Regex(pattern) }.getOrDefault(Regex("[A-Za-z0-9_-]+")),
            scriptExample = "", gamePage = { "" },
            scriptIndexUrl = GameScriptsActivity.LISTS[core.key]?.let { "${GameScriptsActivity.ROOT}/$it/index.json" }.orEmpty(),
            yes = bit(8), no = bit(0), up = bit(4), down = bit(5), left = bit(6), right = bit(7),
            pressMs = 80L, pickStepMs = 220L,
            touchAll = DS.touchAll, touchLeft = DS.touchLeft, touchFace = DS.touchFace,
            touchButtons = DS.touchButtons.mapValues { (_, button) -> button.copy(code = bit(button.code)) },
            pad = pad,
        )
    }

    /** The console of the game this process plays, by its core's key. */
    fun use(key: String) {
        chosen = TABLE[key] ?: Places.extraCore(key)?.let(::fromManifest) ?: PSP
        ReaderCatalog.forget()
    }

    /** No console, as in a process that plays no game: every console's IDs are game IDs. For tests, which share a process. */
    internal fun useNone() {
        chosen = null
        ReaderCatalog.forget()
    }

    val KEY get() = current.key

    val APP_NAME get() = current.appName
    val APP_KEY get() = current.appKey

    /**
     * What this app's statistics record on the save sync service is named by (its "app"): one
     * name whatever core played, so that the desktop takes it (SharedStats::TakeFromService keeps
     * "reader-home" and "furoshi...") and tells it from the retired reader apps' records. The
     * record stays the install's one file on the service; only its "app" changes.
     */
    const val STATS_APP_KEY = "furoshiki-android"

    val MEDIA_PREFIX get() = current.mediaPrefix
    const val LOG_TAG = "Furoshiki"

    fun log(priority: Int, message: String): Boolean = false

    /**
     * The button that holds the reader's cursor at first: none (-1). A second display is the
     * trackpad without a button, and a player can put the pointer on a button in Controls.
     */
    const val CURSOR_BUTTON_DEFAULT = -1

    val GAME_ID get() = chosen?.gameId ?: ANY_GAME_ID
    const val GAME_ID_UPPER = true
    val SCRIPT_EXAMPLE get() = current.scriptExample
    fun gamePage(id: String): String = current.gamePage(id)
    val SCRIPT_INDEX_URL get() = current.scriptIndexUrl

    val BUTTON_YES get() = current.yes
    val BUTTON_NO get() = current.no
    val BUTTON_UP get() = current.up
    val BUTTON_DOWN get() = current.down
    val BUTTON_LEFT get() = current.left
    val BUTTON_RIGHT get() = current.right
    val BUTTON_PRESS_MS get() = current.pressMs
    val PICK_STEP_MS get() = current.pickStepMs

    const val HAS_NEXT_CHOICE = true
    /** A second display is the reader's unless the console's lower screen goes there. */
    val SECOND_DISPLAY_FREE get() = !TWO_SCREENS
    val TWO_SCREENS get() = current.key == "3ds" || current.key == "nds"
    const val CONSOLE_PAGE = false

    /** The advance button at first: -1, whichever is yes on the console being played. */
    const val ADVANCE_DEFAULT = "-1"
    fun advanceButton(saved: String?): Int = saved?.toIntOrNull()?.takeIf { it >= 0 }?.let { padBit(it) } ?: BUTTON_YES

    /** The core's number for a button given by libretro's bit, which is how this app names them by place. */
    fun padBit(bit: Int): Int = current.pad?.getOrNull(bit) ?: bit

    val TOUCH_ALL get() = current.touchAll
    val TOUCH_LEFT get() = current.touchLeft
    val TOUCH_FACE get() = current.touchFace
    val TOUCH_BUTTONS get() = current.touchButtons

    /** Made-up game IDs the tests use: of the PSP's form, none of a real game. */
    object Test {
        const val GAME = "ULJM99001"
        const val OTHER_GAME = "ULJM99002"
        const val UNKNOWN_GAME = "ULJM99997"
        const val SCRIPT_GAME = "ULJM99999"
        const val OTHER_SCRIPT_GAME = "ULJM99998"
        const val FOREIGN_ID = "0100d7f00fb1a000"
    }
}
