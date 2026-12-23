package io.nativeforge.core.export

import io.nativeforge.core.export.signing.CertificateGenerator
import io.nativeforge.core.export.signing.DistinguishedName
import io.nativeforge.core.export.signing.KeystoreException
import io.nativeforge.core.export.signing.Keystores
import io.nativeforge.core.export.signing.SigningKeyStore
import java.io.ByteArrayOutputStream
import java.io.File
import java.nio.file.Files
import java.util.concurrent.CyclicBarrier
import java.util.concurrent.Executors
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith

/** Losing this key means that no exported app can ever be updated again. */
class SigningKeyStoreTest {
    private val file = File(Files.createTempDirectory("nf-key").toFile(), "signing/export.p12")
    private val password = "secret".toCharArray()

    @Test
    fun `exports at the same time get the same key`() {
        val store = SigningKeyStore(file, password)
        val pool = Executors.newFixedThreadPool(3)
        try {
            val together = CyclicBarrier(3)
            val keys = List(3) { pool.submit<String> { together.await(); store.loadOrCreate().sha256Fingerprint } }.map { it.get() }
            assertEquals(1, keys.toSet().size, "each export made its own key")
            assertEquals(keys.first(), SigningKeyStore(file, password).loadOrCreate().sha256Fingerprint)
        } finally {
            pool.shutdownNow()
        }
    }

    @Test
    fun `a keystore without the expected key is reported, never replaced`() {
        val other = CertificateGenerator.generate(DistinguishedName(commonName = "Someone"))
        val bytes = ByteArrayOutputStream().also { Keystores.writePkcs12(it, other, "another", password) }.toByteArray()
        file.parentFile.mkdirs()
        file.writeBytes(bytes)
        assertFailsWith<KeystoreException> { SigningKeyStore(file, password).loadOrCreate() }
        assertContentEquals(bytes, file.readBytes())
    }

    @Test
    fun `an empty file left by an interrupted first export is not a key`() {
        file.parentFile.mkdirs()
        file.createNewFile()
        val key = SigningKeyStore(file, password).loadOrCreate()
        assertEquals(key.sha256Fingerprint, SigningKeyStore(file, password).loadOrCreate().sha256Fingerprint)
    }
}
