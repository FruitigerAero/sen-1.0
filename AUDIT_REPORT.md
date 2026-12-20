What this repo does: Sen is a native Qt 6/C++ desktop client for Zalo on Linux, using QML for the UI, local SQLite (`offline.db`) for history and cache, QSettings for configuration, and an optional staged Rust library (`chatplus-rust`) for sync/crypto helpers. Assumed load: one desktop user, one GUI process plus worker threads, one session per local profile, local SQLite/QSettings; there is no server or multi-user scale target.

### Must fix

1. **Message links can launch any URL scheme** — `Sen-1.0/src/core/network/zalo_client.cpp:1542-1550,1561-1579`
   - **What this is:** The filter that decides which clicked links may be handed to the desktop.
   - **Problem:** `externalUrl` accepts any valid URL with a scheme and host. `openExternalUrl` blocks only local `file://` links later. A received link such as `smb://attacker/share` or a custom `foo://...` reaches `xdg-open`/`gio` and its local handler.
   - **Fix:** Allow only `http`, `https`, `mailto`, and `tel` in `externalUrl`; reject everything else with the existing notice; handle Zalo-internal links before this gate; add tests for `smb://`, custom schemes, `data:`, and `javascript:`.
   - **If we skip it:** One click on a message link can trigger arbitrary desktop protocol handlers or leak credentials to a network share.

2. **Safe-link scan is skipped on most links** — `Sen-1.0/src/core/network/zalo_client.cpp:1525-1536`, `Sen-1.0/src/core/network/zalo_client_social.cpp:1863-1887`, `Sen-1.0/src/qml/chat/ChatMessageRow.qml:218,1518`
   - **What this is:** The path from a clicked message link to the Zalo `scanUrl` check that warns about unsafe links.
   - **Problem:** Only one inline message-text link (`ChatMessageRow.qml:1513-1519`) calls `scanAndOpenUrl`. The other 20 QML callsites use `openLink` or `openExternalUrl`, so links in cards, system messages, pinned content, profiles, cloud items, and popups skip the warning. Example: a phishing link in a link card opens directly.
   - **Fix:** Route all untrusted message links through one C++ entry that scans first and opens only after a safe result; keep a private opener for trusted app actions; update the QML callsites.
   - **If we skip it:** Zalo's malicious-link warning protects only one path, and most clicked links open unverified.

3. **AppImage updater checks one file and later installs another** — `Sen-1.0/src/core/network/zalo_client_profile.cpp:1581-1595,1651-1653,1770-1783`, `Sen-1.0/src/core/platform/app_updater.cpp:197-254`
   - **What this is:** The in-app download, verification, and `replaceAppImageFile` startup.
   - **Problem:** It downloads to predictable `Downloads/<asset>` and `.part` names, verifies `destPath` in a worker, then later copies that same path. `replaceAppImageFile` opens a predictable `<target>.new` with plain `QFile` (which follows symlinks) and renames without re-checking the copied bytes. Another local process can swap the file after the hash check or win a symlink race. The deb/rpm root re-check is good; the AppImage path lacks it.
   - **Fix:** Use a unique owner-only temp file created exclusively/no-follow, verify the hash of the exact bytes copied, then atomically rename; add a swap/symlink test.
   - **If we skip it:** A local process can get a modified executable installed and run at the next launch.

4. **Sync V2 private key is saved in plaintext** — `Sen-1.0/src/core/sync/mobile_history_sync.cpp:679-703`
   - **What this is:** Loading or creating the long-term V2 sync identity key.
   - **Problem:** The 32-byte private key is written as hex into the QSettings config file with no encryption. A copied config file or backup is enough to clone the device's sync identity.
   - **Fix:** Store the private key in the OS keyring or encrypt it with the protected session secret; migrate old `ik_priv` once and delete the plaintext value; test that the config file no longer contains it.
   - **If we skip it:** A backup or file copy leaks the device identity, and it cannot be rotated easily.

5. **Startup API cache stays empty before Qt resources load** — `Sen-1.0/src/core/network/gif_store.cpp:18,108,176`, `Sen-1.0/src/core/network/zalo_api_client.cpp:29-30,127-140,255-268`, `Sen-1.0/src/core/network/api_config.cpp:17-22,100-105,125-135`
   - **What this is:** Cached API URLs for GIF requests and ID-page login headers.
   - **Problem:** `kApiBase`, `kRefererPc`, and `kRefererChat` are namespace-scope QStrings initialised before the resource initializer registers `api.json` (the linked `.init_array` places that initializer after them). `ApiConfig::value()` returns empty, and those cached strings stay empty forever. Example: GIF requests build a relative URL from an empty base and fail; QR login ID requests send empty referers.
   - **Fix:** Call `apiUrl()` at use time instead of caching in static globals, or register the resource before config; assert non-empty at startup; add a launch test for `host.klipy` and the two referers.
   - **If we skip it:** GIF search/share and parts of QR login can be broken on a normal launch even though `api.json` is present.

### Should fix

6. **Settings are split across two files and tests hide it** — `Sen-1.0/src/main.cpp:363-364,447-448`, `Sen-1.0/src/core/network/zalo_client.cpp:620,627,700`, `Sen-1.0/src/core/platform/sound_engine.cpp:187`, `Sen-1.0/tests/test_system.cpp:114-116`
   - **What this is:** Where different parts of the app read and write QSettings.
   - **Problem:** The app sets application name `"Sen"`, so default `QSettings` writes `~/.config/Sen/Sen.conf`. Fifteen explicit calls use `QSettings("Sen","SenApp")` and write `SenApp.conf`. Example: ZaloClient writes `settings/language` to `SenApp.conf`, but SoundEngine reads it from `Sen.conf`, so the sound picker label stays on the default text. App lock, drafts, sync keys, and storage limits also live in a different file from auth, theme, and scheduler settings. Tests set application name `"SenApp"`, making both stores the same file and hiding this.
   - **Fix:** Pick one store, migrate existing keys from the other file once, and make test setup use production names; remove the duplicate setup calls in `main.cpp`.
   - **If we skip it:** Some settings appear reset or default per feature, backups/resets miss one file, and tests stay green while production differs.

7. **Scheduled messages are stored in plaintext** — `Sen-1.0/src/core/network/message_scheduler.cpp:45-65,184-194`
   - **What this is:** Persistence of pending scheduled messages.
   - **Problem:** `save()` writes the full message text, conversation id, and send time as plain JSON under `scheduler/<uid>` in QSettings. Anyone reading a config backup or copy sees private messages the user has not sent yet.
   - **Fix:** Encrypt the scheduled payload with a per-user protected key or store it through the protected store; keep only non-sensitive metadata in QSettings; migrate existing entries and test that the config file contains no message text.
   - **If we skip it:** Private scheduled messages leak through backups and copied config files.

8. **All overdue scheduled messages fire in one burst after sleep** — `Sen-1.0/src/core/network/message_scheduler.cpp:123-181`
   - **What this is:** The due-message loop `runDue`.
   - **Problem:** On timer wake after sleep or restart, it marks every pending entry with `sendAt <= now` as sending and calls the sender for all of them in one loop without sequencing or a cap. Example: 10 messages scheduled for 9:00 all send when the laptop wakes at 11:00, possibly out of order.
   - **Fix:** Send due entries one at a time (wait for the callback or enforce a small batch/rate), preserve order per chat, and define a late-entry policy (expire, ask, or send one by one); add a test with several overdue entries.
   - **If we skip it:** Waking the app can spam contacts and deliver messages in the wrong order.

9. **Offline database failures are swallowed and deletes are not atomic** — `Sen-1.0/src/core/offline/offline_store.cpp:24-27,197-221,946-961,1222-1242,1268-1303`
   - **What this is:** SQLite cache opening and multi-table delete/purge paths.
   - **Problem:** The constructor ignores when `initializeDatabase()` fails, so later saves fail silently while the app keeps running. Multi-table deletes ignore early `exec()` errors and have no transaction. Example: a disk-full or read-only DB loses new cached messages after restart; a crash during purge leaves orphan reaction/unread rows.
   - **Fix:** Record open failure and surface a degraded state/retry; wrap each multi-table delete/purge in a transaction, check every `exec()`, and roll back on failure; add failure-injection tests.
   - **If we skip it:** Silent history loss and orphan rows with inconsistent reactions/search state.

10. **Synchronous subprocess waits freeze the UI** — `Sen-1.0/src/core/media/media_utils.cpp:69-107`, `Sen-1.0/src/core/network/zalo_session_upload.cpp:82-90`, `Sen-1.0/src/core/models/custom_emoji_store.cpp:27-39,86-106,208-217,250-260`, `Sen-1.0/src/core/call/call_bridge.cpp:415-432`, `Sen-1.0/src/qml/chat/ChatArea.qml:4167`
    - **What this is:** UI-triggered media probing, emoji import, and call shutdown.
    - **Problem:** Sending a video runs ffprobe (wait 4s) and ffmpeg (wait 3s) on the GUI thread; custom emoji import from QML runs ffmpeg up to 15s several times; call shutdown waits 1.5s then 0.5s. Example: sending a large video or importing a HEIC emoji freezes the window; logout/exit can hang for 2s.
    - **Fix:** Move ffprobe/ffmpeg work to worker threads and report back by signal; make process kill/wait asynchronous on UI paths; keep only tiny non-blocking operations on the GUI thread.
    - **If we skip it:** Normal actions feel frozen and users may force-quit, interrupting uploads and calls.

11. **Docker GUI checks call a binary that is never built** — `Sen-1.0/docker-compose.yml:7-8,22-24,50-69,91-114`, `Sen-1.0/CMakeLists.txt:187-201`
    - **What this is:** Compose services for GUI checks and builds.
    - **Problem:** `gui-check` and `test-fedora-gui` check/run `/workspace/build/zalos`, but CMake builds `sen`; they always try to rebuild and then fail to execute the missing file. Also `build` and `gui-check` do not mount `../chatplus-rust` while `test` does, so CMake silently skips the Rust core in those builds.
    - **Fix:** Change both paths to `/workspace/build/sen`; mount `../chatplus-rust` consistently in all relevant services or remove the optional skip; add a compose smoke check.
    - **If we skip it:** The documented `gui-check` command and the Fedora GUI test cannot pass, and Docker builds differ from CI.

12. **The Sen/Zalos rename is unfinished across installer, CI, Snap, and docs** — `Sen-1.0/packaging/appimage/build-appimage.sh:108`, `Sen-1.0/scripts/install-user.sh:13`, `Sen-1.0/README.md:95-108,143`, `.github/workflows/ci.yml:3-12,173`, `Sen-1.0/snap/snapcraft.yaml:1,16-20`, `Sen-1.0/CMakeLists.txt:2`, `Sen-1.0/assets/config/api.json`
    - **What this is:** Release artifact names, version strings, update metadata, and install instructions.
    - **Problem:** The AppImage script outputs `dist/Zalos-1.3.1-x86_64.AppImage`; the installer helper searches `dist/Sen-*-x86_64.AppImage`; README downloads `Sen-1.3.2`; CI zsync update metadata points to repo `zalos` while API checks repo `sen`; Snap is named `zalos` while README says `snap install sen`; README says pushing a tag publishes a release, but CI is manual `workflow_dispatch` only.
    - **Fix:** Choose one final name, repo, and version; update CMake, scripts, CI, Snap, docs, and API URLs together; either restore tag triggering or correct README; add a check that expected asset/version names match.
    - **If we skip it:** Download links 404, the installer helper cannot find the built AppImage, in-app zsync updates use the wrong repo, and documented tags do not release.

13. **Risky paths have no regression tests, and tests mask the settings bug** — `Sen-1.0/tests/test_system.cpp:114-116,2344-2351,5279-5336,6650-6707,6710-6740`
    - **What this is:** Test coverage around links, scheduler, updater, and settings.
    - **Problem:** Tests cover URL normalization, javascript/file rejection, scheduler split/timeout, and updater happy path. They do not cover arbitrary scheme allowlisting, scan routing, updater swap/symlink races, scheduler overdue batches/plaintext storage, production QSettings names, or DB open/delete failure. Test setup sets application name `"SenApp"`, hiding the production split.
    - **Fix:** Add focused tests with each fix: rejected schemes and a scan-routing spy, updater hash-on-copy/symlink cases, scheduler multi-overdue batch and plaintext check, production app-name settings round trip, and DB failure injection.
    - **If we skip it:** The existing suite passes while all the above bugs remain, and fixes can regress silently.

### Nice to have

14. **Fallback search scans 20,000 messages on the UI thread** — `Sen-1.0/src/core/offline/offline_store.cpp:502-518`
    - **What this is:** Search used when SQLite does not have FTS5.
    - **Problem:** Every search runs `ORDER BY ts DESC LIMIT 20000`, then folds each message in C++ and stops at the requested limit. On a 20k-message history with a distro SQLite without FTS5, typing in search can stall the UI for each query.
    - **Fix:** Cap or paginate the fallback, pre-fold and index searchable text, or disable full-history fallback with a clear notice; prefer requiring or bundling FTS5.
    - **If we skip it:** Search is slow and janky on some distro builds with large histories.

15. **Dead code and duplicated source lists** — `Sen-1.0/src/core/offline/offline_store.cpp:67-182`, `Sen-1.0/src/main.cpp:36,39,363-364,366-390,447-448`, `Sen-1.0/CMakeLists.txt:70-183,463-526`, `Sen-1.0/src/core/media/media_utils.cpp:165-185`
    - **What this is:** Unused APIs/helpers and build bookkeeping.
    - **Problem:** The encrypted-session static API is only called by one test; the rename migration compares two paths that are always equal, so it never runs; `app_updater.h` and org/app setup are duplicated; `sen_test_core` repeats the app's core source list; `MediaUtils::transformVideo` has only a declaration and definition. Example: adding a core `.cpp` to one list but not the other drifts app and test builds.
    - **Fix:** Delete the dead encrypted-session API/test, dead migration, duplicate include/setup, and unused `transformVideo`; share one source list or use `target_sources` for the test object library.
    - **If we skip it:** About 180 lines of dead/duplicated code remain, and build lists can drift apart.

Verdict: The project has a sensible single-user, local-first desktop structure with real tests, but it is not production-ready until the five Must-fix items are closed. Packaging/release consistency and the settings-store split are the next blockers; performance and lean cleanups are secondary.

Lean: -180 lines, -0 dependencies possible.

Not checked: No build, test run, live login/sync/call/update flow, or GUI screenshot was run; QML was traced for callsites but not read visually; Rust protocol/crypto and `engines/zcall-cpp` were not audited in depth; uncommitted reskin changes in the working tree were not exercised.  
Skipped: live network/server behavior and Qt/hardware-specific runtime paths. Risk: this is a static source audit, so runtime-only regressions may still be present.
