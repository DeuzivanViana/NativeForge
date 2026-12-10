package io.nativeforge.core.packages.source

import io.nativeforge.core.packages.model.ArchiveFormat
import io.nativeforge.core.packages.model.InstallTarget
import io.nativeforge.core.packages.model.PackageInfo
import io.nativeforge.core.packages.net.HttpClient
import io.nativeforge.core.packages.net.HttpException
import io.nativeforge.core.packages.net.SizeLimitException
import io.nativeforge.core.packages.net.readAtMost
import io.nativeforge.core.toolchain.Abi
import io.nativeforge.core.toolchain.ToolchainLayout
import org.apache.commons.compress.compressors.gzip.GzipCompressorInputStream
import kotlinx.coroutines.CancellationException
import org.tukaani.xz.SingleXZInputStream
import java.io.ByteArrayInputStream

/**
 * Reads the Termux APT repository. It provides the toolchain (clang, lld,
 * cmake, ninja...) and console libraries (ncurses, zlib, openssl...).
 */
class TermuxAptSource(
    private val http: HttpClient,
    /**
     * Servers tried in order until one gives an index; archives then come from the same one.
     * Only Termux's own servers: the index carries every archive's SHA-256, so it must come
     * from a host Termux runs, over HTTPS.
     */
    private val mirrors: List<String> = DEFAULT_MIRRORS,
    private val distribution: String = "stable",
    private val component: String = "main",
    /** Largest unpacked index read into memory; a larger one fails like a broken file. */
    private val maxIndexBytes: Long = MAX_INDEX_BYTES,
) : PackageSource {

    constructor(http: HttpClient, baseUrl: String) : this(http, listOf(baseUrl))

    init {
        require(mirrors.isNotEmpty()) { "no Termux mirror given" }
    }

    override val id: String = "termux-main"
    override val displayName: String = "Termux main repository"

    override suspend fun fetchIndex(abi: Abi): List<PackageInfo> {
        var lastError: Exception? = null
        for (mirror in mirrors) {
            val text = try {
                downloadIndex(mirror, abi)
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                // Unreachable, refused, timed out or a broken file: try the next server.
                lastError = e
                continue
            }
            return DebControlParser.parse(text).mapNotNull { toPackageInfo(mirror, it) }
        }
        throw lastError ?: IllegalStateException("No Termux mirror configured")
    }

    private suspend fun downloadIndex(mirror: String, abi: Abi): String {
        val base = "$mirror/dists/$distribution/$component/binary-${abi.debianArch}/Packages"
        // Prefer compressed indexes; fall back to the plain file.
        val candidates: List<Pair<String, (ByteArray) -> ByteArray>> =
            listOf(".xz" to ::unxz, ".gz" to ::gunzip, "" to ::plain)
        var lastError: Exception? = null
        for ((suffix, decode) in candidates) {
            try {
                return decode(http.getBytes(base + suffix)).decodeToString()
            } catch (e: HttpException) {
                // Not published in this form: try the next one. Network errors go to the next mirror.
                lastError = e
            }
        }
        throw lastError ?: IllegalStateException("No package index found at $base")
    }

    private fun toPackageInfo(mirror: String, fields: Map<String, String>): PackageInfo? {
        val name = fields["Package"] ?: return null
        val filename = fields["Filename"] ?: return null
        return PackageInfo(
            name = name,
            version = fields["Version"].orEmpty(),
            description = fields["Description"].orEmpty().lineSequence().firstOrNull().orEmpty(),
            architecture = fields["Architecture"].orEmpty(),
            depends = DebControlParser.splitList(fields["Depends"]) + DebControlParser.splitList(fields["Pre-Depends"]),
            provides = DebControlParser.splitList(fields["Provides"]).map { it.substringBefore('(').trim() },
            downloadUrl = "$mirror/$filename",
            sha256 = fields["SHA256"],
            sizeBytes = fields["Size"]?.toLongOrNull(),
            format = ArchiveFormat.DEB,
            target = InstallTarget.PREFIX,
            sourceId = id,
            stripPrefix = ToolchainLayout.TERMUX_PREFIX.trimStart('/'),
        )
    }

    // A few kilobytes of compressed data can unpack to gigabytes, so the output is capped, and
    // the xz decoder's memory too (an xz header can ask for a dictionary of up to 4 GiB).
    private fun unxz(bytes: ByteArray) =
        SingleXZInputStream(ByteArrayInputStream(bytes), XZ_MEMORY_LIMIT_KIB).use { it.readAtMost(maxIndexBytes, INDEX) }

    private fun gunzip(bytes: ByteArray) =
        GzipCompressorInputStream(ByteArrayInputStream(bytes)).use { it.readAtMost(maxIndexBytes, INDEX) }

    private fun plain(bytes: ByteArray): ByteArray {
        if (bytes.size > maxIndexBytes) throw SizeLimitException(INDEX, maxIndexBytes)
        return bytes
    }

    companion object {
        /** Termux's Cloudflare front, the address Termux itself uses by default. */
        const val DEFAULT_MIRROR = "https://packages-cf.termux.dev/apt/termux-main"

        /** Termux's primary server, behind the Cloudflare front: used when that one fails. */
        const val PRIMARY_SERVER = "https://packages.termux.dev/apt/termux-main"

        val DEFAULT_MIRRORS = listOf(DEFAULT_MIRROR, PRIMARY_SERVER)

        /**
         * Limit for an unpacked `Packages` index. Termux's are 10-30 MB; the text is held in
         * memory as bytes and then as a string, so a larger limit would itself risk running
         * the IDE out of memory.
         */
        const val MAX_INDEX_BYTES: Long = 64L * 1024 * 1024

        /** Memory for the xz decoder: enough for every xz preset (`-9` uses a 64 MiB dictionary). */
        private const val XZ_MEMORY_LIMIT_KIB = 72 * 1024

        private const val INDEX = "The unpacked package index"
    }
}
