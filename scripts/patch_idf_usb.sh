#!/bin/bash
# ESP-IDF's usb component (the USB host library) with third_party/idf-usb-shared-ctrl-chan.patch: control pipes hold one of the
# S3's 8 host channels only while a transfer runs (docs/usb.md, "Host channels"). The result is third_party/usb under the tree
# given (default: this checkout), a copy of $IDF_PATH/components/usb that firmware/CMakeLists.txt adds as an extra component
# directory: a component of the same name there takes the place of ESP-IDF's own, and ESP-IDF itself is never touched (other
# builds share it). The patch is against ESP-IDF v5.5.6 only: another version stops the build here. Run by scripts/build.sh
# (and tests/run.sh for the host test); never committed.
# Usage: scripts/patch_idf_usb.sh [tree]     IDF_PATH set (export.sh): used as it is; otherwise scripts/env.sh sets it up.
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
TREE="${1:-$HERE}"
if [ -z "${IDF_PATH:-}" ]; then
    . "$HERE/scripts/env.sh"
fi
sum() { if command -v sha256sum > /dev/null; then sha256sum "$@"; else shasum -a 256 "$@"; fi; }
WANT="5.5.6"
SRC="$IDF_PATH/components/usb"
PATCH="$HERE/third_party/idf-usb-shared-ctrl-chan.patch"
DEST="$TREE/third_party/usb"
VER="$(awk -F'[ )]' '/^set\(IDF_VERSION_(MAJOR|MINOR|PATCH) /{v = v (v == "" ? "" : ".") $2} END{print v}' "$IDF_PATH/tools/cmake/version.cmake" 2>/dev/null || true)"
if [ "$VER" != "$WANT" ]; then
    echo "patch_idf_usb: ESP-IDF at $IDF_PATH is '${VER:-unknown}', the patch $PATCH is for $WANT only: make the patch again for that version (docs/usb.md)" >&2
    exit 1
fi
# made again only when ESP-IDF's sources or the patch are not what the copy was made from: new files would get new modification
# times and ninja would compile the usb component again on every build
STAMP="$DEST/.jank-patch-stamp"
NEW_STAMP="idf-$VER $(cat "$SRC/hcd_dwc.c" "$PATCH" | sum | cut -d' ' -f1)"
if [ -d "$DEST" ] && [ "$(cat "$STAMP" 2>/dev/null)" = "$NEW_STAMP" ]; then
    echo "ESP-IDF usb with shared control channels: $DEST (as it was)"
    exit 0
fi
rm -rf "$DEST"
mkdir -p "$TREE/third_party"
cp -R "$SRC" "$DEST"
rm -rf "$DEST/test_apps" "$DEST/host_test"    # ESP-IDF's own tests of it: not built here
if ! (cd "$DEST" && patch -p1 --forward --silent < "$PATCH"); then
    rm -rf "$DEST"
    echo "patch_idf_usb: $PATCH does not apply to $SRC (ESP-IDF $VER, changed?)" >&2
    exit 1
fi
rm -f "$DEST"/*.orig
echo "$NEW_STAMP" > "$STAMP"
echo "ESP-IDF usb with shared control channels: $DEST"
