package io.nativeforge.core.packages.install

import io.nativeforge.core.packages.model.InstalledPackage
import kotlinx.serialization.builtins.ListSerializer
import kotlinx.serialization.json.Json
import io.nativeforge.core.common.SafeFiles
import java.io.File
import java.io.RandomAccessFile

/**
 * Records installed packages in a JSON file. Callers serialize access within the app; the file
 * is read again when it changed on disk, because `pkg` in the terminal runs in another process
 * and writes the same file.
 *
 * Changes hold a file lock across processes and are made on the file as it is at that moment,
 * then written atomically: the app and `pkg` installing at the same time once wrote the same
 * temporary file, which could leave a torn list (every later install then failed to read it)
 * or drop the other process's package.
 */
class InstalledPackageDatabase(private val file: File) {

    private val json = Json { ignoreUnknownKeys = true; prettyPrint = true }
    private val serializer = ListSerializer(InstalledPackage.serializer())
    private var cache: MutableMap<String, InstalledPackage>? = null
    private var cacheStamp: Pair<Long, Long>? = null

    fun all(): List<InstalledPackage> = load().values.sortedBy { it.info.name }

    fun get(name: String): InstalledPackage? = load()[name]

    fun names(): Set<String> = load().keys

    fun put(pkg: InstalledPackage) = change { it[pkg.info.name] = pkg }

    fun remove(name: String) = change { it.remove(name) }

    @Synchronized
    private fun change(edit: (MutableMap<String, InstalledPackage>) -> Unit) {
        file.parentFile?.mkdirs()
        RandomAccessFile(File(file.path + ".lock"), "rw").use { lockFile ->
            val lock = lockFile.channel.lock()
            try {
                cache = null // what the other process wrote last counts
                val entries = load()
                edit(entries)
                persist(entries)
            } finally {
                lock.release()
            }
        }
    }

    private fun stamp(): Pair<Long, Long> = file.lastModified() to file.length()

    private fun load(): MutableMap<String, InstalledPackage> = cache?.takeIf { cacheStamp == stamp() } ?: run {
        val loaded = if (file.isFile) {
            json.decodeFromString(serializer, file.readText()).associateByTo(LinkedHashMap()) { it.info.name }
        } else {
            LinkedHashMap()
        }
        cache = loaded
        cacheStamp = stamp()
        loaded
    }

    private fun persist(entries: MutableMap<String, InstalledPackage>) {
        SafeFiles.writeTextAtomically(file, json.encodeToString(serializer, entries.values.toList()))
        cache = entries
        cacheStamp = stamp()
    }
}
