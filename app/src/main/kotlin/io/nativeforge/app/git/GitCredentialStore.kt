package io.nativeforge.app.git

import android.content.SharedPreferences
import io.nativeforge.core.vcs.GitCredentials
import java.net.URI
import java.util.concurrent.ConcurrentHashMap

/** Encrypts secrets so that what is written to disk is useless without this app on this device. */
interface SecretCipher {
    fun encrypt(secret: CharArray): String

    /** Null when the value cannot be decrypted (for example after the app's keys were reset). */
    fun decrypt(value: String): CharArray?
}

/**
 * User names and access tokens for git servers, by host name.
 *
 * Signing in keeps the credentials in memory until the app process ends, for every project on
 * that host. Only when the user asks to remember them are they written, encrypted with
 * [cipher] (a key in the Android Keystore), to [prefs]. Nothing is written to a repository, a
 * URL or a git config file.
 */
class GitCredentialStore(private val prefs: SharedPreferences?, private val cipher: SecretCipher?) {

    private val session = ConcurrentHashMap<String, GitCredentials>()

    /** True when this device can remember credentials (it has a keystore key). */
    val canRemember: Boolean get() = prefs != null && cipher != null

    fun get(host: String): GitCredentials? {
        val key = host.lowercase()
        session[key]?.let { return it }
        return load(key)?.also { session[key] = it }
    }

    fun isRemembered(host: String): Boolean = prefs?.contains(KEY_PREFIX + host.lowercase()) == true

    /** Keeps [credentials] for this session, and on disk (encrypted) when [remember]; otherwise any saved copy is removed. */
    fun put(host: String, credentials: GitCredentials, remember: Boolean) {
        val key = host.lowercase()
        session[key] = credentials
        val prefs = prefs ?: return
        val sealed = if (remember) cipher?.encrypt(credentials.password.toCharArray()) else null
        prefs.edit().apply {
            if (sealed != null) putString(KEY_PREFIX + key, credentials.username + SEPARATOR + sealed) else remove(KEY_PREFIX + key)
        }.apply()
    }

    /** Forgets the credentials for [host], in memory and on disk. */
    fun forget(host: String) {
        val key = host.lowercase()
        session.remove(key)
        prefs?.edit()?.remove(KEY_PREFIX + key)?.apply()
    }

    private fun load(key: String): GitCredentials? {
        val stored = prefs?.getString(KEY_PREFIX + key, null) ?: return null
        val user = stored.substringBefore(SEPARATOR)
        val token = cipher?.decrypt(stored.substringAfter(SEPARATOR, "")) ?: return null
        return GitCredentials(user, String(token)).also { token.fill('\u0000') }
    }

    companion object {
        private const val KEY_PREFIX = "host:"
        private const val SEPARATOR = '\n'

        /** Host name of an https address ("github.com"), or null. */
        fun hostOf(url: String?): String? =
            url?.let { runCatching { URI(it.trim()).host }.getOrNull() }?.lowercase()?.takeIf { it.isNotBlank() }
    }
}
