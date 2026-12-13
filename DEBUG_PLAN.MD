# Sen 1.0 — Audit / Debug Plan

What this repo does: Sen is a desktop app for Linux that talks to Zalo. It has three parts: a Qt/C++ window app (`Sen-1.0/src/`), a Rust helper library (`chatplus-rust/`), and a C++ call engine (`Sen-1.0/engines/zcall-cpp/`). Load assumed: **one person, one computer, one app window** at a time, plus the call-engine helper programs the app starts. It is not a server for many users, so I did not judge it by server load. But one user can still lose messages, lock themselves out, or fill their disk — those count as must-fix here.

Version note: **1.3.1** is the version of this tree per `Sen-1.0/CHANGELOG.md` (`## [1.3.1]`) and `project(sen VERSION 1.3.1 …)` in `Sen-1.0/CMakeLists.txt`. Upstream tags up to `v1.5.2` exist but are not in this tree — do not bump this tree to them here. Flatpak still points at external tag `v1.2.6` (`Sen-1.0/packaging/flatpak/io.github.cpfriend1721994.zalos.yml`).

## Must fix

1. **A release build cannot finish** (`Sen-1.0/.github/workflows/ci.yml:57,198,275`)
   - **What this is:** The automatic release system (CI = a robot that builds and packages the app on every version tag).
   - **Problem:** It runs `packaging/deb/build-deb.sh`, `packaging/appimage/build-appimage.sh`, and `packaging/rpm/build-rpm-prebuilt.sh` — none of these files exist; the folders are empty. It also reads the version with `project(zalos VERSION…)`, but the file now says `project(sen VERSION 1.0…)` (`Sen-1.0/CMakeLists.txt:2`), so the version comes out empty and the release stops with "Version mismatch". Verified by listing the empty folders and reading both lines.
   - **Fix:** Restore the missing build scripts (or point CI at the real ones), and change the two `project(zalos` searches (ci.yml:198, `snap/snapcraft.yaml:46`) to `project(sen`.
   - **If we skip it:** No package can be released from this code as-is. The robot fails every time.

2. **`cmake --install` fails, and packaged apps silently lose the Rust library** (`Sen-1.0/CMakeLists.txt:353,184-195,325-339`)
   - **What this is:** `cmake --install` copies the built app into place. Every distro package (deb, RPM, Flatpak…) uses it.
   - **Problem:** Line 353 installs `assets/fonts/SenEmoji-CBDT.ttf`, but the file on disk is named `ZalosEmoji-CBDT.ttf` — I listed the folder; `SenEmoji-…` is not there. So install stops with "cannot find file". Separately, `libchatplus_core.so` is built next to the app but no install rule copies it, so packaged installs run without the Rust part (the app falls back to C++ silently).
   - **Fix:** Rename the font file to `SenEmoji-CBDT.ttf` (one name change), and add one install line for `libchatplus_core.so` next to the `sen` program.
   - **If we skip it:** Every distro package build fails at install; if that is worked around, users get a slower app with no Rust core and no error message.

3. **Self-update installs a downloaded package with admin rights and no hash check** (`Sen-1.0/src/core/network/zalo_client_profile.cpp:1735-1738`, install at `:1661-1733`)
   - **What this is:** The app can update itself. For `.deb`/RPM it runs the installer with `pkexec` (pkexec = "ask for admin password, then run").
   - **Problem:** If the release has no `SHA256SUMS` file (the list of expected hashes — a hash is a fingerprint of a file), the code calls `applyPackage()` straight away. So a release with a package but no sums file gets installed with admin rights, contents unchecked. A tampered download would be installed too.
   - **Fix:** Fail closed: if the sums address is empty, show "cannot verify" and delete the download. The verify code already exists a few lines below (`:1756-1762`); copy that shape. Also take only the file name from the server-given name (`QFileInfo(name).fileName()`, `:1584`) so a name like `../../x` cannot escape the download folder.
   - **If we skip it:** One bad or incomplete release turns "Update" into admin-level code execution on the user's PC.

4. **Switching account keeps the old account's sync marks — the new account loses old chat history** (`Sen-1.0/src/core/offline/offline_store.cpp:728-758`, used at `mobile_history_sync.cpp:1833-1855`)
   - **What this is:** When a new account logs in, `bindOwner()` wipes the old account's cached messages. A "checkpoint" is a saved mark: "history already fetched up to time T".
   - **Problem:** The wipe list (`clearCache()`, `:752-755`) deletes messages, conversations, profiles, and more — but not the `sync_checkpoints` table. Case: account A synced up to T. Log in as B. B has a chat whose last message is older than T and not in the cache. The sync code sees `lastTs ≤ T`, calls it "up to date", and never fetches it. That history stays missing until a newer message arrives.
   - **Fix:** Add `"sync_checkpoints"` to the table list at `:752-755`. One line.
   - **If we skip it:** The second account on a shared profile permanently misses old conversations, with no error shown.

5. **A scheduled message you "cleared" by logging out sends itself at next login** (`Sen-1.0/src/core/network/message_scheduler.cpp:66-70`, reload at `:44-64`)
   - **What this is:** Users can schedule a message for later. The list is saved in settings so it survives a restart.
   - **Problem:** `clear()` empties the list in memory but never saves that fact. Case: schedule "hi" for tomorrow → log out (logout calls `clear()`, `zalo_client.cpp:1043`) → log back in → the saved list is loaded again → at the due time the message sends, even though the user logged out and it was cleared. The in-memory list also only grows: sent/cancelled items are removed from disk (`save()`, `:157-167`) but never from memory.
   - **Fix:** Call `save()` as the last line of `clear()`; drop sent/cancelled items from memory after saving.
   - **If we skip it:** Messages can be sent that the user believes are gone — the worst kind of surprise for a chat app, possibly to the wrong account.

6. **Bad short input crashes the whole app from inside the Rust library** (`chatplus-rust/src/ffi.rs:84-88,136-138,320-322`)
   - **What this is:** FFI = the Rust library is called from C++. `ffi.rs` cuts hex text two characters at a time (`&text[i..i+2]`) and cuts a color code at fixed spots (`&seed[1..3]` etc.).
   - **Problem:** An odd-length hex string (e.g. `"abc"`) makes the last cut run past the end; a short or non-ASCII seed (e.g. `""`) breaks the fixed cuts. Rust panics, and a panic across the C++ boundary with no `catch_unwind` (there is none in this file — verified) aborts the process. The C++ app dies with no message.
   - **Fix:** Use the checked decoders that already exist in the same crate (`crypto.rs:18-26`): decode from bytes in steps of 2 and return empty on bad input; read the seed with `strip_prefix('#')` + `get(..6)` and fall back to the default color.
   - **If we skip it:** One malformed value from the network or a settings file kills the app mid-chat, and the crash looks like a C++ bug, so nobody will look in the Rust code first.

7. **The documented one-command build only works on the author's PC — and can delete the wrong folder** (`Sen-1.0/scripts/build-sen.sh:7-14,31-49`; loader at `rust_config.cpp:34-35`)
   - **What this is:** `build-sen.sh` is described in README-SOURCE as the way to build a zip of the app.
   - **Problem:** Three faults, all verified by reading: (a) default paths are hard-coded to `/home/dang/…` (`:7-9`), and `rm -rf "$STAGE"` (`:12`) runs on whatever `SEN_STAGE` is set to — set it to `/` or `$HOME` and it deletes that. (b) Lines 31-33 copy files *from* `$PKG` before `$PKG` is created (`:47`), so a fresh machine fails at once. (c) It ships the Rust library as `libsen_core.so` (`:49`), but the loader only looks for `libchatplus_core.so` (`rust_config.cpp:34`) — even a "successful" build ships a Rust core the app never loads.
   - **Fix:** Default paths relative to the script (or `mktemp -d`); guard the delete (`[ -n "$STAGE" ] && [ "$STAGE" != "/" ]`); `mkdir -p "$PKG"` before the copies; keep the name `libchatplus_core.so`.
   - **If we skip it:** Anyone else building from source either fails, loses files to `rm -rf`, or ships a silently degraded app.

8. **App-lock waiting time resets when you restart the app; 4-digit codes allowed** (`Sen-1.0/src/core/platform/app_lock.h:21-24,57-62`; `app_lock.cpp:117-135`)
   - **What this is:** The PIN lock: 5 free tries, then a 30-second wait. Tries and wait-until are kept only in memory (RAM).
   - **Problem:** Case: 4-digit code, 10,000 possibilities. Type 5 wrong codes → 30 s wait → quit and reopen the app → tries are back to 0. Repeat: all 10,000 codes tried in about 2,000 restarts. The strong hash (120,000 rounds) does not matter when the space is only 10⁴.
   - **Fix:** Save the try count and wait-until time in settings on each failed try, load them in the constructor, clear on success. Smallest version: raise `kMinLength` to 6 and persist the two numbers.
   - **If we skip it:** The lock slows an attacker by minutes, not hours — it only stops casual peeking, which is not what the settings screen promises.

## Should fix

9. **Call-engine input buffer grows until the process runs out of memory** (`Sen-1.0/engines/zcall-cpp/engine/src/wire/ipc_crypto.cpp:96-114`)
   - **What this is:** `FrameParser` collects bytes from the other program until a `$` (or newline for the first token line) appears.
   - **Problem:** Nothing caps the buffer. A peer that streams bytes with no `$` and no newline makes `m_buf` grow forever, until the OS kills the process. Real frames from our own code are under ~4 KB (the sender at `ipc_link.cpp:83-91`).
   - **Fix:** If `m_buf.size()` passes 64 KiB, clear it and report an error frame. A few lines.
   - **If we skip it:** A stuck or hostile local process hangs up every call by exhausting memory, with no error in any log.

10. **Video frame pieces have no cap — one endless frame eats all memory** (`Sen-1.0/engines/zcall-cpp/engine/src/wire/video.cpp:32-55`)
    - **What this is:** Incoming video arrives in pieces; the code stores pieces per timestamp until the "last piece" marker arrives. The number of *frames* waiting is capped at 30 (`:39-42`).
    - **Problem:** The number of *pieces in one frame* is not capped. A peer sending endless pieces with the same timestamp and never the marker grows the map without bound; the frame-count cap never fires because no new timestamp arrives.
    - **Fix:** Cap pieces per frame and total bytes (e.g. 4,096 pieces / ~4 MiB); drop the frame and count it as dropped past that.
    - **If we skip it:** One bad peer OOM-kills (out-of-memory) the call engine mid-call.

11. **While waiting for a reply, the chat socket throws away other incoming messages** (`chatplus-rust/src/mobile_protocol/socket.rs:147-157,265-284`)
    - **What this is:** The phone-protocol socket sends one request and waits for its answer. The struct even has an `events` channel meant to carry other pushes (new messages, presence).
    - **Problem:** The sender end of that channel is created, never stored, and dropped when `connect()` returns — so the channel is dead from the start. During the wait, every message that is not the expected reply is decrypted and discarded. Case: a new message arrives a millisecond before the reply you asked for → it is gone, unrecoverable.
    - **Fix:** Store the sender in the struct and forward non-matching items to it (or queue them on the struct). Delete the no-op `events_sender_hint` (`:323-330`).
    - **If we skip it:** Messages silently vanish depending on timing — rare, impossible to reproduce on demand, and the user blames the other side.
    - **Decision (option 4 — status quo + refetch):** `MobileSocket` has no production caller: its only entry is the Rust-internal `send_text`, reachable solely via the `cp_mobile_call` FFI op, which no C++ code calls. The app's live pushes arrive over the separate C++ websocket (`ZaloSession::messagesReceived`), which duplicates anything the one-shot socket sees during its ≤8s wait; gaps are covered by history refetch. So no delivery routing was built. The `events` channel is now bounded (1,000, drop-oldest + log, never blocks the socket) so even a future caller cannot accumulate unboundedly. Revisit if `cp_mobile_call` gains a real caller — then piggyback pushes on the `sendText` reply.

12. **Downloaded backup is checked, found wrong, and used anyway; downloads have no size limit** (`Sen-1.0/src/core/sync/mobile_history_sync.cpp:1074-1075,1112-1202`; `zalo_client_media.cpp:227-266`)
    - **What this is:** The phone-backup file download computes expected size and an MD5 hash (a fingerprint), and `downloadToFile` streams chat files/videos to disk.
    - **Problem:** On size or hash mismatch the code only writes a log line, then decrypts the corrupt blob anyway. `downloadToFile` has no size cap at all — a server that streams forever (trickle a little, beat the transfer timeout) fills the disk until the write fails. The same file already has the safe pattern: `fetchBytes` aborts at 64 MB (`zalo_client_media.cpp:28-47`).
    - **Fix:** `fail()` before decrypting when size/hash mismatch; in `downloadToFile`, abort when received bytes pass a per-caller cap (copy the `fetchBytes` shape).
    - **If we skip it:** Corrupt backups produce garbage or failed syncs that look like server bugs, and one bad video link can fill the user's disk.

13. **Scrolling old messages stops forever when many share the same timestamp** (`Sen-1.0/src/core/offline/offline_store.cpp:1007-1014`; caller `zalo_client_cache.cpp:140-149`)
    - **What this is:** The cache loads messages in pages: newest 200, then older ones by timestamp.
    - **Problem:** Case: 250 cached messages all with time X (a bulk import or sync with coarse times). Page 1 returns the newest 200, all at X. "Load older" asks for `ts <= X LIMIT 201` — the same newest 201 rows — the merge drops duplicates, the count does not change, and it returns false. The oldest 49 at time X can never be reached by scrolling.
    - **Fix:** Page by `(timestamp, rowid)` instead of timestamp alone: pass the oldest row id too, query `(ts < :before) OR (ts = :before AND r < :beforeRowid)`.
    - **If we skip it:** Old messages in imported chats are unreachable in the UI, and every scroll retry re-runs the same query for nothing.

14. **Rust tests exist but nothing ever runs them** (`Sen-1.0/CMakeLists.txt:186-195`; no `cargo test` anywhere — verified by grep over workflows, compose file, and scripts)
    - **What this is:** The Rust crate has inline tests, including for crypto code. The build only runs `cargo build --release`.
    - **Problem:** Finding 6's crash shows why this matters: the FFI code has no tests at all, and even the tests that exist never run in CI or locally, so they rot silently. A broken crypto test looks green forever.
    - **Fix:** Add one `cargo test` step to CI (and to the compose `test` service). No new test code needed to start.
    - **If we skip it:** Rust regressions are found by users, in production, as crashes — see finding 6.

15. **Opening Settings → Storage freezes the window while it walks the whole cache** (`Sen-1.0/src/core/fs/file_utils.cpp:29-58`; caller `zalo_client_profile.cpp:1937-1949`)
    - **What this is:** `getDirectorySize` walks a folder tree counting files. It is called directly from the window code (QML button), so it runs on the screen thread. Its `workers` parameter is stored and never used.
    - **Problem:** With tens of thousands of cached avatar/download files, the walk takes seconds; the window cannot redraw or react, and it re-walks on every refresh. The async pattern already exists in the same area (`storage_manager.cpp:153-168`, `pruneAsync`).
    - **Fix:** Run the walk on a thread pool and emit a done-signal (copy `pruneAsync`'s shape); delete the unused `workers` parameter.
    - **If we skip it:** The settings screen freezes on exactly the machines with the biggest caches — the ones whose owners open it.

16. **The user installer forgets the audio engine; the uninstaller leaves files behind** (`Sen-1.0/scripts/install-user.sh:34-40`; `uninstall-user.sh:4-8`)
    - **What this is:** `install-user.sh` copies the app into `~/.local`. It looks for both call engines under `build/engines/zcall-cpp/engine/`.
    - **Problem:** `sen-call-audio` is built under `…/audio/`, so it is never copied — calls are dead after a "successful" install, with no warning. The Rust library is likewise never copied. `uninstall-user.sh` removes the binary and icon but leaves `~/.local/libexec/sen/` forever; nothing in the tree references the uninstaller (verified by grep), so it is dead code as shipped.
    - **Fix:** Map each engine to its real build folder, copy `libchatplus_core.so` next to `sen`, add the `libexec` folder to the uninstaller — or delete the uninstaller.
    - **If we skip it:** Users who follow the documented install get broken calls and leftover files; the script reports success either way.

## Nice to have

17. **Dead helpers that build a whole folder tree in memory** (`Sen-1.0/src/core/fs/file_utils.cpp:90-119`, declared `file_utils.h:40-42`)
    - **What this is:** `getDirectoryTree` (unbounded recursion by default) and `cleanCacheDirectory`. Grep over all of `src/` including QML shows their only caller is one test (`test_system.cpp:1561`) — verified.
    - **Problem:** No production use, but the trap ships: any future caller with default arguments on a big tree (say `~/`) builds the entire subtree in RAM — the same freeze class as finding 15, pre-built.
    - **Fix:** Delete both functions and their test (~30 lines). `getDirectorySize` covers the real need.
    - **If we skip it:** Dead code still gets reviewed, compiled, and one day called by mistake.

18. **The same Docker build block is copied in two files, and version names have drifted apart** (`Sen-1.0/Dockerfile.ubuntu:68-117` ≈ `Sen-1.0-Dockerfile:64-113`)
    - **What this is:** Both Dockerfiles build Qt 6.8.3 and FFmpeg from source. I diffed them: the blocks are identical except one pip flag, which already diverged.
    - **Problem:** Bump Qt in one file and the other keeps shipping the old stack. Same drift elsewhere: version is 1.0 in `CMakeLists.txt:2` but 1.3.1 in the RPM spec and Nix file, v1.2.6 in Flatpak; four packagers pass `-DZALOS_QML_AOT=ON`, but the option is now `SEN_QML_AOT` (`CMakeLists.txt:294`), so it silently does nothing.
    - **Fix:** Keep one Dockerfile (delete the root duplicate) or extract the shared block into one init script; rename `ZALOS_QML_AOT` → `SEN_QML_AOT` in the four packagers; take the version from `project()` where possible. The deb/RPM test scripts (`test-deb.sh`, `test-fedora-rpm.sh`) are subsets of `test-deps.sh` — delete them and use its `TARGET=` mode.
    - **If we skip it:** Each fix must be made twice (or is forgotten once), and packages report versions that do not match the app.

19. **Release tools are downloaded with no checksum, on the machine that holds the signing keys** (`.github/workflows/ci.yml:117,137-155,249-283`)
    - **What this is:** CI downloads `appimagetool` from a moving "continuous" download address, marks it executable, and runs it. The same runner holds the GPG private key used to sign packages.
    - **Problem:** No hash or signature is checked. If that download is replaced or retagged, unknown code runs next to the signing key. Same pattern: untagged `tonistiigi/binfmt` run with `--privileged`, unpinned `pip3 install aqtinstall`, FFmpeg tarball with no checksum, floating base images (`ubuntu:24.04`, `nixos/nix:latest`).
    - **Fix:** Pin each tool by version/digest and check `sha256sum -c` before running it; pin base images and actions by digest (Dependabot can bump them).
    - **If we skip it:** One upstream compromise becomes a compromised signed release. Probability is low; the blast radius is total.

20. **Call-engine encryption has no tamper check and a fixed zero starting block** (`engines/zcall-cpp/engine/src/wire/ipc_crypto.cpp:22,42-77`; token sent in plain text at `ipc_link.cpp:28-33`)
    - **What this is:** The app and the call engine talk over local ports, encrypted with AES-CBC (a cipher mode) with a fixed all-zero IV (initial value) and a session token sent as a plain line.
    - **Problem:** With no MAC (message authentication code — a tamper seal), flipped bits in the ciphertext predictably flip bits in the next plaintext block, and nothing notices before JSON parsing. A local process that grabs the expected port first receives the token. The test suite locks this weak format in with golden vectors (`test_call_wire.cpp:103-108`).
    - **Fix:** Both ends must change together: random IV per message + HMAC-SHA256 seal (or switch to AES-GCM). This is a protocol change, not a one-liner — do it as its own task.
    - **If we skip it:** Any local process can read or tweak call signalling. On a single-user desktop this needs a local attacker already — which is why this is last, not first.

21. **Opening a huge chat loads every message into RAM** (`src/core/models/message_model.cpp` `loadConversation`/`mergeMessages`; `src/core/network/zalo_client_cache.cpp` `evictColdThreads`)
    - **What this is:** Incoming/history batches merge uncapped into the model store; opening the thread swaps the whole store into the active list. Inactive threads are trimmed to 100 by eviction, but the active thread is never trimmed.
    - **Problem:** A 50,000-message thread keeps ~50–100 MB of `MessageItem` heap resident (472 B inline each plus ~13 heap strings per item), even though SQLite stores everything and the cache page on open is only 200 rows. Verified by `testHistoryImportMemoryFootprint`: selecting the thread shows all 500 imported messages, not the newest 200.
    - **Proposal (not implemented):** Restore the 200-item active window: trim the thread store to the newest 200 at select time (before `loadConversation`), and let the existing strict `(timestamp,rowid)` paging (`loadOlderFromCache`) and `revealMessage` range-loading page older rows in on demand. Watch for model-row actions on trimmed messages (recall/edit need fetch-by-id) and unread-marker placement when its row is trimmed out.
    - **If we skip it:** One very large chat inflates RAM for the whole session; the 200-row cache page gives a false sense of bounding.

Verdict: Fix 1–3 first — today this tree cannot produce a trustworthy release at all; then 4–8, which are user-visible data and security bugs hiding behind silent fallbacks.

Lean: -150 lines, -0 dependencies possible.

Not checked: I did not build or run anything (read-only audit); the large bodies of `zalo_session.cpp` and `zalo_client_profile.cpp` were read at the session/crypto/download paths only, the social/profile bulk was skimmed via grep; QML screens were not read fully; `bundle-qt6.sh` internals and `flake.lock` freshness were skipped. Possibly 5–10 smaller findings were left out to stay under 20.

## CI never run — first-pipeline checklist (changes since 47a3e94)

Nothing below has run in GitHub Actions. Watch these steps on the first pipeline run, in pipeline order:

- [ ] **Heads-up (pre-existing, not a regression):** the `package` matrix calls `packaging/deb/build-deb.sh`, `packaging/appimage/build-appimage.sh`, `packaging/rpm/build-rpm-prebuilt.sh`, `packaging/nix/build-nix.sh`. **Now present:** `packaging/appimage/build-appimage.sh` (written, see last bullet) and `packaging/appimage/AppRun` (restored from the flattened root copy, `100755`, contents unchanged, `5f5715c`). **Still missing:** `packaging/deb/build-deb.sh`, `packaging/rpm/build-rpm-prebuilt.sh`, `packaging/nix/build-nix.sh` (plus compose-only `packaging/rpm/build-rpm.sh`) — so the ubuntu Build step still fails at `build-deb.sh` (first in its `&&` chain) and the nix targets fail at `build-nix.sh`, before anything below is exercised. Finding 1's fix (version reads) landed; three of the four scripts did not.
- [ ] `release-gate`: `actions/checkout` now pinned by commit SHA (as are **all** `uses:` in `ci.yml`); new Rust tests step runs `cargo test` (manifest path or `../chatplus-rust` fallback, #14 / `7c57ecc`).
- [ ] `package` (ubuntu targets): binfmt step now pulls `tonistiigi/binfmt:qemu-v10.2.3@sha256:400a…` (#19 / `3dad40d`); `actions/cache` + `docker/login-action` SHA-pinned, jet lag notwithstanding.
- [ ] `package`: "Cross-package AppImages" step verifies the pinned appimagetool SHA-256 with `sha256sum -c` before running it. It now downloads the **tagged 1.9.1 release** (not the moving `continuous`) — x86_64 asset SHA-256 `ed4ce84f…` (`850a260`); fails closed if that file changes; bump the hash in `ci.yml` deliberately.
- [ ] `base-images` workflow (push to main, triggered by the Dockerfile changes): `Dockerfile.ubuntu` base pinned by digest, `aqtinstall==3.3.0`, FFmpeg 7.1.5 tarball checked against SHA-256 `597acc9d…`; `Dockerfile.nix` base `nixos/nix:latest`→`2.36.0`. Note: `base-images.yml`'s own `docker/*` actions (`setup-qemu`, `setup-buildx`, `login`, `build-push`) are now SHA-pinned with tag comments (`011160e`); its `actions/checkout@v7` was left as-is.
- [ ] `release`: "Verify version matches tag" now reads `project(sen VERSION 1.3.1 …)` — the tag must be `v1.3.1` or the job stops with "Version mismatch" (#1 / `d8c3905`, version restored in `9baf2c6`). `actions/download-artifact` + `softprops/action-gh-release` SHA-pinned.
- [ ] `publish-repo`: the GPG-signing container is now `ubuntu:24.04@sha256:168a88cc…`; Pages actions (`configure-pages`, `upload-pages-artifact`, `deploy-pages`) SHA-pinned.
- [ ] `publish-snap`: `snapcore/action-build`/`action-publish` SHA-pinned; `snap/snapcraft.yaml` passes `-DSEN_QML_AOT=ON` (was the no-op `-DZALOS_QML_AOT=ON`, #18 / `ed33712`) and takes its version from `project(sen`.
- [ ] Compose-only (not run by CI): `test-fedora-rpm`, `test-fedora-rpm-latest`, `test-deb-ubuntu2404`, `test-deb-ubuntu-latest` now run `scripts/test-deps.sh` with `TARGET=rpm|deb` — `scripts/test-deb.sh` and `scripts/test-fedora-rpm.sh` are deleted (#18). Note `test-deps.sh` does not repeat the old scripts' QML-AOT-symbol grep.
- [ ] Manual scripts (never in CI): `scripts/build-sen.sh` got portable defaults, a guarded `rm -rf`, `mkdir` before copies, and ships `libchatplus_core.so` (#7 / `e786e39`); `scripts/install-user.sh` now installs the real engine paths + Rust lib and fails on missing files, `uninstall-user.sh` removes `~/.local/libexec/sen/` (#16 / `1cff813`). Test both by hand on a clean account.
- [ ] Packagers changed alongside: `packaging/rpm/zalos.spec` and `default.nix` pass `-DSEN_QML_AOT=ON` and carry `Version: 1.3.1` again (`ed33712`, restored in `9baf2c6`); the Flatpak manifest's external `v1.2.6` tag/commit were left as-is (no `v1.0` upstream tag exists to point at).
- [x] **Local AppImage build (not CI, no Docker):** `packaging/appimage/build-appimage.sh` now exists (Release build → `cmake --install` into an AppDir with `sen`, `libchatplus_core.so`, both engines under `usr/libexec/sen/`, fonts/icon/.desktop, a `usr/bin/zalos` symlink for the unmodified AppRun, Qt bundled via `packaging/common/bundle-qt6.sh --build-icu-shim`, pinned appimagetool 1.9.1 with `sha256sum -c`) — `4dcd312`, which also fixes the metainfo install filename (`io.…sen.metainfo.xml` → the file that exists, `io.…zalos.metainfo.xml`; `cmake --install` failed without it). Updates since: `bundle-qt6.sh` excludes `libmvec.so*` so glibc-family libraries come from the user's system (`8322a80`); the script bundles the OpenH264 runtime (`libopenh264.so.8` into `usr/lib/qt6-fallback/lib/`, copied under its SONAME because sen `dlopen()`s it — bundle-qt6's ldd collection cannot see it) and fails with a clear message if the headers or runtime library are missing (`17612cd`); it also fails loudly if `libchatplus_core.so` is absent from the AppDir, instead of silently shipping without the Rust core when cargo is missing (`b7768da`). Ran the final script here (aarch64, system Qt 6.8.2, after installing `libopenh264-dev` on this host): produced `dist/Zalos-1.3.1-aarch64.AppImage` (65 MB, gitignored). Verified by extraction: **160 ELF files, `ldd` reports nothing "not found" on this host**; extracted `AppRun --check-deps` exits 0 (`qt 6.8.2 (bundled)`, `openh264 2.6.0`, `call-engine …/usr/libexec/sen/sen-call` found, `audio.opus/pulse-simple/pulse` reported by executing `sen-call-audio`; the bundled `libopenh264.so.8` itself also loads when pointed at via `SEN_OPENH264`); extracted `AppRun --test-gui` exits 0 with `[rust-core] loaded=1 path=…/usr/bin/libchatplus_core.so`. **Glibc floor is now 2.39** (was 2.41 via bundled `libmvec.so.1`): the app's own binaries need at most `GLIBC_2.38` (`libchatplus_core.so` 2.35, `libopenh264.so.8` 2.34), and the highest requirement among all bundled ELFs is `GLIBC_2.39` (bundled `libx265.so.215`), so this artifact needs glibc ≥ 2.39. Also restored in `5f5715c`: `scripts/core-synced-version` and `engines/zcall-cpp/LICENSE` from their flattened root copies (contents unchanged; the top-level `Sen-1.0-LICENSE` was left at the root — nothing tracked references `Sen-1.0/LICENSE`).
- [ ] **Could not verify (AppImage):** anything in GitHub Actions (still never run) or Docker (no docker here — the `Dockerfile.ubuntu` container path, x86_64 build, and arm64 cross/binfmt are untested; this build is native aarch64 with Debian Qt 6.8.2, not Qt 6.8.3 from `/opt/qt6`); running on a clean machine/other distro (here, libraries `bundle-qt6.sh` excludes — OpenSSL, PulseAudio, opus, … — resolved from the host); a real call (no peer/camera/mic available here — `--check-deps` now reports `openh264 2.6.0` locally, but no actual video encode/decode between two endpoints was run; no D-Bus session, only `--test-gui`/`--check-deps` under offscreen/xcb, not a Wayland session); deb/rpm/nix targets (their build scripts still do not exist).
- [ ] **`appimage.yml` first run — expected failures, in order** (`.github/workflows/appimage.yml`, workflow_dispatch only, x86_64 + aarch64 container jobs on the GHCR base image; written `652981d`, YAML parsed with python3-yaml and its `run:` blocks pass `bash -n`, **not executed in Actions**): **1.** Container pull of `ghcr.io/<owner>/zalos-ubuntu:24.04` fails — `base-images.yml` has never run, so the image does not exist yet (run it first; also GHCR visibility/auth and lowercase-owner naming can bite here). **2.** The aarch64 job may never start if the `ubuntu-24.04-arm64` hosted runner is unavailable for this repo/account (the x86_64 job proceeds independently, `fail-fast: false`). **3.** The Rust step: rustup download inside the container (network; `--default-toolchain stable` is unpinned) and whether the fetched toolchain satisfies `chatplus-rust`'s dependencies — untested; note the image has no cargo, so without this step CMake would silently skip the Rust core, which `build-appimage.sh` now fails loudly on instead (`b7768da`), and the workflow re-checks the AppDir for `libchatplus_core.so`. **4.** First compile against `/opt/qt6` Qt 6.8.3 with `SEN_QML_AOT=ON` in the container (only system Qt 6.8.2 was tested here), including `bundle-qt6.sh`'s ICU-shim generation against the container's ICU (it falls back to copying Qt's ICU libs if no shim symbols match). **5.** appimagetool's own downloads at packaging time: the pinned 1.9.1 asset (arch from `uname -m`, hashed) and its unpinned type2-runtime `continuous` download; the missing-`appstreamcli` AppStream warning is expected and non-fatal (seen locally). **6.** The OpenH264 copy step in the container layout (`libopenh264-dev` is in the image, expected under `/usr/lib/<triplet>/libopenh264.so.*` found via glob/`ldconfig`/`readelf` SONAME) — plausible, but unverified in that image.
