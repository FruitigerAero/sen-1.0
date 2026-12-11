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
[![Packaging](https://img.shields.io/badge/Packaging-deb%20%7C%20RPM%20%7C%20Snap%20%7C%20Flatpak%20%7C%20AppImage%20%7C%20Nix-orange.svg)](#-installation)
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

- **Self-contained & lightweight:** Compact packages (`~25 MB` `.deb`, `~27 MB` `.rpm`, `~27 MB` `AppImage`) bundling their own Qt 6.8.3 LTS runtime with QML AOT compilation, so no system Qt is needed on any distribution, plus minimal memory footprint (~40–65 MB RAM, saving over 90% compared to 450–1,800+ MB on Electron wrappers).
- **High performance:** Instant startup (<0.5s), C++ AOT-compiled Qt Quick UI (`-DSEN_QML_AOT=ON`), full color emojis (bundled CBDT fallback) & `MultiEffect` rounded masks/blur, software renderer by default with optional GPU acceleration, multi-threaded C++ cryptographic decoding, and built-in slim FFmpeg 7.1.5 LGPL playback (H.264/AAC/MP3).
- **Linux native:** Wayland & X11 support with system theme synchronization (light/dark), native desktop notifications, and Fcitx5 / IBus Vietnamese input.

### ⚡ Performance & Resource Benchmark

| Metric | Sen (C++17 / Qt 6 QML) | Zalo PC / Electron Wrapper |
|---|---|---|
| **Runtime Memory (RAM)** | **~40 – 65 MB** (self-managed, >90% lighter) | 450 – 1,800+ MB (multiple Chromium processes) |
| **Package / Binary Size** | **~25 MB (`.deb`) · ~27 MB (`.rpm`) · ~27 MB (AppImage, incl. Qt 6.8.3)** | > 150 – 250 MB (bundled browser runtime) |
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
- **In-app update support** — GitHub Releases check with SHA-256 verification (atomic self-update + `gh-releases-zsync` for AppImage; `pkexec`/system installer for `.deb`/`.rpm`).
- **Bilingual interface** — instant switching between Vietnamese and English.

> **Disclaimer:** Sen is a community fork of Sen and is an open-source project and is **not** affiliated with, endorsed, or
> sponsored by VNG Corporation or Zalo. All trademarks and logos are the property of their respective owners.

---

## 📥 Installation

Pick the package for your distribution. Every release is built on the **oldest** release it supports. Before a
release, clean-install checks run locally in containers on the oldest and newest supported release, including
minimal installs without optional packages; CI builds and publishes the packages.

### Install Matrix

| Method | Target Distributions | Arch | Auto-Update | Voice Calls | Video Calls (Camera) |
|---|---|---|---|---|---|
| [**APT Repository**](#ubuntu--debian--apt-repository-recommended) *(recommended)* | Ubuntu 24.04+, Mint, Pop!_OS, Zorin | `amd64` / `arm64` | ✅ `apt upgrade` | ✅ Ready | ✅ recommended (`libopenh264-7`) |
| [**DNF Repository**](#fedora--dnf-repository-recommended) *(recommended)* | Fedora 43+ | `x86_64` / `aarch64` | ✅ `dnf upgrade` | ✅ Ready | ✅ recommended (`openh264`) |
| [`.deb` (single file)](#ubuntu-2404-deb-single-file) | Ubuntu 24.04+, Debian/derivatives | `amd64` / `arm64` | 🔄 In-app prompt | ✅ Ready | ✅ recommended (`libopenh264-7`) |
| [`.rpm` (single file)](#fedora-43-rpm-single-file) | Fedora 43+ | `x86_64` / `aarch64` | 🔄 In-app prompt | ✅ Ready | ✅ recommended (`openh264`) |
| [**Snap**](#snap) | Ubuntu & distros with `snapd` | `amd64` / `arm64` / `armhf` / `riscv64` | ✅ Snap Store | ✅ Ready | ⚠️ Grant camera permission |
| [**Flatpak (Testing)**](#flatpak-testing) | Any distro with Flatpak | `x86_64` / `aarch64` | ✅ Flatpak | ✅ Ready | ✅ Bundled (`OpenH264`) |
| [**Nix Flake**](#nixos--nix) | NixOS / Nix | `x86_64` / `aarch64` | 🔄 `nix profile upgrade` | ✅ Ready | ✅ Bundled |
| [**AppImage**](#appimage-portable-glibc--235) | Any modern distro (`glibc ≥ 2.35`: Ubuntu 22.04+, Debian 12+, Fedora, Arch, openSUSE) | `x86_64` / `aarch64` | ✅ `zsync` / in-app | ✅ Ready *(desktop)* | ➕ `libopenh264-7` / `openh264` |

### Ubuntu / Debian — APT Repository (recommended)
```bash
curl -fsSL https://cpfriend1721994.github.io/sen/sen.gpg | sudo gpg --dearmor -o /usr/share/keyrings/sen.gpg
echo "deb [signed-by=/usr/share/keyrings/sen.gpg] https://cpfriend1721994.github.io/sen/apt stable main" | sudo tee /etc/apt/sources.list.d/sen.list
sudo apt update && sudo apt install -y sen
```

### Fedora — DNF Repository (recommended)
```bash
sudo curl -fsSL https://cpfriend1721994.github.io/sen/sen.repo -o /etc/yum.repos.d/sen.repo
sudo dnf install -y sen
```

### Ubuntu 24.04+ (`.deb` single file)
```bash
ARCH=$(dpkg --print-architecture)
wget "https://github.com/cpfriend1721994/sen/releases/latest/download/sen_1.3.2-1~ubuntu24.04_${ARCH}.deb"
sudo apt install "./sen_1.3.2-1~ubuntu24.04_${ARCH}.deb"
```

### Fedora 43+ (`.rpm` single file)
```bash
sudo dnf install "https://github.com/cpfriend1721994/sen/releases/latest/download/sen-1.3.2-1.fc43.$(uname -m).rpm"
```

### Snap
Available on `amd64`, `arm64`, `armhf`, and `riscv64` ([Snap Store](https://snapcraft.io/sen)):
```bash
sudo snap install sen
# Allow mic & camera permissions for calls if not auto-connected:
sudo snap connect sen:camera
sudo snap connect sen:audio-record
```

### Flatpak (Testing)
Built for both `x86_64` and `aarch64` ([preview app listing](https://builds.flathub.org/appstream/afeb93f6-0f7e-42bb-a97f-191a935cacd4)):
```bash
flatpak install --user https://dl.flathub.org/build-repo/342380/io.github.cpfriend1721994.sen.flatpakref
flatpak run io.github.cpfriend1721994.sen
```

### NixOS / Nix
```bash
nix run github:cpfriend1721994/sen     # run without installing
nix profile install github:cpfriend1721994/sen
```

### AppImage (portable, glibc ≥ 2.35)
```bash
ARCH=$(uname -m)
wget "https://github.com/cpfriend1721994/sen/releases/latest/download/Sen-1.3.2-${ARCH}.AppImage"
chmod +x "Sen-1.3.2-${ARCH}.AppImage"
"./Sen-1.3.2-${ARCH}.AppImage"
```
The AppImage (~27 MB) bundles its own Qt 6.8.3 LTS runtime with QML AOT compilation, color emoji fallback, and slim FFmpeg 7.1.5 LGPL playback — zero system Qt packages required (works cleanly across Ubuntu 22.04+, Debian 12+, Fedora, openSUSE, and Arch; requires `glibc ≥ 2.35`).

### Arch Linux & other distributions
No prebuilt native package is published for Arch Linux. Use **Flatpak**, **Snap**, the portable **AppImage** above, or build from source — clone this repository and
follow [Building from source](#️-building-from-source).

### Optional: calls
Voice and video calls run on the native Sen C++ call engine, which Sen reuses (`sen-call` and `sen-call-audio`, in `libexec/sen`;
see `engines/zcall-cpp/LICENSE` for third-party BSD-3-Clause notices).
Sen has no Python or Node.js dependency at all:

- **Voice calls work out of the box** on `.deb`, `.rpm`, `Nix`, and the **AppImage**: Sen uses your system's `libopus` and falls back to its own private copy when the system has none, and talks to PulseAudio / PipeWire through `libpulse-simple.so.0`, which every standard desktop already has (only minimal systems need `libpulse0` on Ubuntu/Debian or `pulseaudio-libs` on Fedora).
- **Video calls** (seeing the other person's camera) additionally need **OpenH264** from your distribution (never bundled, for patent-licensing reasons): Ubuntu `sudo apt install libopenh264-7`, Fedora `sudo dnf install openh264`. The `.deb`/`.rpm` recommend it, so `apt`/`dnf` install it by default.
- **Playing voice messages and videos** runs on Qt Multimedia with Qt 6.8.3's bundled FFmpeg backend (works out of the box across `.deb`, `.rpm`, and AppImage; if system codecs/devices are unavailable, Sen keeps working and reports the status).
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
docker compose run --rm package-deb      # dist/sen_*_amd64.deb
docker compose run --rm package-rpm      # dist/*.deb + dist/*.x86_64.rpm (.rpm repackaged from the .deb build)
docker compose run --rm package-nix      # dist/*-nixos.tar.gz
```

Pushing a semantic tag (`git tag v1.3.2 && git push origin v1.3.2`) builds the full package set and publishes
a GitHub Release.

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
