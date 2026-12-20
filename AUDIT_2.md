What this repo does: Sen is a Linux desktop Zalo client (Qt 6 / QML + C++ core, with a Rust helper library for crypto/protocol setup). Assumed load: one desktop user, one GUI process with worker threads, local SQLite history and QSettings, talking to Zalo over HTTPS/WebSocket.

## Must fix

**1. Locked keyring is treated as "no key", so scheduled messages and the V2 sync identity can be silently replaced** — `Sen-1.0/src/core/platform/secret_store.cpp:48-68`, `Sen-1.0/src/core/network/message_scheduler.cpp:45-65, 147-168, 301-312`, `Sen-1.0/src/core/sync/mobile_history_sync.cpp:690-715`
- What this is: Secret Service `SearchItems` returns unlocked items first and locked items second; `secretServiceRead` only reads the first list and never unlocks anything. `SecretStore::read` returns an empty array for both "no key" and "key exists but could not be read".
- Problem: if the app starts before the keyring daemon is ready or while the collection is locked, `MessageScheduler::schedulerKey()` generates a new random key, caches it for the process, and `setAccount` decrypts the old `scheduler/<uid>` value to empty — pending messages disappear, and the next `save()` overwrites the old ciphertext. `loadOrCreateV2IdentityKey` has the same ambiguity and stores a new identity key. Existing tests run without a keyring, so the fallback file hides this.
- Fix: make `SecretStore::read` distinguish found / missing / temporarily unavailable; read the locked list and call Unlock (or use libsecret); only generate a replacement key on "missing". On "unavailable", keep the cached key and skip `save()` instead of overwriting. Add a test with read-fails-then-recovers.
- If we skip it: a keyring startup race or lock can silently erase scheduled messages and change the sync identity with no error shown.

**2. Screenshots and other private temp images are world-readable, predictably named, and screenshots are never cleaned up** — `Sen-1.0/src/core/network/zalo_client_profile.cpp:787-790, 2081, 2233, 2691`, `Sen-1.0/src/core/platform/storage_manager.cpp:197`, `Sen-1.0/src/core/call/camera_sender.cpp:258-259`
- What this is: screenshots, clipboard pastes, print images and (when `XDG_RUNTIME_DIR` is missing) camera captures are written as `/tmp/sen_shot_<ms>.png`, `/tmp/sen_paste_<ms>_<n>.png`, `/tmp/sen_print_<ms>.png`.
- Problem: `QImage::save`/`QFile` creates these with the default umask (typically 0644), so other local users can read a full-screen chat screenshot while it exists. `cleanTemporaryFiles` removes `sen_paste_*`/`sen_print_*` only after 15 minutes and has no `sen_shot_*` filter at all, so screenshots stay in `/tmp` until reboot; sent screenshots are never removed by `executeScreenshotCapture`.
- Fix: put these files in a per-user 0700 directory (prefer `XDG_RUNTIME_DIR`, otherwise a private `QTemporaryDir`) with random names, remove them after upload/print finishes, and add `sen_shot_*`/`sen_screen_*` to orphan cleanup. Add a small permission/cleanup test.
- If we skip it: private chat screenshots and clipboard images leak to other accounts on shared machines and accumulate in `/tmp`.

## Should fix

**3. Keyring D-Bus calls block the GUI thread for seconds on a slow daemon** — `Sen-1.0/src/core/platform/secret_store.cpp:20, 39-74, 130-172`
- What this is: synchronous `QDBusInterface::call` with a 1500 ms timeout per call; `SecretStore::read/write` are called directly from `MessageScheduler` and `MobileHistorySync` UI paths.
- Problem: if `org.freedesktop.secrets` is registered but slow or waiting on a prompt, a read does `OpenSession` + `SearchItems` + `GetSecret` (up to ~4.5 s) and then falls through to KWallet (`networkWallet` + `open` + `readPassword`, another ~4.5 s) — about 9 s of frozen UI at first schedule or sync start.
- Fix: run keyring access off the GUI thread or make it async, cap the total budget instead of per call, and cache the result. Test with a stalled fake D-Bus service.
- If we skip it: clicking "Sync" or scheduling a message can freeze the whole window on desktops where the keyring daemon is slow.

**4. V1 backup download has no size cap** — `Sen-1.0/src/core/sync/mobile_history_sync.cpp:1140-1152, 1201-1227`
- What this is: `readyRead` writes every chunk of `backup.zdb` with no maximum; only a stall timeout applies. Integrity is also best-effort (the test at `tests/test_system.cpp:2472` expects success when both expected size and checksum are absent).
- Problem: a misbehaving server or proxy can send an arbitrarily large body (or a never-ending stream) and fill the user's home partition during `sync/<uuid>/backup.zdb`; with no `Content-Length`, the only size check is skipped.
- Fix: count bytes in `readyRead` and abort above a fixed cap (for example 2 GB), like the existing pattern in `downloadToFile` (`zalo_client_media.cpp:255-263`); keep the server size/checksum check as an extra. Add a test with a small synthetic cap.
- If we skip it: a bad server response can fill the disk and stop Sen or other apps from writing.

**5. Browser-login cookie read is racy and a 16-byte decrypt failure skips the fallback key** — `Sen-1.0/src/core/platform/browser_session_reader.cpp:240-248, 306-329`
- What this is: copies `Cookies`, `-wal`, `-shm` one file at a time from a running browser, then queries the copy; on decryption failure `decryptAesCbc` returns `{}`, but callers treat `cipher.size() == 16` as success too.
- Problem: if Chromium checkpoints/rotates the WAL between the three copies, the temp database is inconsistent or stale, so "login with browser" randomly fails. Separately, a 16-byte ciphertext that fails under the first key is accepted as an empty cookie and the second key is never tried, so an empty auth cookie is imported.
- Fix: return a success flag from `decryptAesCbc` instead of inferring from empty data, remove the `cipher.size() == 16` shortcut, and take a stable snapshot (verify mtimes/sizes did not change and retry, or use SQLite read-only/backup access). Add fixture tests for v10/v11 and wrong-key fallback.
- If we skip it: browser login fails intermittently on active browsers and can produce cryptic "not signed in" errors.

**6. Login cookies are stored in plaintext in `session.json`** — `Sen-1.0/src/core/network/zalo_session.cpp:139-160`, `Sen-1.0/src/core/network/zalo_api_client.cpp:60-63`
- What this is: all `zalo.me` cookie values (including the `zpw_sek` auth cookie) are written to `~/.local/share/Sen/session.json` with 0600 permissions, unencrypted.
- Problem: 0600 protects against other local users, but any home-directory backup, cloud sync or accidental copy exposes a live account session. The scheduler and V2 sync keys are already protected through `SecretStore`, so this is inconsistent.
- Fix: encrypt the cookie array (for example AES-GCM with a key from `SecretStore`) or store the cookie values there, keep IMEI/UA plaintext, and migrate old plaintext files on first read. Add a test asserting the cookie value is not in the file.
- If we skip it: a backed-up or copied app-data directory hands out a working Zalo session token in plaintext.

**7. Flatpak manifest still points at v1.2.6 while the project is 1.3.1** — `Sen-1.0/packaging/flatpak/io.github.cpfriend1721994.sen.yml:46-50`, `Sen-1.0/CMakeLists.txt:2`
- What this is: the local Flatpak manifest clones `sen.git` at `tag: v1.2.6` (`commit fed2e05...`); CMake, RPM and pages already say 1.3.1.
- Problem: building the Flatpak from this repository produces an old client without later fixes (including the ones above). Nothing in the local release scripts bumps this tag — the CI comment says Flatpak sync only updates an external Flathub clone.
- Fix: update the tag/commit to the 1.3.1 release, or make the release script rewrite this manifest and fail when it is stale.
- If we skip it: Flatpak packages stay on old code and miss security and sync fixes.

## Nice to have

**8. Update download is unbounded and leaves a partial file in `~/Downloads` if the app exits mid-download** — `Sen-1.0/src/core/network/zalo_client_profile.cpp:1600-1640`
- What this is: the in-app update downloads with no byte cap and creates the temp file with `setAutoRemove(false)`; cleanup only runs when the reply finishes with an error or after verification.
- Problem: a huge/compromised release response can fill the Downloads partition, and closing Sen during a download leaves the partial `.AppImage`/package file behind because the finished handler never runs.
- Fix: enforce a maximum byte count in `readyRead` and remove the file in `ZaloClient`'s cleanup/destructor or on `aboutToQuit`. Test the size cap.
- If we skip it: disk-filling risk and leftover partial update files.

**9. CI tests run only when someone manually dispatches the release workflow** — `.github/workflows/ci.yml:1-16, 23-45`
- What this is: the only workflow with C++ CTest and Rust tests is `on: workflow_dispatch`; pushes and pull requests trigger nothing.
- Problem: regressions are not caught before merging; the scheduler key-loss and cookie-reader issues above have no automatic test signal. The comment explains why tag pushes must not start packaging, but there is no separate push/PR test workflow.
- Fix: add a small workflow triggered on `push` and `pull_request` that runs `cargo test` and the Docker/CTest job; keep the release workflow dispatch/tag-gated.
- If we skip it: tests run only by habit and broken changes can land unnoticed.

**10. Dead Q_INVOKABLE thumbnail wrappers** — `Sen-1.0/src/core/network/zalo_client.h:898-899`, `Sen-1.0/src/core/network/zalo_client_profile.cpp:1973-1979`
- What this is: `generateThumbnail` and `extractVideoThumbnail` are exposed to QML but have no QML callers; the app uses the async `MediaUtils` helpers, and tests call `MediaUtils` directly.
- Problem: they add API surface and duplicate the media utilities for nothing; future readers may think QML should call them synchronously on the GUI thread.
- Fix: delete both methods (about 10 lines including the header declarations).
- If we skip it: harmless dead code, but a misleading API path.

Verdict: The earlier audit fixes are largely present, and the codebase is in workable shape. I would not ship a release before fixing finding 1 (silent data/identity loss when keyring is unavailable) and finding 2 (private screenshots readable by other users and never cleaned), then address the five Should-fix items.
Lean: -10 lines, 0 dependencies possible.
Not checked: no live Zalo login, phone sync, call, update, print, screenshot or QML interaction was run; no real secret-service/keyring, Chromium profile or Flatpak build was exercised; the Rust crates and generated/vendor build directories were not audited in depth. This was a read-only pass; the last build and CTest run (18/18) passed before it and no code was changed.
