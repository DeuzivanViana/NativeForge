package io.nativeforge.feature.runner.bridge

import android.app.Activity
import android.app.KeyguardManager
import android.content.Context
import android.content.pm.PackageManager
import android.hardware.biometrics.BiometricManager
import android.hardware.biometrics.BiometricManager.Authenticators
import android.hardware.biometrics.BiometricPrompt
import android.os.Build
import android.os.CancellationSignal

/**
 * `nf/biometric.h`: asks the phone's owner to prove it is them, with a fingerprint, their face or
 * the screen lock. Needs the USE_BIOMETRIC permission from Android 9 on.
 */
object BiometricBridge {

    private fun keyguard(context: Context) = context.getSystemService(Context.KEYGUARD_SERVICE) as KeyguardManager

    /** OK when [ask] can work, DISABLED when nothing is set up on the phone, UNAVAILABLE without a sensor. */
    @JvmStatic
    fun status(allowScreenLock: Boolean): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        if (allowScreenLock && keyguard(activity).isDeviceSecure) return HostBridge.RESULT_OK
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.P) return if (allowScreenLock) HostBridge.RESULT_DISABLED else HostBridge.RESULT_UNAVAILABLE
        return HostBridge.attempt {
            when {
                Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q -> when (canAuthenticate(activity)) {
                    BiometricManager.BIOMETRIC_SUCCESS -> HostBridge.RESULT_OK
                    BiometricManager.BIOMETRIC_ERROR_NONE_ENROLLED -> HostBridge.RESULT_DISABLED
                    else -> if (allowScreenLock) HostBridge.RESULT_DISABLED else HostBridge.RESULT_UNAVAILABLE
                }
                // Android 9 has no way to ask: the prompt itself says what is missing.
                activity.packageManager.hasSystemFeature(PackageManager.FEATURE_FINGERPRINT) -> HostBridge.RESULT_OK
                else -> if (allowScreenLock) HostBridge.RESULT_DISABLED else HostBridge.RESULT_UNAVAILABLE
            }
        }
    }

    @Suppress("DEPRECATION")
    @androidx.annotation.RequiresApi(Build.VERSION_CODES.Q)
    private fun canAuthenticate(activity: Activity): Int {
        val manager = activity.getSystemService(BiometricManager::class.java) ?: return BiometricManager.BIOMETRIC_ERROR_HW_UNAVAILABLE
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) manager.canAuthenticate(Authenticators.BIOMETRIC_WEAK) else manager.canAuthenticate()
    }

    /** Shows the system's prompt; the event is OK only when the owner was recognized. */
    @JvmStatic
    fun ask(id: Int, title: ByteArray?, text: ByteArray?, allowScreenLock: Boolean): Int {
        val status = status(allowScreenLock)
        if (status != HostBridge.RESULT_OK) return status
        fun answer(result: Int) = HostBridge.post(HostBridge.EVENT_BIOMETRIC, id, result)
        return HostBridge.onMain(failed = { answer(HostBridge.RESULT_FAILED) }) { activity ->
            val heading = title.text()?.takeIf(String::isNotEmpty) ?: activity.applicationInfo.loadLabel(activity.packageManager).toString()
            // Before Android 10 the prompt cannot offer the screen lock; the lock has its own screen.
            if (Build.VERSION.SDK_INT < Build.VERSION_CODES.P || (allowScreenLock && Build.VERSION.SDK_INT < Build.VERSION_CODES.Q)) {
                askScreenLock(activity, heading, text.text(), ::answer)
            } else {
                prompt(activity, heading, text.text(), allowScreenLock, ::answer)
            }
        }
    }

    @Suppress("DEPRECATION")
    private fun askScreenLock(activity: Activity, title: String, text: String?, answer: (Int) -> Unit) {
        val intent = keyguard(activity).createConfirmDeviceCredentialIntent(title, text) ?: return answer(HostBridge.RESULT_DISABLED)
        HostFragment.of(activity).start(intent) { result, _ ->
            answer(if (result == Activity.RESULT_OK) HostBridge.RESULT_OK else HostBridge.RESULT_CANCELLED)
        }
    }

    @Suppress("DEPRECATION")
    @androidx.annotation.RequiresApi(Build.VERSION_CODES.P)
    private fun prompt(activity: Activity, title: String, text: String?, allowScreenLock: Boolean, answer: (Int) -> Unit) {
        val builder = BiometricPrompt.Builder(activity).setTitle(title)
        if (!text.isNullOrEmpty()) builder.setDescription(text)
        when {
            !allowScreenLock -> builder.setNegativeButton(activity.getString(android.R.string.cancel), activity.mainExecutor) { _, _ ->
                answer(HostBridge.RESULT_CANCELLED)
            }
            Build.VERSION.SDK_INT >= Build.VERSION_CODES.R ->
                builder.setAllowedAuthenticators(Authenticators.BIOMETRIC_WEAK or Authenticators.DEVICE_CREDENTIAL)
            Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q -> builder.setDeviceCredentialAllowed(true)
        }
        val callback = object : BiometricPrompt.AuthenticationCallback() {
            override fun onAuthenticationSucceeded(result: BiometricPrompt.AuthenticationResult?) = answer(HostBridge.RESULT_OK)

            // A finger that was not recognized is no answer yet: the prompt stays for another try.
            override fun onAuthenticationError(errorCode: Int, message: CharSequence?) = answer(
                when (errorCode) {
                    BiometricPrompt.BIOMETRIC_ERROR_USER_CANCELED,
                    BiometricPrompt.BIOMETRIC_ERROR_CANCELED,
                    BiometricPrompt.BIOMETRIC_ERROR_TIMEOUT,
                    -> HostBridge.RESULT_CANCELLED
                    BiometricPrompt.BIOMETRIC_ERROR_NO_BIOMETRICS -> HostBridge.RESULT_DISABLED
                    else -> HostBridge.RESULT_FAILED
                },
            )
        }
        builder.build().authenticate(CancellationSignal(), activity.mainExecutor, callback)
    }
}
