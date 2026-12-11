#!/usr/bin/env bash
set -eo pipefail

BIN="${HOME}/.local/bin/sen"
RUST_LIB="${HOME}/.local/bin/libchatplus_core.so"
LIBEXEC_DIR="${HOME}/.local/libexec/sen"
DESKTOP="${HOME}/.local/share/applications/sen.desktop"
ICON="${HOME}/.local/share/icons/hicolor/scalable/apps/sen.svg"

rm -f "${BIN}" "${RUST_LIB}" "${DESKTOP}" "${ICON}"
rm -rf "${LIBEXEC_DIR}"

if command -v update-desktop-database &>/dev/null; then
    update-desktop-database "${HOME}/.local/share/applications" 2>/dev/null || true
fi

echo "✅ Sen has been uninstalled from current user environment (~/.local)."

