# Complete Git integration Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Branches, history, staging, remotes/fetch, upstream push, stash, conflict handling, undo/revert, tags, "add to .gitignore" and remembered credentials in NativeForge's Git support.

**Architecture:** `core/vcs` gets the operations as extension functions on `GitClient`, one file per topic, sharing `GitClient.withGit` (made internal). The app's `WorkspaceGit` part exposes them through its single-operation `task()`; dialogs open from the Changes tab. Credentials move to an app-wide `GitCredentialStore`.

**Tech Stack:** Kotlin, JGit 5.13 (Android, Java 8 API level), Jetpack Compose, JUnit 4 + kotlin.test, Robolectric for app tests.

**Spec:** `docs/superpowers/specs/2026-12-14-git-integration-design.md`

## Global Constraints

- `NoHooksFs` refuses every external command; `core.symlinks` forced false in memory in `withGit`; never written to `.git/config`.
- Every network operation (fetch, pull, push) checks every URL of the remote with `GitUrls.validate` as JGit will use it; remotes added or edited in the app go through `GitUrls.validate` first.
- No submodule fetch (`FetchRecurseSubmodulesMode.NO`), hooks never run (`setNoVerify(true)`), commits never signed.
- Tokens never in plain text on disk, never in a URL or in `.git/config`.
- Commit identity comes from Settings (`GitIdentity`), applied in memory for merges, reverts and stashes.
- UI text in `app/src/main/res/values/strings_workspace.xml`, English. Code, comments, commits in English. No version bump.
- `core/*` changes come with JVM tests; JGit needs no git binary (tests use temp folders, a local bare repository as remote through the internal constructor that skips the HTTPS check).

## Review Focus

1. Switching branch with uncommitted changes that conflict: must fail with a clear message and leave files untouched (test in Task 2).
2. Pull that conflicts: files get markers, status shows MERGING with conflicts, abort restores HEAD (Task 4).
3. Undo last commit on the first commit (no parent): clear error, nothing lost (Task 3).
4. Push of a branch with no upstream sets the upstream, so a later pull works (Task 4).
5. A remote URL typed as http:// or with a token inside is refused before it is written (Task 4).

---

### Task 1: Status with staging and repository state; selective commit

**Files:** Modify `core/vcs/.../GitModel.kt`, `GitClient.kt`; Create `core/vcs/.../GitIndex.kt`; Test `core/vcs/src/test/.../GitIndexTest.kt`

**Interfaces (produces):**
- `GitStatus(branch, changes, isEmpty, staged: Map<String, FileChange> = emptyMap(), unstaged: Map<String, FileChange> = emptyMap(), state: RepoState = RepoState.NORMAL, upstream: String? = null, ahead: Int = 0, behind: Int = 0)`; `conflicts: Set<String>` derived.
- `enum class RepoState { NORMAL, MERGING, REVERTING, CHERRY_PICKING, REBASING, OTHER }`
- `GitClient.stage(dir, paths: List<String>)`, `unstage(dir, paths)`, `commit(dir, message, identity, amend = false): CommitInfo` (staged only; all when nothing staged), `ignore(dir, pattern): Boolean`.
- Tests: staged vs unstaged split; commit with one staged file leaves the other changed; amend replaces the message and keeps parent; unstage on an empty repository; ignore appends once and refuses `..`.

### Task 2: Branches

**Files:** Create `GitBranches.kt`; Test `GitBranchesTest.kt`
- `data class BranchInfo(name, isRemote, isCurrent, upstream: String?, ahead, behind, lastCommit: CommitInfo?)`
- `branches(dir): List<BranchInfo>`, `createBranch(dir, name, startPoint: String? = null, checkout = true)`, `checkout(dir, name)` (remote `origin/x` → local `x` tracking), `renameBranch(dir, old, new)`, `deleteBranch(dir, name, force = false)`, `merge(dir, branch, identity): MergeOutcome`.
- `data class MergeOutcome(val status: MergeStatus, val conflicts: List<String>)`; `enum class MergeStatus { UP_TO_DATE, FAST_FORWARD, MERGED, CONFLICTS }`.
- Tests: create/switch/list; checkout refuses when local changes would be overwritten (file content unchanged); delete unmerged refuses unless force; merge fast-forward and conflicting merge.

### Task 3: History, revert, undo

**Files:** Create `GitHistory.kt`; Test `GitHistoryTest.kt`
- `log(dir, max = 50, skip = 0)`; `data class CommitFile(path, oldPath: String?, change: FileChange)` (+ `RENAMED` in `FileChange`); `data class CommitDetails(commit: CommitInfo, fullMessage, email, parents: List<String>, files: List<CommitFile>)`.
- `commitDetails(dir, id)`, `commitDiff(dir, id, path): String`, `revert(dir, id, identity): MergeOutcome`, `undoLastCommit(dir)` (soft reset to parent; refuses on root or during a merge), `abortMerge(dir)`.
- Tests: details of root and later commit, diff of one file, revert creates inverse commit, undo keeps the change in the working tree, undo on root fails.

### Task 4: Remotes, fetch, pull, push with upstream

**Files:** Create `GitRemotes.kt`; Modify `GitClient.kt` (internal constructor with `remoteCheck: (String) -> String?`, pull = fetch + merge with identity, push sets upstream, `GitAuthException`); Test `GitRemotesTest.kt`
- `data class RemoteInfo(name, url)`; `remotes(dir)`, `setRemote(dir, name, url)`, `removeRemote(dir, name)`, `fetch(dir, remote: String? = null, credentials, onProgress): String`, `pull(dir, credentials, identity, onProgress): MergeOutcome`, `push(dir, credentials, pushTags = false, onProgress): String`, `remoteUrl(dir, name = origin)`.
- Tests with a bare repository: setRemote refuses http/token URLs; push of new branch sets upstream then pull works; pull conflict → MERGING; fetch shows behind count; existing insteadOf tests keep passing.

### Task 5: Stash and tags

**Files:** Create `GitStash.kt`, `GitTags.kt`; Tests `GitStashTest.kt`, `GitTagsTest.kt`
- `data class StashInfo(index, message, timeMillis)`; `stash(dir, message, identity, includeUntracked = true): Boolean`, `stashes(dir)`, `applyStash(dir, index, drop)`, `dropStash(dir, index)`.
- `data class TagInfo(name, target: String, message: String?)`; `tags(dir)`, `createTag(dir, name, message, identity)`, `deleteTag(dir, name)`.

### Task 6: App: credentials store and WorkspaceGit operations

**Files:** Create `app/.../git/GitCredentialStore.kt`; Modify `WorkspaceGit.kt`, `WorkspaceUiState.kt`, `WorkspaceViewModel.kt`, `AppContainer.kt`; Test `WorkspaceGitTest.kt`, `GitCredentialStoreTest.kt`
- `GitCredentialStore(prefs: SharedPreferences, cipher: SecretCipher?)` with `get(host)`, `put(host, creds, remember)`, `forget(host)`; memory for the app session, encrypted prefs when remembered.
- `WorkspaceUiState.gitSheet: GitSheet?` (`Branches`, `History`, `CommitView`, `Stashes`, `Remotes`, `Tags`), `gitSignIn: GitSignInRequest?` (host + retry).
- Network ops look up credentials by remote host; a `GitAuthException` opens the sign-in dialog and retries after it.

### Task 7: App UI

**Files:** Modify `ExplorerPanel.kt` (Changes tab: branch bar, menu, staged/unstaged sections, merge banner, amend); Create `GitDialogs.kt` (branches, history + commit, stashes, remotes, tags, sign-in); `FileTree.kt` (Add to .gitignore); strings.

### Task 8: Docs

ROADMAP "Unreleased", ARCHITECTURE if extension points changed, SECURITY (stored tokens), README feature line.
