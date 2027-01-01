package io.github.sommepo.furoshiki

import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageInstaller
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.net.Uri
import android.provider.Settings
import android.util.Log
import android.widget.Toast
import androidx.core.content.FileProvider
import io.github.sommepo.furoshiki.reader.Net
import io.github.sommepo.furoshiki.reader.replaceText
import org.json.JSONObject
import java.io.File

/**
 * In-app updater for release builds. Checks the latest GitHub release (`Releases`) at most once
 * per day when the home screen opens (never during gameplay), downloads the APK into the app
 * cache, and installs it via `PackageInstaller` with system confirmation. Requests Android's
 * "install unknown apps" permission when needed.
 *
 * Active only in release builds where `BuildConfig.FUROSHIKI_RELEASE` is non-empty; dev builds
 * use the home server's Files page (`Services.readUpdate`) instead. State is persisted in
 * `files/release.json` as `{checked, tried, release, told}`.
 */
object Updater {
    private const val TAG = "Updater"
    private const val HOUR_MS = 60L * 60 * 1000
    private const val DAY_MS = 24 * HOUR_MS
    const val ACTION_STATUS = "io.github.sommepo.furoshiki.UPDATE_STATUS"

    val enabled: Boolean get() = BuildConfig.FUROSHIKI_RELEASE.isNotEmpty()
    val mine: String get() = BuildConfig.FUROSHIKI_RELEASE

    private fun stateFile(context: Context) = File(context.filesDir, "release.json")

    fun state(context: Context): JSONObject =
        runCatching { JSONObject(stateFile(context).readText()) }.getOrDefault(JSONObject())

    private fun save(context: Context, state: JSONObject) {
        stateFile(context).replaceText(state.toString())
    }

    /** The release found last, when it is newer than this build. */
    fun available(context: Context): Releases.Release? {
        val release = state(context).optJSONObject("release")?.let { Releases.Release.fromJson(it) } ?: return null
        return release.takeIf { Releases.newer(it.version, mine) }
    }

    /** For the Settings page's Update row: `{mine, version, newer, checked}`, or "" in a build that is no release. */
    fun row(context: Context): String {
        if (!enabled) return ""
        val state = state(context)
        val release = state.optJSONObject("release")?.let { Releases.Release.fromJson(it) }
        return JSONObject().put("mine", mine).put("version", release?.version.orEmpty())
            .put("newer", release != null && Releases.newer(release.version, mine))
            .put("checked", state.optLong("checked", 0)).toString()
    }

    fun online(context: Context): Boolean {
        val manager = context.getSystemService(ConnectivityManager::class.java) ?: return false
        val capabilities = manager.getNetworkCapabilities(manager.activeNetwork) ?: return false
        return capabilities.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET)
    }

    /** Whether the once-a-day check is due. */
    fun due(context: Context, now: Long = System.currentTimeMillis()): Boolean {
        if (!enabled) return false
        val state = state(context)
        val checked = state.optLong("checked", 0)
        val tried = state.optLong("tried", 0)
        return (now - checked >= DAY_MS || now < checked) && (now - tried >= HOUR_MS || now < tried)
    }

    /**
     * Fetches the latest release from GitHub. Must be called off the main thread. Returns the
     * newer release or null if up to date, or a failure if offline or unreachable (silent during
     * automatic checks). Failed checks are retried after at least one hour.
     */
    fun check(context: Context): Result<Releases.Release?> {
        if (!enabled) return Result.success(null)
        if (!online(context)) return Result.failure(IllegalStateException("offline"))
        save(context, state(context).put("tried", System.currentTimeMillis()))
        return runCatching {
            val release = Releases.parse(get(Releases.LATEST))
            val state = state(context).put("checked", System.currentTimeMillis())
            if (release != null) state.put("release", release.toJson()) else state.remove("release")
            save(context, state)
            val newer = release?.takeIf { Releases.newer(it.version, mine) }
            // An APK downloaded for a release that is no longer newer (it was installed) is let go.
            if (newer == null) cache(context).deleteRecursively()
            newer
        }.onFailure { Log.i(TAG, "no answer from GitHub: ${it.message}") }
    }

    /** Whether the page has already said that [release] is out (said once a release). */
    fun told(context: Context, release: Releases.Release): Boolean = state(context).optString("told") == release.tag

    fun markTold(context: Context, release: Releases.Release) = save(context, state(context).put("told", release.tag))

    private val AGENT = mapOf("User-Agent" to "Furoshiki-Android")

    private fun get(address: String): String =
        Net.text(address, AGENT + ("Accept" to "application/vnd.github+json"), connectMs = 6000, readMs = 15000)

    private fun cache(context: Context) = File(context.cacheDir, "update")

    /** Whether Android lets Furoshiki install apps; when not, [askToInstall] opens the switch for it. */
    fun mayInstall(context: Context): Boolean = context.packageManager.canRequestPackageInstalls()

    fun askToInstall(context: Context) {
        context.startActivity(Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:${context.packageName}"))
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }

    /**
     * Downloads [release]'s APK into the cache (kept there: a second try does not fetch it again),
     * checks it is this app's package, and hands it to `PackageInstaller`. Never on the main thread.
     * [progress] is told each percent.
     */
    fun install(context: Context, release: Releases.Release, progress: (Int) -> Unit) {
        val folder = cache(context).apply { mkdirs() }
        val apk = File(folder, "Furoshiki-${release.version}-android.apk")
        if (!apk.isFile || (release.size > 0 && apk.length() != release.size)) {
            folder.listFiles()?.forEach { it.delete() }
            download(release, File(folder, apk.name + ".part"), progress).renameTo(apk) || error("could not keep the download")
        }
        val archive = context.packageManager.getPackageArchiveInfo(apk.path, 0)
        if (archive?.packageName != context.packageName) {
            apk.delete()
            error("the download is not Furoshiki")
        }
        // Android was asked before and never answered: some makers' versions do not open the window
        // that a session asks for. The file goes to the device's own installer instead.
        if (unanswered) {
            unanswered = false
            Log.i(TAG, "no answer to the last session: the file is opened instead")
            openFile(context, apk)
            return
        }
        val installer = context.packageManager.packageInstaller
        val params = PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL)
            .apply { setAppPackageName(context.packageName); setSize(apk.length()) }
        val id = installer.createSession(params)
        installer.openSession(id).use { session ->
            session.openWrite("furoshiki.apk", 0, apk.length()).use { out ->
                apk.inputStream().use { it.copyTo(out) }
                session.fsync(out)
            }
            val status = PendingIntent.getBroadcast(context, id,
                Intent(context, UpdateReceiver::class.java).setAction(ACTION_STATUS),
                PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_MUTABLE)
            unanswered = true
            session.commit(status.intentSender)
            Log.i(TAG, "${release.version} handed to Android")
        }
    }

    /** Set from the moment Android is asked to install until it says how that went ([UpdateReceiver]). */
    @Volatile internal var unanswered = false

    /** The downloaded update, or null. */
    internal fun downloaded(context: Context): File? =
        cache(context).listFiles()?.firstOrNull { it.name.endsWith(".apk") }

    /** Opens [apk] with the device's own installer, as a file manager does. */
    internal fun openFile(context: Context, apk: File) {
        val uri = FileProvider.getUriForFile(context, "${context.packageName}.reader.files", apk)
        context.startActivity(Intent(Intent.ACTION_VIEW).setDataAndType(uri, "application/vnd.android.package-archive")
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_GRANT_READ_URI_PERMISSION))
    }

    private fun download(release: Releases.Release, into: File, progress: (Int) -> Unit): File {
        var said = -1
        Net.download(release.apk, into, headers = AGENT) { got, whole ->
            val total = if (whole > 0) whole else release.size
            if (total > 0) {
                val percent = (got * 100 / total).toInt()
                // Each percent: the page's message goes after three seconds, and on a slow
                // connection a tenth of the file takes far longer.
                if (percent != said) { said = percent; progress(percent) }
            }
        }
        if (release.size > 0 && into.length() != release.size) {
            into.delete()
            error("the download was cut short")
        }
        return into
    }
}

/** Handles `PackageInstaller` callbacks, launching confirmation intents and showing error toasts. */
class UpdateReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        val status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE)
        Log.i("Updater", "Android's answer: $status")
        if (status != PackageInstaller.STATUS_PENDING_USER_ACTION) Updater.unanswered = false
        when (status) {
            PackageInstaller.STATUS_PENDING_USER_ACTION -> {
                @Suppress("DEPRECATION")
                val confirm = intent.getParcelableExtra<Intent>(Intent.EXTRA_INTENT) ?: return
                runCatching { context.startActivity(confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) }
                    .onFailure {
                        Log.w("Updater", "could not ask to install: ${it.message}")
                        runCatching { Updater.downloaded(context)?.let { apk -> Updater.openFile(context, apk) } }
                            .onFailure { e -> Log.w("Updater", "could not open the file: ${e.message}") }
                    }
            }
            PackageInstaller.STATUS_SUCCESS -> Unit // App is replaced; no further action needed.
            PackageInstaller.STATUS_FAILURE_ABORTED -> Unit // Installation cancelled at confirmation prompt.
            else -> {
                val message = intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE).orEmpty()
                Log.w("Updater", "install failed ($status): $message")
                // The section's title, as the settings page has it (front.js, ABOUT_TITLE).
                var section = "About"
                val said = if (status == PackageInstaller.STATUS_FAILURE_CONFLICT || status == PackageInstaller.STATUS_FAILURE_INCOMPATIBLE)
                    "Couldn't install the update: this copy of Furoshiki was signed differently. Install the new version by hand."
                else "Couldn't install the update. Try again from Settings › $section."
                Toast.makeText(context, said, Toast.LENGTH_LONG).show()
            }
        }
    }
}
