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

# OpenH264 is dlopen'd by sen (no DT_NEEDED): without the headers at build
# time the codec is compiled out entirely, so fail here instead of silently
# shipping an AppImage with audio-only calls.
if [ ! -f /usr/include/wels/codec_api.h ] && [ ! -f "$QT_ROOT/include/wels/codec_api.h" ]; then
    echo "❌ OpenH264 headers (wels/codec_api.h) not found: install libopenh264-dev (Debian/Ubuntu) or openh264-devel (Fedora)" >&2
    exit 1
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

# Copy the OpenH264 runtime next to the bundled Qt libs: bundle-qt6.sh only
# collects DT_NEEDED libraries, and sen dlopen()s libopenh264 at runtime.
# AppRun puts usr/lib/qt6-fallback/lib on LD_LIBRARY_PATH, so dlopen finds it.
# (After bundle-qt6.sh, which rm -rf's that directory first.)
OPENH264_SRC=""
for cand in /lib/*/libopenh264.so.[0-9]* /usr/lib/*/libopenh264.so.[0-9]* /usr/lib/libopenh264.so.[0-9]* "$QT_ROOT/lib"/libopenh264.so.[0-9]*; do
    if [ -e "$cand" ]; then OPENH264_SRC="$cand"; break; fi
done
if [ -z "$OPENH264_SRC" ]; then
    OPENH264_SRC="$(ldconfig -p 2>/dev/null | awk '/libopenh264\.so\.[0-9]+ \(/{print $NF; exit}')"
fi
if [ -z "$OPENH264_SRC" ] || [ ! -e "$OPENH264_SRC" ]; then
    echo "❌ libopenh264 runtime library not found: install libopenh264-8/libopenh264 (Debian/Ubuntu) or openh264 (Fedora) — it is dlopen'd at runtime and must be bundled for video calls" >&2
    exit 1
fi
# sen dlopen()s the SONAME (libopenh264.so.8 etc.), so copy under that name,
# not the versioned on-disk filename (libopenh264.so.2.6.0).
OPENH264_NAME="$(readelf -d "$OPENH264_SRC" 2>/dev/null | sed -n 's/.*\[\(libopenh264\.so\.[0-9]*\)\].*/\1/p' | head -n1)"
[ -n "$OPENH264_NAME" ] || OPENH264_NAME="$(basename "$OPENH264_SRC")"
echo "==> Bundling OpenH264 runtime: $OPENH264_SRC -> $OPENH264_NAME"
cp -L "$OPENH264_SRC" "$APPDIR/usr/lib/qt6-fallback/lib/$OPENH264_NAME"

# The Rust core is built only when cargo is found (CMakeLists.txt:186-190);
# without it the build above succeeds silently without libchatplus_core.so.
# Fail loudly here rather than ship an AppImage whose Rust core is missing.
test -f "$APPDIR/usr/bin/libchatplus_core.so" || {
    echo "❌ libchatplus_core.so missing from AppDir ($APPDIR/usr/bin/): Rust core was not built — is cargo installed and ../chatplus-rust/Cargo.toml present?" >&2
    exit 1
}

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
