#!/usr/bin/env bash
# Rebuild Sen 1.0 from this patched upstream-derived tree, then package it.
# Re-runnable: SEN_STAGE / SEN_PKG / SEN_ZIP override the default paths.
set -eo pipefail

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
STAGE="${SEN_STAGE:-/home/dang/Projects/sen-build}"
PKG="${SEN_PKG:-/home/dang/Sen-1.0-package/Sen-1.0}"
ZIP="${SEN_ZIP:-/home/dang/Downloads/Sen-1.0-linux-x86_64.zip}"

# 1. clean staging copy (keeps the source tree and its custom untracked files intact)
rm -rf "$STAGE"
mkdir -p "$STAGE"
tar -C "$SRC" --exclude=.git --exclude='build*' -cf - . | tar -C "$STAGE" -xf -

# 2. rebrand text sources: upstream Zalos -> Sen. Never touch "Zalo" (the service).
while IFS= read -r -d '' f; do
    sed -i \
        -e 's/Zalos/Sen/g' \
        -e 's/zalos/sen/g' \
        -e 's/ZALOS/SEN/g' \
        -e 's/Chat+/Sen/g' \
        -e 's/chat-plus/sen/g' \
        "$f"
done < <(find "$STAGE" -type f \( \
    -name '*.cpp' -o -name '*.h' -o -name '*.qml' -o -name '*.qrc' -o \
    -name '*.txt' -o -name '*.json' -o -name '*.cmake' -o -name 'CMakeLists.txt' -o \
    -name '*.desktop' -o -name '*.xml' -o -name '*.md' -o -name '*.sh' \) -print0)

# Sen stays version 1.0 regardless of the upstream release number.
sed -i -E 's/project\(sen VERSION [0-9.]+/project(sen VERSION 1.0/' "$STAGE/CMakeLists.txt"

# 3. curated Sen assets win over the upstream ones
cp -f "$PKG/assets/icons/sen.svg" "$STAGE/assets/icons/sen.svg"
cp -f "$PKG/sen.desktop" "$STAGE/sen.desktop"
cp -f "$PKG/sen.desktop" "$STAGE/assets/sen.desktop"

# 4. build (Rust core is picked up from ../chatplus-rust relative to STAGE)
cmake -S "$STAGE" -B "$STAGE/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build "$STAGE/build" -j"$(nproc)"

# 5. package (strip debug symbols to keep the zip small)
strip "$STAGE/build/sen" "$STAGE/build/libchatplus_core.so" \
      "$STAGE/build/engines/zcall-cpp/engine/sen-call" \
      "$STAGE/build/engines/zcall-cpp/audio/sen-call-audio"
mkdir -p "$PKG/bin" "$PKG/libexec/sen"
cp -f "$STAGE/build/sen" "$PKG/bin/sen"
cp -f "$STAGE/build/libchatplus_core.so" "$PKG/bin/libsen_core.so"
cp -f "$STAGE/build/engines/zcall-cpp/engine/sen-call" "$PKG/libexec/sen/sen-call"
cp -f "$STAGE/build/engines/zcall-cpp/audio/sen-call-audio" "$PKG/libexec/sen/sen-call-audio"

rm -f "$ZIP"
(cd "$(dirname "$PKG")" && zip -qr "$ZIP" "$(basename "$PKG")")
echo "Sen package ready: $ZIP"
