package io.nativeforge.feature.runner.bridge

import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Log
import java.security.GeneralSecurityException
import java.security.KeyStore
import java.security.ProviderException
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

/**
 * `nf/secret.h`: small secrets encrypted with AES-256-GCM by a key that never leaves the Android Keystore.
 * A sealed secret is the 12-byte nonce the keystore chose, the encrypted bytes and the 16-byte tag.
 */
object SecretBridge {

    private const val TAG = "NativeForgeBridge"
    private const val KEYSTORE = "AndroidKeyStore"
    private const val ALIAS_PREFIX = "nativeforge.program."
    private const val TRANSFORMATION = "AES/GCM/NoPadding"
    private const val KEY_BITS = 256
    private const val NONCE_BYTES = 12
    private const val TAG_BITS = 128

    /** [data] encrypted with the key called [name], or null when the keystore refuses. */
    @JvmStatic
    fun seal(name: ByteArray?, data: ByteArray): ByteArray? = attempt {
        val cipher = Cipher.getInstance(TRANSFORMATION)
        cipher.init(Cipher.ENCRYPT_MODE, key(name.textOrEmpty()) ?: createKey(name.textOrEmpty()))
        cipher.iv + cipher.doFinal(data)
    }

    /** What [seal] encrypted, or null when it was changed or the key is another one. */
    @JvmStatic
    fun open(name: ByteArray?, sealed: ByteArray): ByteArray? = attempt {
        val key = key(name.textOrEmpty())
        if (key == null || sealed.size <= NONCE_BYTES) return@attempt null
        val cipher = Cipher.getInstance(TRANSFORMATION)
        cipher.init(Cipher.DECRYPT_MODE, key, GCMParameterSpec(TAG_BITS, sealed, 0, NONCE_BYTES))
        cipher.doFinal(sealed, NONCE_BYTES, sealed.size - NONCE_BYTES)
    }

    private fun key(name: String): SecretKey? =
        KeyStore.getInstance(KEYSTORE).apply { load(null) }.getKey(ALIAS_PREFIX + name, null) as SecretKey?

    private fun createKey(name: String): SecretKey {
        val purposes = KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT
        val spec = KeyGenParameterSpec.Builder(ALIAS_PREFIX + name, purposes)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
            .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
            .setKeySize(KEY_BITS)
            .build()
        return KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, KEYSTORE).apply { init(spec) }.generateKey()
    }

    private inline fun attempt(action: () -> ByteArray?): ByteArray? = try {
        action()
    } catch (e: GeneralSecurityException) {
        Log.w(TAG, "The keystore refused", e)
        null
    } catch (e: ProviderException) { // what a broken keystore of some phones throws
        Log.w(TAG, "The keystore failed", e)
        null
    }
}
