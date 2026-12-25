// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.content.Context
import android.net.ConnectivityManager
import android.net.NetworkCapabilities

/**
 * Whether the app may download what the user has not asked for: scripts and box art for games it
 * finds. Not on mobile data, nor on a connection Android counts as limited, such as a phone's
 * hotspot. What the user asks for is downloaded on any connection.
 */
object UnaskedDownloads {
    fun allowed(context: Context): Boolean {
        val manager = context.getSystemService(ConnectivityManager::class.java) ?: return false
        val now = runCatching { manager.getNetworkCapabilities(manager.activeNetwork) }.getOrNull() ?: return false
        return allowed(
            cellular = now.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR),
            vpn = now.hasTransport(NetworkCapabilities.TRANSPORT_VPN),
            unmetered = now.hasCapability(NetworkCapabilities.NET_CAPABILITY_NOT_METERED),
        )
    }

    /**
     * A VPN counts as limited unless its app says otherwise, whatever it runs over, so only the
     * mobile network under it (which it reports as its own) is a reason not to download.
     */
    internal fun allowed(cellular: Boolean, vpn: Boolean, unmetered: Boolean): Boolean = !cellular && (vpn || unmetered)
}
