#!/usr/bin/env bash
# Build an AppImage: Release build -> cmake --install into an AppDir ->
# bundle Qt -> pinned appimagetool 1.9.1 (see ci.yml cross-package step).
# Runs with no arguments, from any cwd; output is dist/Zalos-<version>-<arch>.AppImage.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"

BUILD_DIR="${BUILD_DIR:-$ROOT/build-appimage}"
APPDIR="$BUILD_DIR/AppDir"
VERSION="$(sed -n 's/^[[:space:]]*project(sen VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt | head -n1)"
[ -n "$VERSION" ] || { echo "❌ could not read version from CMakeLists.txt" >&2; exit 1; }

case "$(uname -m)" in
    x86_64|amd64)   TOOL_ARCH=x86_64;  TOOL_SHA256="ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0" ;;
    aarch64|arm64)  TOOL_ARCH=aarch64; TOOL_SHA256="f0837e7448a0c1e4e650a93bb3e85802546e60654ef287576f46c71c126a9158" ;;
    *) echo "❌ unsupported arch $(uname -m)" >&2; exit 1 ;;
esac

# bundle-qt6.sh wants one root holding lib/, plugins/ and qml/ (the /opt/qt6
# layout). Debian puts them in separate multiarch dirs; stage symlinks then.
if [ -n "${QT_ROOT:-}" ] && [ -d "$QT_ROOT/lib" ] && [ -d "$QT_ROOT/plugins" ]; then
    :
elif [ -d /opt/qt6/lib ]; then
    QT_ROOT=/opt/qt6
else
    QT_ROOT="$BUILD_DIR/qt-root"
    mkdir -p "$QT_ROOT"
    ln -sfn "$(qmake6 -query QT_INSTALL_LIBS)"   "$QT_ROOT/lib"
    ln -sfn "$(qmake6 -query QT_INSTALL_PLUGINS)" "$QT_ROOT/plugins"
    ln -sfn "$(qmake6 -query QT_INSTALL_QML)"     "$QT_ROOT/qml"
fi

echo "==> Configuring Release build (version $VERSION, Qt root $QT_ROOT)..."
cmake -S . -B "$BUILD_DIR/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_TESTING=OFF \
    -DSEN_QML_AOT=ON \
    -DCMAKE_PREFIX_PATH="$QT_ROOT" \
    -DCMAKE_INSTALL_PREFIX="$APPDIR/usr"
cmake --build "$BUILD_DIR/build" --parallel "$(nproc)"
cmake --install "$BUILD_DIR/build"

test -x "$APPDIR/usr/bin/sen" || { echo "❌ sen not installed into AppDir" >&2; exit 1; }
test -x "$APPDIR/usr/libexec/sen/sen-call" || { echo "❌ sen-call not installed into AppDir" >&2; exit 1; }
test -x "$APPDIR/usr/libexec/sen/sen-call-audio" || { echo "❌ sen-call-audio not installed into AppDir" >&2; exit 1; }

# AppRun (unmodified) execs usr/bin/zalos and the desktop file says Exec=zalos.
ln -sfn sen "$APPDIR/usr/bin/zalos"
cp packaging/appimage/AppRun "$APPDIR/AppRun"
chmod +x "$APPDIR/AppRun"
cp assets/sen.desktop "$APPDIR/sen.desktop"
cp assets/icons/sen.svg "$APPDIR/sen.svg"

echo "==> Bundling Qt..."
bash packaging/common/bundle-qt6.sh "$QT_ROOT" "$APPDIR/usr/lib/qt6-fallback" \
    "$APPDIR/usr/bin" "$APPDIR/usr/libexec/sen" --build-icu-shim

echo "==> Downloading/checking pinned appimagetool 1.9.1 ($TOOL_ARCH)..."
TOOL="$BUILD_DIR/appimagetool-$TOOL_ARCH.AppImage"
if [ ! -f "$TOOL" ]; then
    curl -sSfL --retry 5 --retry-delay 3 --retry-all-errors -o "$TOOL" \
        "https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-$TOOL_ARCH.AppImage"
fi
echo "$TOOL_SHA256  $TOOL" | sha256sum -c -
chmod +x "$TOOL"

mkdir -p dist
OUT="$ROOT/dist/Zalos-$VERSION-$TOOL_ARCH.AppImage"
echo "==> Packaging $OUT..."
ARCH="$TOOL_ARCH" "$TOOL" --appimage-extract-and-run "$APPDIR" "$OUT"
ls -lh "$OUT"
echo "✅ AppImage built: $OUT"
