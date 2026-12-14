package io.nativeforge.app.git

import android.content.Context
import androidx.test.core.app.ApplicationProvider
import io.nativeforge.core.vcs.GitCredentials
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.util.Base64
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class GitCredentialStoreTest {

    /** Not encryption: enough to see that the token is never stored as typed. */
    private val cipher = object : SecretCipher {
        override fun encrypt(secret: CharArray) = "sealed:" + Base64.getEncoder().encodeToString(String(secret).reversed().toByteArray())
        override fun decrypt(value: String) =
            value.removePrefix("sealed:").takeIf { value.startsWith("sealed:") }
                ?.let { String(Base64.getDecoder().decode(it)).reversed().toCharArray() }
    }

    private val prefs = ApplicationProvider.getApplicationContext<Context>().getSharedPreferences("git-test", Context.MODE_PRIVATE)
    private val creds = GitCredentials("me", "ghp_secret")

    @Test
    fun `credentials are kept for the session without being written`() {
        val store = GitCredentialStore(prefs, cipher)
        store.put("GitHub.com", creds, remember = false)
        assertEquals(creds, store.get("github.com"))
        assertFalse(store.isRemembered("github.com"))
        assertNull(GitCredentialStore(prefs, cipher).get("github.com"), "a new process has nothing")
    }

    @Test
    fun `remembered credentials are encrypted and survive a restart until forgotten`() {
        GitCredentialStore(prefs, cipher).put("gitlab.com", creds, remember = true)
        val stored = prefs.all.values.joinToString()
        assertFalse("ghp_secret" in stored, stored)

        val later = GitCredentialStore(prefs, cipher)
        assertTrue(later.isRemembered("gitlab.com"))
        assertEquals(creds, later.get("gitlab.com"))

        later.forget("gitlab.com")
        assertNull(later.get("gitlab.com"))
        assertNull(GitCredentialStore(prefs, cipher).get("gitlab.com"))
    }

    @Test
    fun `signing in again without remember removes the saved copy`() {
        GitCredentialStore(prefs, cipher).put("codeberg.org", creds, remember = true)
        GitCredentialStore(prefs, cipher).put("codeberg.org", creds, remember = false)
        assertNull(GitCredentialStore(prefs, cipher).get("codeberg.org"))
    }

    @Test
    fun `an unreadable saved token is ignored`() {
        prefs.edit().putString("host:example.org", "me\ngarbage").commit()
        assertNull(GitCredentialStore(prefs, cipher).get("example.org"))
    }

    @Test
    fun `without a cipher nothing is written`() {
        val store = GitCredentialStore(prefs, null)
        assertFalse(store.canRemember)
        store.put("example.com", creds, remember = true)
        assertFalse(store.isRemembered("example.com"))
        assertEquals(creds, store.get("example.com"))
    }

    @Test
    fun `host names come from https addresses`() {
        assertEquals("github.com", GitCredentialStore.hostOf("https://GitHub.com/me/game.git"))
        assertNull(GitCredentialStore.hostOf("not a url"))
        assertNull(GitCredentialStore.hostOf(null))
    }
}
