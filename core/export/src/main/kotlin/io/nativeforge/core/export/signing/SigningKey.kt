package io.nativeforge.core.export.signing

import io.nativeforge.core.common.SafeFiles
import java.io.ByteArrayOutputStream
import java.io.File
import java.security.KeyStore
import java.security.MessageDigest
import java.security.PrivateKey
import java.security.cert.X509Certificate

/** A private key and its certificate chain (signing certificate first), used to sign exported apps. */
class SigningKey(
    val privateKey: PrivateKey,
    val certificate: X509Certificate,
    val certificateChain: List<X509Certificate> = listOf(certificate),
) {
    /** SHA-256 of the signing certificate, as `apksigner` and the Play Console show it ("AB:CD:..."). */
    val sha256Fingerprint: String get() = fingerprint(certificate)

    companion object {
        fun fingerprint(certificate: X509Certificate): String =
            MessageDigest.getInstance("SHA-256").digest(certificate.encoded).joinToString(":") { "%02X".format(it) }
    }
}

/**
 * The IDE's own signing key: a PKCS#12 keystore generated on first use. Keeping the
 * same key across exports lets users install updates of their exported apps without
 * uninstalling them first. A key that is lost or replaced cannot be made again, so the file is
 * written whole or not at all, and an existing one is never overwritten.
 */
class SigningKeyStore(
    private val file: File,
    private val password: CharArray,
    private val alias: String = "nativeforge",
) {
    /** Synchronized: two exports at the same time must not each make a key, the second replacing the first. */
    @Synchronized
    fun loadOrCreate(commonName: String = "NativeForge User"): SigningKey {
        // An empty file is what an interrupted first export of an older version left: no key was in it.
        if (file.isFile && file.length() > 0) return load()
        val key = CertificateGenerator.generate(DistinguishedName(commonName = commonName, organization = "NativeForge"))
        val bytes = ByteArrayOutputStream().also { Keystores.writePkcs12(it, key, alias, password) }.toByteArray()
        SafeFiles.writeBytesAtomically(file, bytes)
        return key
    }

    private fun load(): SigningKey {
        val store = KeyStore.getInstance("PKCS12")
        file.inputStream().use { store.load(it, password) }
        val key = store.getKey(alias, password) as? PrivateKey ?: throw missingKey()
        val certificate = store.getCertificate(alias) as? X509Certificate ?: throw missingKey()
        return SigningKey(key, certificate)
    }

    private fun missingKey() = KeystoreException("${file.name} does not contain the export key '$alias'")
}
