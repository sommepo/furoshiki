// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.pm.ApplicationInfo
import android.content.pm.PackageManager
import android.content.pm.ResolveInfo
import android.graphics.Bitmap
import android.graphics.Canvas
import java.io.File
import java.util.concurrent.Executors
import org.json.JSONArray
import org.json.JSONObject

/**
 * The other apps, for the Apps page and the second display (appsPage in front.js, away.js): read from
 * Android once and again only when an app was installed, updated or removed, with their icons as
 * files, the ones the user pinned and when each was last opened from here.
 */
object AppList {
    private const val PREFS = "apps"
    private const val PINS = "pins"
    private const val USED = "used"

    /** Side of an icon's file, in pixels: 36 dp on the densest displays in use. */
    private const val ICON = 128

    private class App(val label: String, val name: String, val activity: String, val game: Boolean, val icon: File) {
        val id get() = "$name/$activity"
    }

    private var kept: List<App> = emptyList()
    private var stamp = ""
    private val drawing = Executors.newSingleThreadExecutor()

    /** `[{label, package, activity, game, icon, pinned, used}]` by name; `pinned` and `used` are times, 0 where not. */
    fun of(context: Context): JSONArray {
        val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        val pins = times(prefs.getString(PINS, null))
        val used = times(prefs.getString(USED, null))
        val list = JSONArray()
        for (app in read(context)) {
            list.put(
                JSONObject().put("label", app.label).put("package", app.name).put("activity", app.activity).put("game", app.game)
                    .put("icon", if (app.icon.isFile) app.icon.path else "")
                    .put("pinned", pins.optLong(app.id)).put("used", used.optLong(app.id))
            )
        }
        return list
    }

    private fun times(text: String?) = runCatching { JSONObject(text.orEmpty()) }.getOrDefault(JSONObject())

    @Synchronized
    private fun read(context: Context): List<App> {
        val packages = context.packageManager
        // Android counts every change of the installed apps; the names also follow the language.
        val now = "${packages.getChangedPackages(0)?.sequenceNumber ?: 0} ${context.resources.configuration.locales.toLanguageTags()}"
        if (kept.isNotEmpty() && now == stamp) return kept
        val launcher = Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER)
        val folder = File(context.cacheDir, "app-icons").apply { mkdirs() }
        val found = packages.queryIntentActivities(launcher, 0).filter { it.activityInfo.packageName != context.packageName }
        val missing = ArrayList<Pair<ResolveInfo, File>>()
        kept = found.map { one ->
            val info = one.activityInfo
            val version = runCatching { packages.getPackageInfo(info.packageName, 0).lastUpdateTime }.getOrDefault(0L)
            val icon = File(folder, "${info.packageName}-${info.name.hashCode().toUInt()}-$version.png")
            if (!icon.isFile) missing += one to icon
            App(one.loadLabel(packages).toString(), info.packageName, info.name, isGame(info.applicationInfo?.category ?: -1, info.applicationInfo?.flags ?: 0), icon)
        }.sortedWith(compareBy(java.text.Collator.getInstance()) { it.label })
        stamp = now
        if (missing.isNotEmpty()) drawing.execute { draw(packages, missing, folder, kept.map { it.icon.name }.toSet()) }
        return kept
    }

    /** Draws the icons that have no file yet, and removes those of apps that are gone or updated. */
    private fun draw(packages: PackageManager, missing: List<Pair<ResolveInfo, File>>, folder: File, wanted: Set<String>) {
        for ((one, file) in missing) runCatching {
            val picture = one.loadIcon(packages) ?: return@runCatching
            val bitmap = Bitmap.createBitmap(ICON, ICON, Bitmap.Config.ARGB_8888)
            picture.setBounds(0, 0, ICON, ICON)
            picture.draw(Canvas(bitmap))
            val part = File(folder, file.name + ".part")
            part.outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
            bitmap.recycle()
            part.renameTo(file)
        }
        folder.listFiles().orEmpty().filter { it.name !in wanted }.forEach { it.delete() }
        HomeActivity.front?.appsChanged()
        LowerActivity.live?.appsChanged()
    }

    /** Whether Android marks an app as a game: its category, or the flag older apps set. */
    @Suppress("DEPRECATION")
    fun isGame(category: Int, flags: Int): Boolean =
        category == ApplicationInfo.CATEGORY_GAME || flags and ApplicationInfo.FLAG_IS_GAME != 0

    /** Keeps an app (`package/activity`) at the top of the list, or no longer. */
    fun pin(context: Context, id: String, on: Boolean) = keep(context, PINS, id, on)

    private fun keep(context: Context, key: String, id: String, on: Boolean) {
        val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        val all = times(prefs.getString(key, null))
        if (on) all.put(id, System.currentTimeMillis()) else all.remove(id)
        prefs.edit().putString(key, all.toString()).apply()
    }

    /** Opens an app: on the second display where [below], else on the first, wherever it was asked for. */
    fun open(context: Context, name: String, activity: String, below: Boolean = false) {
        keep(context, USED, "$name/$activity", true)
        val intent = Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER)
            .setComponent(ComponentName(name, activity))
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_RESET_TASK_IF_NEEDED)
        val second = Displays.second(context)
        if (second == null || !Displays.start(context, intent, if (below) second else Displays.FIRST)) {
            runCatching { context.startActivity(intent) }
        }
    }
}
