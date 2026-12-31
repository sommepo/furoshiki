// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.os.Handler
import android.os.Looper
import io.github.sommepo.furoshiki.reader.NativeLogic
import java.io.File
import kotlin.concurrent.thread

/**
 * A game's guide from VN Guide, as on the desktop (home/src/vn_guides.h); shared/guides/vn_guide.h
 * has the rules. Nothing is fetched until the guide is opened. Its files and the place in it are kept
 * by the game's VNDB entry, so it works without a network afterwards. A file older than a day is
 * fetched again when the guide is opened. Main thread, but for the fetching.
 */
class VnGuides(context: Context, gameId: String) {
    data class Route(val id: String, val title: String, val after: String)
    data class Step(val text: String, val note: String)

    private val main = Handler(Looper.getMainLooper())
    private val vndb = Covers.recordOf(context, gameId).second
    private val slug = if (vndb.isEmpty()) "" else runCatching {
        NativeLogic.guideSlug(context.assets.open("front/vn_guides.json").bufferedReader().use { it.readText() }, vndb)
    }.getOrDefault("")
    private val folder = File(context.filesDir, "guides/$vndb")
    private val placeFile = File(folder, "place.json")

    /** Called when there is something else to show. */
    var changed: () -> Unit = {}

    /** Whether VN Guide has a finished guide for the game. */
    val offered: Boolean get() = slug.isNotEmpty()

    /** Whether a route was ever chosen or begun. */
    val begun: Boolean get() = place.isNotEmpty()

    /** The release the guide was written for; empty: not said. */
    var edition = ""
        private set
    var routes: List<Route> = emptyList()
        private set
    var steps: List<Step> = emptyList()
        private set

    /** How many steps of the route are done. */
    var done = 0
        private set
    var failed = false
        private set

    private var place = if (offered) read(placeFile) else ""
    private var guideText = ""
    private var routeText = ""
    private val fetching = HashSet<String>()

    val route: String get() = if (routes.isEmpty()) "" else NativeLogic.guideRouteIn(place, guideText)
    val routeTitle: String get() = routes.firstOrNull { it.id == route }?.title.orEmpty()
    val page: String get() = NativeLogic.guidePage(slug)

    fun open() {
        if (!offered) return
        failed = false
        if (routes.isEmpty()) load()
        fetch(NativeLogic.guidePath(slug), "guide.json") { NativeLogic.guideRead(it) != null }
        openRoute()
    }

    /** Goes [by] steps on, or back. */
    fun move(by: Int) {
        if (steps.isNotEmpty()) keep(NativeLogic.guideWithDone(place, route, routeText, done + by))
    }

    /** Presses step [index]: the steps are done in order, so it and those after it are unchecked, or it and those before it checked. */
    fun press(index: Int) = move((if (index < done) index else index + 1) - done)

    fun setRoute(id: String) {
        failed = false
        keep(NativeLogic.guideWithRoute(place, id))
        openRoute()
    }

    /** The steps done of route [id] and how many it has, or null while it was not opened. */
    fun progress(id: String): Pair<Int, Int>? {
        val text = read(File(folder, routeFile(id)))
        val total = NativeLogic.guideSteps(text).size / 2
        return if (total == 0) null else NativeLogic.guideDone(place, id, text) to total
    }

    private fun routeFile(id: String) = NativeLogic.guideRoutePath(slug, id).substringAfterLast('/')

    private fun read(file: File) = runCatching { file.readText() }.getOrDefault("")

    /** Reads the files that are kept. */
    private fun load() {
        guideText = read(File(folder, "guide.json"))
        val guide = NativeLogic.guideRead(guideText)
        edition = guide?.get(1).orEmpty()
        routes = guide?.drop(2)?.chunked(3) { Route(it[0], it[1], it[2]) }.orEmpty()
        routeText = if (routes.isEmpty()) "" else read(File(folder, routeFile(route)))
        steps = NativeLogic.guideSteps(routeText).toList().chunked(2) { Step(it[0], it[1]) }
        done = if (steps.isEmpty()) 0 else NativeLogic.guideDone(place, route, routeText)
    }

    private fun openRoute() {
        val id = route
        if (id.isNotEmpty()) fetch(NativeLogic.guideRoutePath(slug, id), routeFile(id)) { NativeLogic.guideSteps(it).isNotEmpty() }
    }

    private fun keep(now: String) {
        place = now
        if (!write(placeFile, now)) android.util.Log.w("VnGuides", "the place in the guide could not be saved")
        load()
        changed()
    }

    /** Written beside the file first, so that a file cut short never takes its place. */
    private fun write(file: File, text: String): Boolean = runCatching {
        folder.mkdirs()
        val fresh = File(folder, file.name + ".new")
        fresh.writeText(text)
        fresh.renameTo(file)
    }.getOrDefault(false)

    /** A file that is no guide leaves the one that is kept, as no answer does. */
    private fun fetch(path: String, name: String, good: (String) -> Boolean) {
        val file = File(folder, name)
        if (name in fetching || file.isFile && System.currentTimeMillis() - file.lastModified() < FRESH_MS) return
        fetching += name
        thread(name = "Guide") {
            val text = runCatching { Http.get(NativeLogic.guideBase() + path) }
                .onFailure { android.util.Log.w("VnGuides", "$name was not fetched", it) }.getOrDefault("")
            val taken = good(text) && write(file, text)
            main.post {
                fetching -= name
                if (taken) {
                    load()
                    openRoute()
                } else {
                    failed = true
                }
                changed()
            }
        }
    }

    private companion object {
        const val FRESH_MS = 24 * 60 * 60 * 1000L
    }
}
