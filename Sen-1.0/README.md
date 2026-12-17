# Sen 🚀

<div align="center">

**High-performance, ultra-lightweight native Qt 6 client for Zalo on Linux**

[![CI/CD Pipeline](https://github.com/cpfriend1721994/sen/actions/workflows/ci.yml/badge.svg)](https://github.com/cpfriend1721994/sen/actions/workflows/ci.yml)
[![Latest Release](https://img.shields.io/github/v/release/cpfriend1721994/sen?color=blue)](https://github.com/cpfriend1721994/sen/releases/latest)
[![Total Downloads](https://img.shields.io/github/downloads/cpfriend1721994/sen/total?color=success)](https://github.com/cpfriend1721994/sen/releases)
[![GitHub Stars](https://img.shields.io/github/stars/cpfriend1721994/sen?style=flat&color=yellow)](https://github.com/cpfriend1721994/sen/stargazers)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-Wayland%20%7C%20X11-purple.svg)](#-features)
[![Architecture](https://img.shields.io/badge/Arch-x86__64%20%7C%20aarch64%20%7C%20armhf%20%7C%20riscv64-teal.svg)](#-installation)
[![Packaging](https://img.shields.io/badge/Packaging-Snap%20%7C%20AppImage-orange.svg)](#-installation)
[![sen](https://snapcraft.io/sen/badge.svg)](https://snapcraft.io/sen)

[English](README.md) | [Tiếng Việt](README.vi.md) | [Website](https://sen.pages.dev/)

</div>

---

> **Sen fork:** This build is a Material 3 Expressive reskin of Sen, rebranded as **Sen**,
> with the zBusiness/Kiki promos removed. GIF search and sending use **KLIPY**; add a free API key
> in **Settings → General → GIF (KLIPY)** to enable the GIF tab. Sen also adds custom emojis that
> are sent as real Zalo stickers (Emoji picker → **Custom**), real video messages, and Material 3
> expressive avatar shapes that follow the **Material shapes** toggle.

## 📖 Overview

**Sen** is a Material 3 Expressive fork of the open-source native Linux client Sen for Zalo, built with C++17 and Qt 6 QML
with a lean, purpose-built architecture:

- **Self-contained & lightweight:** Compact `~27 MB` `AppImage` bundling its own Qt 6.8.3 LTS runtime with QML AOT compilation, so no system Qt is needed on any distribution, plus minimal memory footprint (~40–65 MB RAM, saving over 90% compared to 450–1,800+ MB on Electron wrappers).
- **High performance:** Instant startup (<0.5s), C++ AOT-compiled Qt Quick UI (`-DSEN_QML_AOT=ON`), full color emojis (bundled CBDT fallback) & `MultiEffect` rounded masks/blur, software renderer by default with optional GPU acceleration, multi-threaded C++ cryptographic decoding, and built-in slim FFmpeg 7.1.5 LGPL playback (H.264/AAC/MP3).
- **Linux native:** Wayland & X11 support with system theme synchronization (light/dark), native desktop notifications, and Fcitx5 / IBus Vietnamese input.

### ⚡ Performance & Resource Benchmark

| Metric | Sen (C++17 / Qt 6 QML) | Zalo PC / Electron Wrapper |
|---|---|---|
| **Runtime Memory (RAM)** | **~40 – 65 MB** (self-managed, >90% lighter) | 450 – 1,800+ MB (multiple Chromium processes) |
| **Package / Binary Size** | **~27 MB (AppImage, incl. Qt 6.8.3)** | > 150 – 250 MB (bundled browser runtime) |
| **Cold Startup Time** | **< 0.5s** (instantaneous launch) | 3 – 8s (V8 engine & browser init) |
| **UI Rendering** | **Native Qt Quick (software by default, optional GPU)** | Web DOM / Chromium compositor |
| **Architecture** | **Pure Native C++17 & QML** | Electron / Node.js + Web wrapper |

---

## ✨ Features

- **High performance & QML AOT** — sub-second startup (<0.5s), 60 FPS QML AOT-compiled UI on bundled Qt 6.8.3 LTS, built-in `MultiEffect` + color emoji fallback, and minimal RAM usage (~40–65 MB).
- **Wayland & X11** — runs on both, with native window controls on GNOME and KDE. Rendering uses software by default for stability; GPU acceleration can be turned on in Settings and falls back to software automatically if the graphics driver fails. Fcitx5 and IBus input work natively: Qt's Wayland text-input is used on Wayland, and the fcitx/ibus IM module on X11.
- **Automatic light/dark theme** — follows your system colour scheme and desktop font in real time across GNOME and KDE; falls back to Noto Sans when the desktop font is missing or unsuitable.
- **Material You app icon** — the Zalo speech-bubble mark is recoloured with your device accent (KDE/GNOME accent colour) and refreshed whenever the system accent changes.
- **Messaging** — one-to-one and group chats, animated Stickers & GIFs (with a dedicated GIF button in the composer), emoji, 54 Zalo reactions, rich formatting (with indent), replies,
  forwards, bank cards, Zalo-style location map previews (with avatar pins), full-width wide images, pinned messages, instant cached labels, conversation filters (All / Groups / Direct / Friends / Strangers), and full-history search;
  read status stays in sync with your phone and other devices.
- **Polls like Zalo PC** — poll cards and activity lines in chat, a full vote dialog (single/multiple choice, change or remove votes,
  add options, see who voted), every creation setting (pin, deadline, hide results, hide voters) and closing polls for creators/admins.
- **Smart mobile history sync** — detects empty group histories on sign-in and offers encrypted phone sync.
- **Voice & video calls** — 1-1 voice/video calls with OpenH264 video encoding, in-call screen sharing (X11 & Wayland), floating PiP minimize mode, and in-call device picker with mic volume slider & Auto/Manual gain toggle, ring-ping keepalive, and automatic P2P/relay network handover; group calls are in beta.
- **My Documents** — the personal storage thread with instant filters for photos, videos, files and links.
- **Desktop utilities** — screenshot capture (`Ctrl+Alt+S`), configurable Kiki assistant and live zBusiness tools (read-only profile lookup, server-synced product catalogs, auto-reply rules, and quick messages).
- **Contacts & groups** — 1-click voice call, video call, and chat on every contact row, pending group invite box, friend recommendations, mutual groups in profiles, and Community upgrade for group owners.
- **Safety & devices** — Zalo safe link scanning (`scanURL`) warns before opening flagged external links (a slow check never blocks opening for more than 2.5 s), message/profile abuse reporting, and E2EE linked devices viewer in Settings.
- **Reactions** — a desktop notification when someone reacts to your message (can be turned off in Settings), and a reaction button above the chat that jumps through messages with unseen reactions, oldest first.
- **Native file dialogs** — photos, files, avatars, backgrounds and save locations open your desktop's own file chooser through the XDG portal (`zenity`/`kdialog` as fallback).
- **System tray** — unread-count badge, live call badge/tooltip, and in-call tray controls (mute, speaker, camera, screen share, hang up) with automatic minimize fallback on tray-less desktops.
- **Offline history** — your conversations stay available without a connection.
- **In-app update support** — GitHub Releases check with SHA-256 verification (atomic self-update + `gh-releases-zsync` for AppImage).
- **Bilingual interface** — instant switching between Vietnamese and English.

> **Disclaimer:** Sen is a community fork of Sen and is an open-source project and is **not** affiliated with, endorsed, or
> sponsored by VNG Corporation or Zalo. All trademarks and logos are the property of their respective owners.

---

## 📥 Installation

Pick the package for your distribution. Releases currently publish the portable **AppImage** and the
**Snap**; the `.deb`, `.rpm`, Nix and Flatpak packaging is not produced from this tree yet, and you can
also [build from source](#️-building-from-source). Before a release, clean-install checks run locally in
containers on the oldest and newest supported release, including minimal installs without optional
packages; CI builds and publishes the packages.

### Install Matrix

| Method | Target Distributions | Arch | Auto-Update | Voice Calls | Video Calls (Camera) |
|---|---|---|---|---|---|
| [**Snap**](#snap) | Ubuntu & distros with `snapd` | `amd64` / `arm64` / `armhf` / `riscv64` | ✅ Snap Store | ✅ Ready | ⚠️ Grant camera permission |
| [**AppImage**](#appimage-portable-glibc--235) | Any modern distro (`glibc ≥ 2.35`: Ubuntu 22.04+, Debian 12+, Fedora, Arch, openSUSE) | `x86_64` / `aarch64` | ✅ `zsync` / in-app | ✅ Ready *(desktop)* | ➕ `libopenh264-7` / `openh264` |

### Snap
Available on `amd64`, `arm64`, `armhf`, and `riscv64` ([Snap Store](https://snapcraft.io/sen)):
```bash
sudo snap install sen
# Allow mic & camera permissions for calls if not auto-connected:
sudo snap connect sen:camera
sudo snap connect sen:audio-record
```

### AppImage (portable, glibc ≥ 2.35)
```bash
ARCH=$(uname -m)
wget "https://github.com/cpfriend1721994/sen/releases/latest/download/Sen-1.3.1-${ARCH}.AppImage"
chmod +x "Sen-1.3.1-${ARCH}.AppImage"
"./Sen-1.3.1-${ARCH}.AppImage"
```
The AppImage (~27 MB) bundles its own Qt 6.8.3 LTS runtime with QML AOT compilation, color emoji fallback, and slim FFmpeg 7.1.5 LGPL playback — zero system Qt packages required (works cleanly across Ubuntu 22.04+, Debian 12+, Fedora, openSUSE, and Arch; requires `glibc ≥ 2.35`).

### Arch Linux & other distributions
No prebuilt native package is published for Arch Linux. Use **Snap**, the portable **AppImage** above, or build from source — clone this repository and
follow [Building from source](#️-building-from-source).

### Optional: calls
Voice and video calls run on the native Sen C++ call engine, which Sen reuses (`sen-call` and `sen-call-audio`, in `libexec/sen`;
see `engines/zcall-cpp/LICENSE` for third-party BSD-3-Clause notices).
Sen has no Python or Node.js dependency at all:

- **Voice calls work out of the box** on the **Snap**, the **AppImage** and source builds: Sen uses your system's `libopus` and falls back to its own private copy when the system has none, and talks to PulseAudio / PipeWire through `libpulse-simple.so.0`, which every standard desktop already has (only minimal systems need `libpulse0` on Ubuntu/Debian or `pulseaudio-libs` on Fedora).
- **Video calls** (seeing the other person's camera) additionally need **OpenH264** from your distribution (never bundled, for patent-licensing reasons): Ubuntu `sudo apt install libopenh264-7`, Fedora `sudo dnf install openh264`.
- **Playing voice messages and videos** runs on Qt Multimedia with Qt 6.8.3's bundled FFmpeg backend (works out of the box on the AppImage and Snap; if system codecs/devices are unavailable, Sen keeps working and reports the status).
- **Check what Sen found:** `sen --check-deps` (or `./Sen-*.AppImage --check-deps`) prints which Qt, codecs, OpenH264 and audio libraries are in use — handy for bug reports.

---

## 🛠️ Building from source

Builds run in containers, so the only prerequisites are `docker` (or `podman`) with Compose and Git.

```bash
git clone https://github.com/cpfriend1721994/sen.git
cd sen

docker compose run --rm build            # compile
docker compose run --rm test             # unit tests
docker compose run --rm gui-check        # headless GUI sanity check

docker compose run --rm package-appimage # dist/Sen-*.AppImage
```

Run the CD workflow manually from a version tag ref (or dispatch it with `force_release` to build packages): a `v*` tag ref builds the AppImage and publishes a GitHub Release.

See [CONTRIBUTING.md](CONTRIBUTING.md) for the contributor workflow.

### Architecture / low-memory layout

- **Front-end:** `src/qml/` is grouped by purpose — `shell/` (window, navigation), `chat/` (conversation UI), `views/`, `dialogs/`, `widgets/`, `call/`.
- **Back-end:** `src/core/` is grouped by domain (`network/`, `models/`, `platform/`, `call/`, `sync/`, `offline/`, `media/`, `crypto/`, `fs/`). The large `ZaloSession` and `ZaloClient` classes are split into focused translation units (e.g. `zalo_session_upload.cpp`, `zalo_client_cache.cpp`, `zalo_client_media.cpp`) that share one header.
- **Memory:** image caches are capped (2 MiB avatars, 4 MiB media, 2 MiB pixmaps), the raw-message cache is limited to 900 retained messages, and the expanded emoji table is released as soon as the picker closes. Background windows release scene-graph resources and trim allocations.
- **No hard-coded API:** every endpoint, host, external link and login-script pattern lives in [`assets/config/api.json`](assets/config/api.json), accessed through `ApiConfig` (`apiRoute("message.sms")`, `apiUrl("host.chat")`). Override at runtime with `SEN_API_CONFIG=/path/to/override.json` (same schema) or with `QSettings` keys under `api/routes/<key>` and `api/values/<key>`. QML reads non-protocol links from the same config, so no remote URL is baked into the UI either.

---

## 🤝 Contributing

Contributions are welcome. Please read the [Contributing Guidelines](CONTRIBUTING.md) and
[Code of Conduct](CODE_OF_CONDUCT.md) before opening a pull request.

---

## 📄 License

Distributed under the **MIT License**. See [LICENSE](LICENSE).
