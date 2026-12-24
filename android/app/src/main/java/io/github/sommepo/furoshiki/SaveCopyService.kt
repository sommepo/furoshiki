// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.util.Log

/**
 * Keeps this process running while saves are copied ([SaveFolders.copying]). Android freezes a
 * process some seconds after its last screen is left, and a long copy would stand still. The
 * notification says what is going on. Without this service the copy still runs, but only while
 * the Saves screen is open.
 */
class SaveCopyService : Service() {
    private val main = Handler(Looper.getMainLooper())

    private val watch = object : Runnable {
        override fun run() {
            if (SaveFolders.copying) main.postDelayed(this, 500) else stopSelf()
        }
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        runCatching { goForeground() }.onFailure { Log.w("Furoshiki", "Save copy: no foreground service: $it") }
        main.removeCallbacks(watch)
        watch.run()
        return START_NOT_STICKY
    }

    /** Android 15 ends this kind of service after some hours and ends the app if it does not stop. */
    override fun onTimeout(startId: Int, fgsType: Int) = stopSelf()

    override fun onDestroy() {
        main.removeCallbacks(watch)
        super.onDestroy()
    }

    private fun goForeground() {
        getSystemService(NotificationManager::class.java).createNotificationChannel(
            NotificationChannel(CHANNEL, getString(R.string.save_copy_channel), NotificationManager.IMPORTANCE_LOW)
        )
        // As the launcher's icon does: the app comes back as it was left, with its Saves screen on top.
        val app = packageManager.getLaunchIntentForPackage(packageName)
            ?: Intent(this, SavesActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        val open = PendingIntent.getActivity(this, 0, app, PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
        val notification = Notification.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_furoshiki_30)
            .setContentTitle(getString(R.string.save_copy_running))
            .setContentIntent(open)
            .setOngoing(true)
            .build()
        startForeground(NOTIFICATION, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC)
    }

    companion object {
        private const val CHANNEL = "save_copy"
        private const val NOTIFICATION = 8

        /** Called while a screen of the app is in front: Android refuses it otherwise. */
        fun start(context: Context) {
            runCatching { context.startService(Intent(context, SaveCopyService::class.java)) }
                .onFailure { Log.w("Furoshiki", "Save copy: the service did not start: $it") }
        }
    }
}
