package io.github.sommepo.furoshiki

import io.github.sommepo.furoshiki.reader.NativeLogic
import org.json.JSONObject

/**
 * What the in-app updater (`Updater`) reads from GitHub, kept apart from Android so the JVM tests
 * can reach it: the latest release's JSON and the comparison of two release versions.
 *
 * A published build knows the release it was made for (`BuildConfig.FUROSHIKI_RELEASE`, given by
 * `tools/publish/furoshiki-release.sh` as `-PfuroshikiRelease=<version>`), and that is what is
 * compared with the release's tag: the app's own versionName is a different count (app 0.5.7
 * shipped as v0.2.5) and is never compared with a tag.
 */
object Releases {
    const val REPOSITORY = "sommepo/furoshiki"
    const val LATEST = "https://api.github.com/repos/$REPOSITORY/releases/latest"

    /** One release: its tag ("v0.2.6"), the version in it ("0.2.6"), the APK's address and size, its page. */
    data class Release(val tag: String, val version: String, val apk: String, val size: Long, val page: String, val notes: String) {
        fun toJson(): JSONObject = JSONObject().put("tag", tag).put("version", version).put("apk", apk)
            .put("size", size).put("page", page).put("notes", notes)

        companion object {
            fun fromJson(json: JSONObject): Release? {
                val version = json.optString("version")
                val apk = json.optString("apk")
                if (version.isEmpty() || apk.isEmpty()) return null
                return Release(json.optString("tag"), version, apk, json.optLong("size", 0), json.optString("page"), json.optString("notes"))
            }
        }
    }

    /** The version a tag names: "v0.2.6" and "0.2.6" are both 0.2.6. */
    fun versionOf(tag: String): String = tag.trim().removePrefix("v").removePrefix("V")

    /** The APK a release carries for Android: `Furoshiki-<version>-android.apk`, else any one `.apk`. */
    private val APK = Regex("""^Furoshiki-.+-android\.apk$""")

    /**
     * The release in GitHub's answer to `releases/latest`, or null when it is not one this app can
     * install: a draft, a pre-release, or one without an Android APK among its assets.
     */
    fun parse(json: String): Release? {
        val release = runCatching { JSONObject(json) }.getOrNull() ?: return null
        if (release.optBoolean("draft") || release.optBoolean("prerelease")) return null
        val tag = release.optString("tag_name")
        if (tag.isEmpty()) return null
        val assets = release.optJSONArray("assets") ?: return null
        var chosen: JSONObject? = null
        for (i in 0 until assets.length()) {
            val asset = assets.optJSONObject(i) ?: continue
            val name = asset.optString("name")
            if (APK.matches(name)) { chosen = asset; break }
            if (chosen == null && name.endsWith(".apk")) chosen = asset
        }
        val apk = chosen?.optString("browser_download_url").orEmpty()
        if (!apk.startsWith("https://")) return null
        return Release(tag, versionOf(tag), apk, chosen!!.optLong("size", 0), release.optString("html_url"), release.optString("body"))
    }

    /**
     * Whether release version [there] is newer than [here], as the cores' versions are compared. An
     * empty [here] (a build that is no release) is never offered one.
     */
    fun newer(there: String, here: String): Boolean = NativeLogic.newerVersion(there, here)
}
