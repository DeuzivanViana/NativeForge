# Complete Git integration — design

Date: 2026-12-14. Requested by the owner: "complete the git feature, add what is missing in
the project for git integration".

## Intent

NativeForge should support a normal day-to-day Git workflow on the phone without a terminal:
work on branches, look at history, commit part of the changes, keep work aside, connect a new
repository to a server, and get out of a merge conflict. Today the Changes tab covers only the
first steps.

## What exists (before this change)

`core/vcs/GitClient` (JGit 5.13): clone (HTTPS only), init, status, per-file diff against HEAD,
commit **all** changes, log (no screen uses it), discard one file, pull, push (origin only),
remote URL. Changes tab: commit box, Pull, Push, Sign in (token kept in the panel's
`remember`, so it is lost when the user switches tabs), changed files with diff and discard.

Gaps found:

| Gap | Effect today |
| --- | --- |
| No branches | cannot create, switch, merge or delete branches; status shows the name only |
| No history screen | `log()` exists but is unused; no way to see what a commit changed |
| No remote management | a repository made with Initialize can never be pushed (no `origin`) |
| Push of a new branch sets no upstream | the next pull on it fails ("no remote") |
| No fetch | cannot see remote branches without merging |
| No staging | every commit takes every change |
| No stash | cannot put work aside to pull or switch branch |
| Merge conflicts | pull reports conflicts but the UI cannot abort, mark resolved, or show the merge state |
| No amend / undo last commit / revert | a typo in a message or a wrong commit needs a terminal |
| No tags | releases (`vX.Y.Z`) need the terminal |
| No "add to .gitignore" | must edit the file by hand |
| Credentials | typed again after every tab switch; never remembered |

## Goals

1. Branches: list local and remote branches with ahead/behind; create (from HEAD or another
   branch), switch (a remote branch creates a local tracking branch), rename, delete
   (force for unmerged, with confirmation), merge into the current branch.
2. History: commits of the current branch (paged), commit details (files changed with A/M/D/R),
   and the diff of one file in a commit; revert a commit; copy its id.
3. Staging: status distinguishes staged and unstaged changes; stage/unstage per file and all.
   Commit commits the staged changes when any are staged, otherwise all changes (as before).
   Amend the last commit.
4. Remotes: list, add, change URL, remove. URLs go through `GitUrls.validate` (HTTPS only).
   Fetch (with prune) from a remote.
5. Push the current branch to its upstream, or to `origin` with the upstream set on first push;
   optional push of tags.
6. Stash: save (with untracked files), list, apply, pop, drop.
7. Repository state: merging/reverting/cherry-picking shows a banner with the conflicting files;
   "Mark resolved" stages a file; "Abort" returns to HEAD (hard reset, after a confirmation).
8. Undo last commit (soft reset to the parent; the changes stay in the working tree).
9. Tags: list, create (lightweight or annotated) on HEAD, delete.
10. Add a file or folder to `.gitignore` from the explorer.
11. Credentials: kept in memory per host for the whole app session; optional "Remember on this
    device", encrypted with the Android Keystore (`PasswordVault`, own key alias), per host,
    with "Forget" in the sign-in dialog.

## Non-goals

SSH remotes (no key management), submodules, LFS, interactive rebase, cherry-pick UI, blame,
signed commits, hooks, filters, a 3-way merge editor (conflicts are edited as text with the
markers), rebase on pull (pull is fetch + merge, so merge commits get the identity from Settings).

## Anti-goals (would be a failure even if it works)

- Weakening a security invariant: `NoHooksFs` refuses every external command;
  `core.symlinks` forced false in memory (`GitClient.withGit`); remote addresses HTTPS-only and
  checked as JGit will use them (`requireHttpsRemote`) for fetch/pull/push; no submodule fetch;
  tokens never written in plain text, never in `.git/config` or the URL.
- Losing work silently: destructive operations (discard, abort merge, delete unmerged branch,
  drop stash, switch branch with changes that would be overwritten) fail or ask first.
- Blocking the UI thread or adding a second operation while one runs (`gitBusy`).

## Approaches

1. **Extend the Changes tab with dialogs (chosen).** Changes tab gets a branch bar and a menu;
   Branches, History, Remotes, Stashes and Tags open as `NfDialog`s like the existing diff
   dialog. Fits the phone layout and the current code; no new navigation route.
2. A full Git screen (new route). More room, but leaves the editor and duplicates the tab.
3. Run the Termux `git` binary in the terminal. Already possible for experts; does not give
   a UI and bypasses the security wrapper.

## Design

- `core/vcs`: `GitClient` gains the operations above; new model types in `GitModel.kt`
  (`BranchInfo`, `CommitDetails`, `CommitFile`, `StashInfo`, `RemoteInfo`, `TagInfo`,
  `RepoState`, `MergeOutcome`). `GitStatus` gains `staged`, `unstaged`, `state`,
  `upstream`, `ahead`, `behind`. Every function stays blocking and wrapped by `withGit`.
  JVM tests with real repositories in temp folders (a bare local repository as the remote,
  through internal entry points that skip the HTTPS check, as `cloneFrom` does).
- `app`: `WorkspaceGit` gets one method per operation, all through its `task()` (busy flag,
  save before, reload open documents after operations that change files). Dialog state
  (branches, history, stashes, remotes, tags) lives in `WorkspaceUiState.gitSheet`. Credentials
  move to an app-wide `GitCredentialStore` (memory + optional encrypted prefs).
- UI strings in `strings_workspace.xml` (English).

## Left to the builder

Exact layout of rows and menus; page size of history (50); wording of messages.
