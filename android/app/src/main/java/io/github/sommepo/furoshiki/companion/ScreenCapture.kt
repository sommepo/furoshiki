// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.companion

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.graphics.Bitmap
import android.graphics.PixelFormat
import android.graphics.Rect
import android.graphics.drawable.Icon
import android.hardware.display.DisplayManager
import android.hardware.display.VirtualDisplay
import android.media.ImageReader
import android.media.projection.MediaProjection
import android.media.projection.MediaProjectionManager
import android.os.Build
import android.os.Handler
import android.os.HandlerThread
import android.os.IBinder
import android.os.Looper
import android.util.Log
import android.view.Display
import android.view.WindowManager
import io.github.sommepo.furoshiki.R
import io.github.sommepo.furoshiki.ocr.OcrFrames

/**
 * The screen another app's game is on, captured (MediaProjection) for OCR and for cards' pictures:
 * the device's main display, where the companion starts the game, while Furoshiki stands on the
 * second one ([CompanionActivity]). Android asks the player first, each time a capture begins.
 *
 * A foreground service, as Android wants of a capture; it runs in the game's process, beside the
 * reading session, and [frames] is how the rest of that process reads the screen.
 */
class ScreenCapture : Service() {
    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) {
            stop(this)
            return START_NOT_STICKY
        }
        val result = intent?.getIntExtra(EXTRA_RESULT, 0) ?: 0
        val data: Intent? = if (Build.VERSION.SDK_INT >= 33) intent?.getParcelableExtra(EXTRA_DATA, Intent::class.java)
        else @Suppress("DEPRECATION") intent?.getParcelableExtra(EXTRA_DATA)
        goForeground()
        if (data == null) {
            stopSelf()
            return START_NOT_STICKY
        }
        val manager = getSystemService(MediaProjectionManager::class.java)
        val projection = runCatching { manager.getMediaProjection(result, data) }.getOrNull()
        if (projection == null) {
            Log.w("Furoshiki", "Companion: no screen capture")
            stopSelf()
            return START_NOT_STICKY
        }
        frames.begin(this, projection)
        return START_NOT_STICKY
    }

    override fun onDestroy() {
        frames.end()
        super.onDestroy()
    }

    private fun goForeground() {
        val notifications = getSystemService(NotificationManager::class.java)
        notifications.createNotificationChannel(
            NotificationChannel(CHANNEL, getString(R.string.companion_channel), NotificationManager.IMPORTANCE_LOW)
        )
        val open = PendingIntent.getActivity(
            this, 0,
            Intent(this, CompanionActivity::class.java).putExtra(CompanionActivity.EXTRA_NOTIFICATION, true).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT
        )
        val stop = PendingIntent.getService(
            this, 0, Intent(this, ScreenCapture::class.java).setAction(ACTION_STOP), PendingIntent.FLAG_IMMUTABLE
        )
        val notification = Notification.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_furoshiki_30)
            .setContentTitle(getString(R.string.companion_capturing))
            .setContentIntent(open)
            .addAction(Notification.Action.Builder(Icon.createWithResource(this, R.drawable.ic_furoshiki_30), getString(R.string.companion_stop), stop).build())
            .setOngoing(true)
            .build()
        if (Build.VERSION.SDK_INT >= 29) startForeground(NOTIFICATION, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION)
        else startForeground(NOTIFICATION, notification)
    }

    /** The captured screen as OCR reads it: the newest frame, copied when asked for. */
    class Frames : OcrFrames {
        private val main = Handler(Looper.getMainLooper())
        private var thread: HandlerThread? = null
        private var projection: MediaProjection? = null
        private var display: VirtualDisplay? = null
        private var reader: ImageReader? = null

        /** The size the screen is captured at. */
        @Volatile
        private var liveWidth = 0

        @Volatile
        private var liveHeight = 0

        /**
         * One display: the game's picture from just before Furoshiki's page covered it. While it is
         * set, everything that asks for the screen gets this picture and its size: the screen itself
         * shows the page then, and may even be held the other way round.
         */
        @Volatile
        var held: Bitmap? = null

        override val width: Int get() = held?.width ?: liveWidth

        override val height: Int get() = held?.height ?: liveHeight

        /** Called on the main thread when the capture has begun (true) or has ended (false). */
        var onChanged: ((Boolean) -> Unit)? = null

        val capturing: Boolean get() = reader != null

        private var displays: DisplayManager? = null
        private val turns = object : DisplayManager.DisplayListener {
            override fun onDisplayAdded(id: Int) {}
            override fun onDisplayRemoved(id: Int) {}
            override fun onDisplayChanged(id: Int) {
                if (id == Display.DEFAULT_DISPLAY) follow()
            }
        }

        /** A window context on the main display (Android 11 and later): it knows how that display is held. */
        private var mainWindow: Context? = null
        private val mainTurns = object : android.content.ComponentCallbacks {
            override fun onConfigurationChanged(config: android.content.res.Configuration) = follow()
            @Deprecated("Deprecated in Java")
            override fun onLowMemory() {}
        }

        /** The size to capture the main display at, as it is held now. */
        private fun sizeOf(screen: Display): android.util.Size {
            // The main display as it is held (the Thor's upper one: 1920 by 1080). Its mode is its
            // own; its metrics, asked from a process whose window is on the second display, were
            // the second display's on the Thor.
            // Its rotation too may be the second display's there, so which way it is held comes from
            // a window context on the main display itself.
            val mode = screen.mode
            val bounds = mainWindow?.getSystemService(WindowManager::class.java)?.takeIf { Build.VERSION.SDK_INT >= 30 }?.maximumWindowMetrics?.bounds
            val turned = if (bounds != null) (bounds.width() > bounds.height()) != (mode.physicalWidth > mode.physicalHeight)
            else screen.rotation == android.view.Surface.ROTATION_90 || screen.rotation == android.view.Surface.ROTATION_270
            val across = if (turned) mode.physicalHeight else mode.physicalWidth
            val down = if (turned) mode.physicalWidth else mode.physicalHeight
            // No larger than OCR needs.
            val scale = minOf(1f, CAPTURE_WIDTH.toFloat() / maxOf(across, down))
            val w = (across * scale).toInt().coerceAtLeast(2) and 1.inv()
            val h = (down * scale).toInt().coerceAtLeast(2) and 1.inv()
            return android.util.Size(w, h)
        }

        /** The screen was turned or changed its mode: captured at its new shape, not squeezed into the old. */
        private fun follow() {
            val screen = displays?.getDisplay(Display.DEFAULT_DISPLAY) ?: return
            val shown = display ?: return
            val old = reader ?: return
            val size = sizeOf(screen)
            if (size.width == liveWidth && size.height == liveHeight) return
            val images = ImageReader.newInstance(size.width, size.height, PixelFormat.RGBA_8888, 2)
            shown.resize(size.width, size.height, density)
            shown.surface = images.surface
            reader = images
            liveWidth = size.width
            liveHeight = size.height
            // After the reads that still have the old one (they run on this thread).
            thread?.let { worker -> Handler(worker.looper).post { runCatching { old.close() }; kept = null } }
            Log.i("Furoshiki", "Companion: the screen turned, captured at ${size.width}x${size.height}")
        }

        private var density = 0

        fun begin(context: Context, projection: MediaProjection) {
            end()
            val manager = context.applicationContext.getSystemService(DisplayManager::class.java)
            val screen = manager.getDisplay(Display.DEFAULT_DISPLAY)
            if (Build.VERSION.SDK_INT >= 30) {
                mainWindow = context.applicationContext.createDisplayContext(screen)
                    .createWindowContext(WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY, null)
                    .also { it.registerComponentCallbacks(mainTurns) }
            }
            val size = sizeOf(screen)
            val w = size.width
            val h = size.height
            density = context.resources.displayMetrics.densityDpi
            displays = manager
            manager.registerDisplayListener(turns, main)
            val worker = HandlerThread("ScreenCapture").also { it.start() }
            val handler = Handler(worker.looper)
            val images = ImageReader.newInstance(w, h, PixelFormat.RGBA_8888, 2)
            projection.registerCallback(object : MediaProjection.Callback() {
                override fun onStop() {
                    main.post {
                        // Ended by Android or its own notice: the service goes with it. A capture that
                        // was replaced by a newer one has nothing left to end.
                        if (this@Frames.projection === projection) stop(context)
                    }
                }
            }, handler)
            this.projection = projection
            thread = worker
            reader = images
            liveWidth = w
            liveHeight = h
            display = projection.createVirtualDisplay(
                "Furoshiki companion", w, h, density,
                DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR, images.surface, null, handler
            )
            Log.i("Furoshiki", "Companion: capturing the screen at ${w}x$h (mode ${screen.mode.physicalWidth}x${screen.mode.physicalHeight}, rotation ${screen.rotation})")
            main.post { onChanged?.invoke(true) }
        }

        fun end() {
            val was = reader != null
            displays?.unregisterDisplayListener(turns)
            displays = null
            mainWindow?.unregisterComponentCallbacks(mainTurns)
            mainWindow = null
            runCatching { display?.release() }
            runCatching { reader?.close() }
            runCatching { projection?.stop() }
            thread?.quitSafely()
            display = null
            reader = null
            projection = null
            thread = null
            held = null
            liveWidth = 0
            liveHeight = 0
            if (was) main.post { onChanged?.invoke(false) }
        }

        override fun picture(): Rect? = if (width > 0 && height > 0) Rect(0, 0, width, height) else null

        override fun copy(maxWidth: Int, done: (Bitmap?) -> Unit) {
            val images = reader
            val worker = thread
            if (images == null || worker == null) {
                done(null)
                return
            }
            val still = held
            Handler(worker.looper).post {
                val bitmap = runCatching { if (still != null) sized(still, maxWidth) else latest(images, maxWidth) }.getOrNull()
                main.post { done(bitmap) }
            }
        }

        /** The newest frame, without the rows' padding, at most [maxWidth] wide. */
        private var kept: Bitmap? = null

        private fun latest(images: ImageReader, maxWidth: Int): Bitmap? {
            val image = images.acquireLatestImage()
            if (image != null) {
                image.use {
                    val plane = it.planes[0]
                    val pixelStride = plane.pixelStride
                    val padded = plane.rowStride / pixelStride
                    val full = Bitmap.createBitmap(padded, it.height, Bitmap.Config.ARGB_8888)
                    full.copyPixelsFromBuffer(plane.buffer)
                    val exact = if (padded == it.width) full else Bitmap.createBitmap(full, 0, 0, it.width, it.height).also { full.recycle() }
                    kept?.recycle()
                    kept = exact
                }
            }
            // The screen has not changed since the last frame: that frame is still what it shows.
            return kept?.let { sized(it, maxWidth) }
        }

        /** A copy of [frame], at most [maxWidth] wide. */
        private fun sized(frame: Bitmap, maxWidth: Int): Bitmap {
            val scale = minOf(1f, maxWidth.toFloat() / frame.width)
            return if (scale >= 1f) frame.copy(Bitmap.Config.ARGB_8888, false)
            else Bitmap.createScaledBitmap(frame, (frame.width * scale).toInt().coerceAtLeast(1), (frame.height * scale).toInt().coerceAtLeast(1), true)
        }
    }

    companion object {
        const val EXTRA_RESULT = "result"
        const val EXTRA_DATA = "data"
        private const val ACTION_STOP = "io.github.sommepo.furoshiki.STOP_READING"
        private const val CHANNEL = "companion"
        private const val NOTIFICATION = 7
        private const val CAPTURE_WIDTH = 1920

        /** The one capture of this process. */
        val frames = Frames()

        fun start(context: Context, result: Int, data: Intent) {
            context.startForegroundService(
                Intent(context, ScreenCapture::class.java).putExtra(EXTRA_RESULT, result).putExtra(EXTRA_DATA, data)
            )
        }

        fun stop(context: Context) {
            frames.end()
            context.stopService(Intent(context, ScreenCapture::class.java))
        }
    }
}
