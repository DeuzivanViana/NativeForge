# Security notes

NativeForge compiles and runs code on the device. This page lists what the IDE
protects against and what it cannot.

## What the IDE guards against

| Risk | Protection |
| --- | --- |
| A cloned repository plants symlinks to private app files (toolchain, other projects) | JGit is told the file system has no symlinks and `core.symlinks` is forced off in memory for every repository (also one set up by another git tool), so links are checked out as plain files; leftover links are removed after a clone |
| Git hooks or config run code on clone, commit or pull | No hooks (`NoHooksFs`), no system/user git config, no submodules (pull never fetches them) |
| A folder's own `.git/config` defines `filter.*.clean`/`smudge` commands that JGit runs on status, add, commit and checkout | `NoHooksFs` refuses every external command JGit asks for (`runInShell`, `execute`); the operation fails with a message instead |
| A project key such as `../x` opens a folder outside the workspace as a trusted workspace project | Workspace keys are a single folder name; other folders open only through "Open folder", which marks them untrusted |
| Non-HTTPS remotes (`file://`, `ssh://`, `ext::`) or credentials in a URL | Clone, fetch, pull and push accept `https://` without user info only, checked for every address of the remote as JGit uses it; remotes added in the app are checked the same way before they are saved |
| A token sent to another server | A sign-in belongs to one host: the one fetch really goes to (`remoteHost`, `insteadOf` applied). Fetch, pull and push stop before connecting when any address of the remote (push URLs included) is on another host, and JGit only gets the credentials for that host (`HostBoundCredentials`), so a project's own `.git/config` or a redirect cannot send them elsewhere |
| Tokens leaked to disk | Credentials live in memory for the app session (`GitCredentialStore`, by host). Only when the user turns on "Remember on this device" is the token written, AES-GCM encrypted with an Android Keystore key (`PasswordVault`, alias `nativeforge-git-tokens`) that never leaves the device; backups are off. Never in a URL or a git config |
| Losing work to a git operation | A true merge, pull or revert starts only with no uncommitted change to a tracked file, so Abort (a hard reset) only drops what it brought; switching branch or applying a stash refuses when local changes would be overwritten; settings applied in memory (`core.symlinks`, the commit identity) are taken back out when JGit saves the repository config |
| Deleting a project or folder follows a link out of it | `SafeFiles.deleteTree` never follows links and only deletes inside the workspace |
| Package archives write through a planted link or hard-link outside the folder | `ArchiveExtractor` removes an existing link before writing and rejects outside targets; archives are verified with SHA-256 over HTTPS |
| A download is redirected to plain HTTP or another scheme (`file:`, `jar:`) | `UrlConnectionHttpClient` accepts only absolute `https://` URLs and checks where redirects ended; index names never become paths (`../`) of the download folder |
| A broken mirror or captive portal sends an endless or oversized package archive, filling the storage before the checksum is checked | `PackageManager` stops a download past the size the index announced (plus 10% and 1 MiB) or 1 GiB without one, and deletes what it wrote; package indexes are capped at 64 MiB |
| A package index names files outside the package (`"name": "../../home"`, `"runtimeLibraries": ["../../signing/export.p12"]`), so an install deletes that folder or an export bundles that file | Entries whose name is not a plain folder name are dropped, and include folders, libraries, generators and tools count only inside the package's own folder |
| An upgrade overwrites programs and libraries that are running, or is killed half way | Files are written beside the old ones and renamed over them (`ArchiveExtractor`); a library being reinstalled or removed leaves the installed list first |
| The key that signs exported apps is lost or replaced, so installed apps can never be updated | Key files are written whole and synced (`SigningKeyStore`, `SigningKeyRepository`), an existing one is never overwritten, and exports at the same time share one key |
| A cloned project holds a huge `nativeforge.json` (a few KB compressed) that fills the memory whenever the project list opens | Configurations over 1 MiB are refused before they are read |
| One LAN address keeps the remote server's bookkeeping growing | Connection counts are per address and dropped with the address's last connection |
| A cloned or copied project runs its build scripts as soon as the user taps Build | Projects that came from outside (clone, copied folder, folder opened in place) are recorded in `files/untrusted-projects.json` (`ProjectTrust`); their first build shows what will run (build script, custom flags, packages) and waits for "I trust it". Builds from Export and from the browser are refused or asked the same way. The record is outside the project, so a repository cannot mark itself trusted |
| Opening a cloned project makes clangd write files: `compilerFlags` in `nativeforge.json`, a `.clangd` file or a `compile_commands.json` in its build folder can hold `-MJ <file>` or `-Xclang -diagnostic-log-file`, which append to any file the IDE can write as soon as a source is opened, before any build | Until the user trusts the project, clangd gets only flags known to be harmless (`EditorFlags`: defines, include folders, warnings, the standard...), runs with `--enable-config=false` and ignores a database that came with the project (`BuildRequest.trusted`). No package is installed for it either |
| `nativeforge.json` hides what a build runs (line breaks, right-to-left marks, a dangerous flag after long padding) | The confirmation writes such characters out (`DisplayText`), lists targets and the program file too, and says how much was cut; control characters are removed from the project's name |
| `nativeforge.json` is a link, so saving the settings overwrites a file elsewhere | A link that leads out of the project is neither read nor written |
| Target names act as options (`-f...`) or name a program outside the build folder (`../../usr/bin/sh`) | `TargetNames` refuses both |
| Exported APKs pick up private files through links in `assets/` | Only regular files are bundled, and an `assets` folder that is itself a link is ignored |
| Web exports run injected script or reach the network | The page's Content-Security-Policy allows only its own inline script and style (SHA-256 hashes) and WebAssembly compilation (`default-src 'none'`); the app name and arguments are escaped. The in-app preview loads it as data in a WebView without file, content or network access |
| Build settings point outside the project (`../../`) | Program file, source folder and icon paths are resolved inside the project; a source folder outside it is not even listed (`Project.sourceDirectory`) |
| The editor opens a link to a private file | Links that leave the project are refused; binary and very large files are not opened |
| Other apps start IDE screens or read files | Every component except the launcher is `exported=false`; the app's FileProvider only shares `exports/` and `crashes/`; `allowBackup=false`. `ProgramFileProvider` (feature/runner) can name any file a program can read, but it is not exported either: another app gets read access to one URI only when a program calls `FileOpener` and the user picks that app in the chooser |
| Another app crashes the IDE by starting the launcher with extras it cannot unparcel | `MainActivity` reads its one extra inside a try and ignores unreadable intents |
| Uninstalling a package follows a folder link in it and empties the shared prefix | Package folders are removed with `SafeFiles.deleteTree` |
| Model or image files in a cloned project read other files (`"uri": "../../dev/zero"` in a glTF), exhaust memory or hang the viewer | `ModelLoader` reads regular files up to 256 MB, keeps glTF buffers in the model's folder, bounds every count before allocating (PLY, glTF accessors, TGA) and stops glTF node graphs after 100 000 visits. Material and image files follow the same folder rule and are limited to 64 MB; images are decoded at a reduced size within a fixed amount of memory |
| A model's indices point past its vertices, so OpenGL ES reads GPU memory out of bounds (driver crash) | `ModelLoader.validate` checks every index before the viewer uploads the mesh |
| A shared source `.zip` holds `..\..\file` names that Windows tools extract outside the folder | `SourceArchive` turns `\` and control characters in entry names into `_` |
| A program or build prints endless output without a newline | Process output is read in lines of at most 16 KB (`BoundedLineReader`) |
| Stopping a build leaves compilers running | Builds get SIGTERM first (make, ninja and cmake stop their children), then SIGKILL after 2 s |
| Export file names carry paths (`versionName` "1.0/../x") | `ExportValidator` refuses `/`, `\` and control characters in the version name and control characters in the app name |

### Starting programs at a high target SDK

On Android 10 and newer the IDE starts installed tools and built programs through `/system/bin/linker64`, because Android
refuses to execute files in app data to apps that target API 29 or newer. This changes how a program starts, not
which ones may: packages still need HTTPS and a SHA-256, untrusted projects are still not built, and a file without
execute permission is still refused. The preloaded library comes from the APK (a directory the app cannot
write to) and goes only into processes the IDE starts, never into the IDE itself or exported apps.

## Remote access (browser IDE)

Remote access (Home › cast icon) lets a browser on a computer use the IDE: the
phone runs an HTTPS server (`core/remote`) inside a foreground service. It is
off until the user starts it and stops itself after an idle time (30 minutes by
default) or from its notification.

| Risk | Protection |
| --- | --- |
| Someone on the network (or the internet) connects | Only peers on loopback, private LAN ranges, link-local, IPv6 ULA and 100.64/10 (Tailscale) are accepted, before anything is read (`NetworkPolicy.isLocalPeer`); a phone with a public address is not reachable |
| Other customers of the mobile carrier connect (carriers use 10/8 and 100.64/10 too) | Connections that arrive on a mobile data interface (as Android reports it, plus `rmnet*`, `ccmni*`, `v4-*`...) are closed before anything is read (`NetworkPolicy.isCellularInterface`), and those addresses are not shown. Wi-Fi, hotspot, USB tethering and VPNs (also over mobile data) still work |
| Eavesdropping or tampering on the Wi-Fi | HTTPS only (TLS 1.2/1.3) with an ECDSA P-256 key made on the device (`TlsIdentity`, `files/remote/tls.p12`). No CA signs it: the app shows its SHA-256 fingerprint for the user to compare with the browser's warning page |
| A browser connects without the user's consent | Every API call and WebSocket needs a session from pairing: an 8-character one-time code shown on the phone (~40 bits, 5 minutes; 5 wrong tries per address and 20 in all, so a stranger on the network cannot keep cancelling the owner's code) is exchanged for a 256-bit token (`AccessControl`) |
| Session theft from disk or scripts | Only the SHA-256 of each token is stored (`files/remote/browsers.json`); the cookie is `__Host-`, `HttpOnly`, `Secure`, `SameSite=Strict`; sessions lapse after 30 days, used or not, and can be revoked one by one or all at once, which also closes their connections (so does expiring) |
| A web page the user visits drives the IDE (CSRF, cross-site WebSocket, DNS rebinding) | State-changing requests and WebSocket upgrades need `Origin` equal to the server's own origin; the `Host` header must be an IP literal, `localhost`, `*.local` or `*.ts.net`; `SameSite=Strict` cookies. Cookies ignore the port, so requests that `Sec-Fetch-Site` marks as coming from another origin, such as a server of another app on the phone, are refused too |
| Script injection into the page | Strict CSP (`script-src 'self'` plus the hash of the one inline import map, no `eval`), `frame-ancestors 'none'`, `nosniff`, `no-referrer`; all scripts are bundled in the APK (no CDN), pinned by SHA-256 in `core/remote/web/vendor.sha256` |
| File requests reach private app files (keys, tokens, other apps' data) | File API paths are relative to one project folder; absolute paths, `..`, NUL and anything whose canonical path (links followed, also links to files that do not exist yet) leaves the project are refused (`ProjectFiles`, `SafeFiles.resolveInside`); links that lead outside are not listed |
| A search with a runaway regular expression keeps the phone busy | One search at a time, stopped after 10 s (`SearchApi`) |
| Git from the browser leaks the user's sign-in | The phone runs git with the sign-ins saved there; no route returns or accepts them (`GitApi`), and only HTTPS addresses can be cloned |
| Malformed or huge requests | Request head ≤ 16 KB and must arrive within 20 s once started (slow-loris), body ≤ 64 KB before pairing and ≤ 32 MB for a paired browser, no chunked bodies, duplicate `Host`/`Content-Length` refused, WebSocket messages ≤ 8 MB with masking enforced and 64-bit lengths checked, at most 48 connections and 32 per address (an IPv6 /64 counts as one), idle connections of browsers not signed in closed after 10 s |
| A peer stops reading (a sleeping laptop, or on purpose) or trickles its TLS handshake, holding connections and blocking builds, terminals and Stop | A write that makes no progress for 15 s, a handshake over 20 s, or a goodbye over 1 s ends the connection (`GuardedConnection`, checked every second); closing never waits for a blocked sender |
| A bug or a hostile message crashes the app | Errors in a connection or a WebSocket listener close that connection only; nothing escapes the worker threads, running out of memory or stack included (on Android an uncaught exception on any thread ends the app) |

Streamed graphical programs use the same paired WebSocket (`/ws/screen`); the
off-screen display is private to the app, and the program's process takes
input only from a local socket that refuses other apps' user ids.

A paired browser can do everything the app can, including opening a terminal,
so it is as trusted as the phone's own screen. Pair only your own computers.
Browsers send cookies to every port of an address: do not open HTTPS servers of
apps you do not trust on the phone's address in a paired browser.
To work away from home, use a VPN such as Tailscale or WireGuard on both
devices; never forward the port on a router.

## What it cannot protect against

Building and running a project executes its code with the IDE's own
permissions: CMake configure scripts, Makefile recipes, `build.ninja` commands
and the program itself can read and change everything the IDE can (projects,
the toolchain, git settings). Android's sandbox still keeps them away from
other apps and from system files. **Only build code you trust**, and read a
cloned project's build scripts first. Trust covers the project from then on:
changes a later pull brings to its scripts or `nativeforge.json` are not asked
about again.
