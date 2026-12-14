package io.nativeforge.core.vcs

import org.eclipse.jgit.api.Git
import java.io.File
import java.nio.file.Files

/** Temporary repositories for the git tests. JGit needs no git binary. */
internal class GitTestRepos {
    val root: File = Files.createTempDirectory("nf-git").toFile()

    /** Accepts local remotes (a bare repository in a temp folder); the app's client only accepts HTTPS. */
    val client = GitClient(File(root, "home"), remoteCheck = { null })
    val me = GitIdentity("Tester", "tester@example.com")

    /** A repository with one commit: src/main.c and README.md on branch main. */
    fun repo(name: String = "work"): File {
        val dir = File(root, name).apply { mkdirs() }
        client.init(dir)
        write(dir, "src/main.c", "int main(void) { return 0; }\n")
        write(dir, "README.md", "demo\n")
        client.commitAll(dir, "Initial commit", me)
        return dir
    }

    /** An empty bare repository to use as a remote, as a file:// URL. */
    fun bare(name: String = "remote.git"): String {
        val dir = File(root, name)
        Git.init().setBare(true).setDirectory(dir).setInitialBranch("main").call().close()
        return dir.toURI().toString()
    }

    fun write(dir: File, path: String, text: String) {
        File(dir, path).apply { parentFile.mkdirs() }.writeText(text)
    }

    fun read(dir: File, path: String): String = File(dir, path).readText()
}
