package io.nativeforge.feature.runner.bridge

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.location.Location
import android.location.LocationListener
import android.location.LocationManager
import android.os.Bundle

/** `nf/location.h`: where the phone is, from GPS and the network. Needs a location permission. */
object LocationBridge {

    /** After this long, a less precise position is better than the old precise one. */
    private const val STALE_MS = 15_000L

    @Volatile private var best: Location? = null

    private val listener = object : LocationListener {
        override fun onLocationChanged(location: Location) {
            val old = best
            if (old == null || location.accuracy <= old.accuracy || location.time - old.time > STALE_MS) best = location
        }

        // Without these, Android 9 and older crash when a provider is switched.
        override fun onProviderEnabled(provider: String) = Unit
        override fun onProviderDisabled(provider: String) = Unit

        @Suppress("OVERRIDE_DEPRECATION")
        override fun onStatusChanged(provider: String?, status: Int, extras: Bundle?) = Unit
    }

    private fun manager(context: Context) = context.getSystemService(Context.LOCATION_SERVICE) as? LocationManager

    private fun providers(manager: LocationManager): List<String> =
        listOf(LocationManager.GPS_PROVIDER, LocationManager.NETWORK_PROVIDER).filter { it in manager.allProviders && manager.isProviderEnabled(it) }

    @JvmStatic
    fun status(): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        val manager = manager(activity) ?: return HostBridge.RESULT_UNAVAILABLE
        val granted = listOf(Manifest.permission.ACCESS_FINE_LOCATION, Manifest.permission.ACCESS_COARSE_LOCATION)
            .any { activity.checkSelfPermission(it) == PackageManager.PERMISSION_GRANTED }
        return when {
            !granted -> HostBridge.RESULT_NO_PERMISSION
            providers(manager).isEmpty() -> HostBridge.RESULT_DISABLED
            else -> HostBridge.RESULT_OK
        }
    }

    /** Updates [last] at most every [intervalMs]; the last position Android knows is there at once. */
    @JvmStatic
    fun start(intervalMs: Int): Int {
        val status = status()
        if (status != HostBridge.RESULT_OK) return status
        return HostBridge.onMain { activity ->
            val manager = manager(activity) ?: return@onMain
            manager.removeUpdates(listener)
            for (provider in providers(manager)) {
                try {
                    manager.getLastKnownLocation(provider)?.let(listener::onLocationChanged)
                    manager.requestLocationUpdates(provider, intervalMs.coerceAtLeast(0).toLong(), 0f, listener)
                } catch (_: SecurityException) {
                    // GPS needs the precise permission before Android 12: the network provider remains.
                }
            }
        }
    }

    @JvmStatic
    fun stop(): Int = HostBridge.onMain { activity -> manager(activity)?.removeUpdates(listener) }

    /**
     * Writes latitude, longitude, accuracy, altitude, speed, bearing (NaN where unknown) and the
     * time in milliseconds since 1970. False before the first position.
     */
    @JvmStatic
    fun last(out: DoubleArray): Boolean {
        val location = best ?: return false
        out[0] = location.latitude
        out[1] = location.longitude
        out[2] = if (location.hasAccuracy()) location.accuracy.toDouble() else Double.NaN
        out[3] = if (location.hasAltitude()) location.altitude else Double.NaN
        out[4] = if (location.hasSpeed()) location.speed.toDouble() else Double.NaN
        out[5] = if (location.hasBearing()) location.bearing.toDouble() else Double.NaN
        out[6] = location.time.toDouble()
        return true
    }
}
