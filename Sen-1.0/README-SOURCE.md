# Sen 1.0 — source

Native Qt6/C++/QML desktop Zalo client with a Rust core. No Electron/webview.

## Layout
- `Sen-1.0/` — Qt application source, assets, packaging scripts
- `chatplus-rust/` — Rust core crate (FFI `libchatplus_core.so`)

CMake expects the Rust crate as a sibling: `${CMAKE_SOURCE_DIR}/../chatplus-rust`.

## Build (one command)
From `Sen-1.0/`:

    bash scripts/build-sen.sh

Env overrides: `SEN_STAGE`, `SEN_PKG`, `SEN_ZIP`. The script rebrands the upstream fork,
builds with cmake/ninja against `../chatplus-rust`, strips outputs, and writes
`~/Downloads/Sen-1.0-linux-x86_64.zip`.

## Keep the protocol core in sync with upstream Zalos
    python3 scripts/auto-update-core.py --check   # dry run
    python3 scripts/auto-update-core.py           # apply core-only compat hunks + rebuild

Only protocol/login compat hunks from upstream are applied; app branding stays Sen.
