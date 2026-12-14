package io.nativeforge.core.vcs

import org.eclipse.jgit.lib.Constants
import org.eclipse.jgit.lib.PersonIdent
import org.eclipse.jgit.lib.Repository
import org.eclipse.jgit.revwalk.RevTag
import org.eclipse.jgit.revwalk.RevWalk
import java.io.File

/*
 * Tags on commits (releases such as v1.2.0). Push them with GitClient.push(pushTags = true).
 */

fun GitClient.tags(dir: File): List<TagInfo> = withGit(dir, "Could not list the tags") { git ->
    val repository = git.repository
    RevWalk(repository).use { walk ->
        git.tagList().call().map { ref ->
            val obj = walk.parseAny(ref.objectId)
            val tag = obj as? RevTag
            val target = walk.peel(obj)
            TagInfo(Repository.shortenRefName(ref.name), target.name.take(7), tag?.fullMessage?.trim())
        }.sortedBy { it.name }
    }
}

/** Tags HEAD as [name]; annotated (with [identity] as tagger) when [message] is not blank. Never signed. */
fun GitClient.createTag(dir: File, name: String, message: String, identity: GitIdentity) = withGit(dir, "Could not create the tag") { git ->
    val repository = git.repository
    if (name.isBlank() || !Repository.isValidRefName(Constants.R_TAGS + name) || name.startsWith("-")) {
        throw GitException("\"$name\" is not a valid tag name")
    }
    if (repository.exactRef(Constants.R_TAGS + name) != null) throw GitException("A tag named $name already exists")
    val head = repository.resolve(Constants.HEAD) ?: throw GitException("Make a first commit before tagging")
    RevWalk(repository).use { walk ->
        val command = git.tag().setName(name).setObjectId(walk.parseCommit(head)).setSigned(false)
        if (message.isBlank()) {
            command.setAnnotated(false)
        } else {
            command.setAnnotated(true).setMessage(message.trim()).setTagger(PersonIdent(identity.name, identity.email))
        }
        command.call()
    }
    Unit
}

fun GitClient.deleteTag(dir: File, name: String) = withGit(dir, "Could not delete the tag") { git ->
    if (git.repository.exactRef(Constants.R_TAGS + name) == null) throw GitException("There is no tag named $name")
    git.tagDelete().setTags(Constants.R_TAGS + name).call()
    Unit
}
