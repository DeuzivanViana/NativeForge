package io.nativeforge.feature.runner.bridge

import android.content.Context
import android.os.Build
import android.os.VibrationEffect
import android.os.Vibrator

/** `nf/haptics.h`: vibration. Needs the VIBRATE permission. */
object HapticsBridge {

    // Values of nf_haptic in nf/haptics.h.
    private const val CLICK = 0
    private const val TICK = 1
    private const val HEAVY = 2
    private const val DOUBLE = 3

    private fun vibrator(): Vibrator? {
        val activity = HostBridge.activity() ?: return null
        @Suppress("DEPRECATION") // VibratorManager (Android 12) gives the same default vibrator.
        return (activity.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator)?.takeIf { it.hasVibrator() }
    }

    /** Vibrates for [milliseconds] at [strength] 1 to 255, or the phone's usual one for 0. */
    @JvmStatic
    @Suppress("DEPRECATION")
    fun vibrate(milliseconds: Int, strength: Int): Int {
        val vibrator = vibrator() ?: return HostBridge.RESULT_UNAVAILABLE
        if (milliseconds <= 0) return HostBridge.RESULT_FAILED
        return HostBridge.attempt {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                val amplitude = if (strength in 1..255) strength else VibrationEffect.DEFAULT_AMPLITUDE
                vibrator.vibrate(VibrationEffect.createOneShot(milliseconds.toLong(), amplitude))
            } else {
                vibrator.vibrate(milliseconds.toLong())
            }
            HostBridge.RESULT_OK
        }
    }

    /** A short effect tuned by the phone's maker; a plain pulse before Android 10. */
    @JvmStatic
    fun effect(kind: Int): Int {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
            return when (kind) {
                TICK -> vibrate(8, 80)
                HEAVY -> vibrate(35, 255)
                DOUBLE -> pattern(intArrayOf(0, 15, 80, 15), null, -1)
                else -> vibrate(15, 160)
            }
        }
        val vibrator = vibrator() ?: return HostBridge.RESULT_UNAVAILABLE
        val effect = when (kind) {
            CLICK -> VibrationEffect.EFFECT_CLICK
            TICK -> VibrationEffect.EFFECT_TICK
            HEAVY -> VibrationEffect.EFFECT_HEAVY_CLICK
            DOUBLE -> VibrationEffect.EFFECT_DOUBLE_CLICK
            else -> return HostBridge.RESULT_FAILED
        }
        return HostBridge.attempt {
            vibrator.vibrate(VibrationEffect.createPredefined(effect))
            HostBridge.RESULT_OK
        }
    }

    /**
     * Plays [timings] in milliseconds, off and on by turns starting with off. [strengths] (0 to 255,
     * one per timing) may be null. [repeat] is the index to loop from, or -1 to play once.
     */
    @JvmStatic
    @Suppress("DEPRECATION")
    fun pattern(timings: IntArray, strengths: IntArray?, repeat: Int): Int {
        val vibrator = vibrator() ?: return HostBridge.RESULT_UNAVAILABLE
        return HostBridge.attempt {
            val times = LongArray(timings.size) { timings[it].toLong() }
            when {
                Build.VERSION.SDK_INT < Build.VERSION_CODES.O -> vibrator.vibrate(times, repeat)
                strengths == null -> vibrator.vibrate(VibrationEffect.createWaveform(times, repeat))
                else -> vibrator.vibrate(VibrationEffect.createWaveform(times, strengths, repeat))
            }
            HostBridge.RESULT_OK
        }
    }

    @JvmStatic
    fun cancel(): Int {
        val vibrator = vibrator() ?: return HostBridge.RESULT_UNAVAILABLE
        return HostBridge.attempt {
            vibrator.cancel()
            HostBridge.RESULT_OK
        }
    }
}
