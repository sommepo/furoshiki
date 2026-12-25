package io.github.sommepo.furoshiki

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** On which connections the app downloads what nobody asked for (UnaskedDownloads.kt). */
class UnaskedDownloadsTest {
    @Test fun wifiOnly() {
        assertTrue(UnaskedDownloads.allowed(cellular = false, vpn = false, unmetered = true))
        assertFalse("a hotspot", UnaskedDownloads.allowed(cellular = false, vpn = false, unmetered = false))
        assertFalse("mobile data", UnaskedDownloads.allowed(cellular = true, vpn = false, unmetered = false))
        assertFalse("mobile data without a limit", UnaskedDownloads.allowed(cellular = true, vpn = false, unmetered = true))
    }

    @Test fun aVpnIsJudgedByTheNetworkUnderIt() {
        assertTrue(UnaskedDownloads.allowed(cellular = false, vpn = true, unmetered = false))
        assertFalse(UnaskedDownloads.allowed(cellular = true, vpn = true, unmetered = true))
    }
}
