#!/usr/bin/env bash
set -eo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

SOURCE_INPUT="${1:-}"

if [ -z "${SOURCE_INPUT}" ]; then
    if [ -f "${ROOT_DIR}/build/sen" ]; then
        SOURCE_INPUT="${ROOT_DIR}/build/sen"
    else
        SOURCE_INPUT="$(ls -1v "${ROOT_DIR}"/dist/Sen-*-x86_64.AppImage 2>/dev/null | tail -n 1 || true)"
    fi
fi

if [ -z "${SOURCE_INPUT}" ] || [ ! -f "${SOURCE_INPUT}" ]; then
    echo "❌ Executable binary or AppImage not found."
    echo "Please build it first via podman compose or specify path: ./scripts/install-user.sh <path>"
    exit 1
fi

BIN_DIR="${HOME}/.local/bin"
LIBEXEC_DIR="${HOME}/.local/libexec/sen"
APP_DIR="${HOME}/.local/share/applications"
ICON_DIR="${HOME}/.local/share/icons/hicolor/scalable/apps"

mkdir -p "${BIN_DIR}" "${APP_DIR}" "${ICON_DIR}" "${LIBEXEC_DIR}"

echo "==> Installing Sen executable from ${SOURCE_INPUT} to ${BIN_DIR}/sen..."
cp -f "${SOURCE_INPUT}" "${BIN_DIR}/sen"
chmod +x "${BIN_DIR}/sen"

echo "==> Installing call engines to ${LIBEXEC_DIR}..."
ENGINE_BUILD_DIR="${ROOT_DIR}/build/engines/zcall-cpp"
for expected in \
    "${ENGINE_BUILD_DIR}/engine/sen-call" \
    "${ENGINE_BUILD_DIR}/audio/sen-call-audio" \
    "${ROOT_DIR}/build/libchatplus_core.so"; do
    if [ ! -f "${expected}" ]; then
        echo "❌ Expected file not found: ${expected}" >&2
        echo "Please build Sen first (engines and the Rust core live under ${ROOT_DIR}/build)." >&2
        exit 1
    fi
done
for entry in "sen-call:engine" "sen-call-audio:audio"; do
    engine="${entry%%:*}"
    subdir="${entry#*:}"
    cp -f "${ENGINE_BUILD_DIR}/${subdir}/${engine}" "${LIBEXEC_DIR}/${engine}"
    chmod +x "${LIBEXEC_DIR}/${engine}"
done

echo "==> Installing Rust core to ${BIN_DIR}/libchatplus_core.so..."
cp -f "${ROOT_DIR}/build/libchatplus_core.so" "${BIN_DIR}/libchatplus_core.so"

echo "==> Installing icon to ${ICON_DIR}/sen.svg..."
if [ -f "${ROOT_DIR}/assets/icons/sen-icon.svg" ]; then
    cp -f "${ROOT_DIR}/assets/icons/sen-icon.svg" "${ICON_DIR}/sen.svg"
fi

echo "==> Creating desktop entry at ${APP_DIR}/sen.desktop..."
rm -f "${APP_DIR}/sen.desktop"
cat << EOF > "${APP_DIR}/sen.desktop"
[Desktop Entry]
Name=Sen
Comment=Native Qt6 (C++/QML) messaging client for Zalo on Linux
Exec=${BIN_DIR}/sen %u
Icon=sen
Terminal=false
Type=Application
Categories=Network;InstantMessaging;Chat;Qt;
MimeType=x-scheme-handler/zalo;
StartupWMClass=sen
Keywords=zalo;chat;im;messaging;chatplus;
EOF
chmod +x "${APP_DIR}/sen.desktop"

if command -v update-desktop-database &>/dev/null; then
    update-desktop-database "${APP_DIR}" 2>/dev/null || true
fi

echo "==> Verifying installed executable..."
if "${BIN_DIR}/sen" --help &>/dev/null; then
    echo "✅ Execution self-test verified: ${BIN_DIR}/sen is operational."
else
    echo "⚠️ Note: Host dependencies check warning. You can test run via container if system Qt libraries differ."
fi

echo "=========================================================="
echo "✅ Sen installed successfully for current user!"
echo "📍 Binary: ${BIN_DIR}/sen"
echo "📍 Desktop Entry: ${APP_DIR}/sen.desktop"
echo "You can launch Sen from your application launcher or terminal:"
echo "    ${BIN_DIR}/sen"
echo "=========================================================="
