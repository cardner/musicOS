#!/bin/sh
# Build the open-source, proprietary-free musicOS p8 initramfs overlay bundle
# (init, boot.sh, bootui, bootshow) for ZX300A (PANEL_H=800) and/or WM1A
# (PANEL_H=854).
#
# Zero Sony binaries or kernel files are required or embedded.  The resulting
# overlay can be published directly in GitHub Releases / Actions and consumed
# by the browser-side P8 Patcher (or local scripts) to patch a user's own
# stock p8 backup entirely client-side.
#
# Usage:
#   ./initramfs/build-overlay.sh [zx300a|wm1a|all]
#
# Environment:
#   OUT   output directory (default: initramfs/out/overlay)
#   ZIG   path to zig binary (default: zig)
set -eu

HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO=$(dirname "$HERE")
TARGET="${1:-all}"
BUILD="${BUILD:-$HERE/build-overlay}"
OUT="${OUT:-$HERE/out/overlay}"
ZIG="${ZIG:-zig}"
CC="$ZIG cc -target arm-linux-gnueabihf.2.23 -s"

case "$TARGET" in
    zx300a) DEVICES="zx300a" ;;
    wm1a)   DEVICES="wm1a" ;;
    all)    DEVICES="zx300a wm1a" ;;
    *)
        echo "Usage: $0 [zx300a|wm1a|all]" >&2
        exit 2
        ;;
esac

for c in make python3 sha256sum tar gzip file "$ZIG"; do
    command -v "$c" >/dev/null 2>&1 || { echo "build-overlay.sh: missing command: $c" >&2; exit 1; }
done

mkdir -p "$BUILD/tmp" "$BUILD/zig-cache" "$OUT"
BUILD=$(CDPATH= cd -- "$BUILD" && pwd)
OUT=$(CDPATH= cd -- "$OUT" && pwd)
export TMPDIR="$BUILD/tmp"
export ZIG_GLOBAL_CACHE_DIR="$BUILD/zig-cache"
export ZIG_LOCAL_CACHE_DIR="$BUILD/zig-cache"

echo "==> generating EGL/GLES link stubs"
"$REPO/scripts/gen-egl-stub.sh" --cc "$CC" --out "$BUILD/egl-stub" \
    "$REPO/bootui/bootui.c" \
    "$REPO/player/platform/device/present_fbdev.c" \
    "$REPO/player/platform/device/present_fbdev_upload.c" \
    "$HERE/src/bootshow.c"

STAGE="$BUILD/stage"
rm -rf "$STAGE"
mkdir -p "$STAGE/common"
install -m 0755 "$HERE/root/init" "$STAGE/common/init"
install -m 0755 "$HERE/root/boot.sh" "$STAGE/common/boot.sh"

for dev in $DEVICES; do
    case "$dev" in
        zx300a) PANEL_H=800 ;;
        wm1a)   PANEL_H=854 ;;
    esac
    echo "==> building bootui + bootshow for $dev (PANEL_H=$PANEL_H)"
    make -B -C "$REPO/bootui" EGL_LIBS="$BUILD/egl-stub" CROSS_CC="$CC" PANEL_H="$PANEL_H"
    mkdir -p "$STAGE/$dev"
    install -m 0755 "$REPO/bootui/bootui" "$STAGE/$dev/bootui"
    "$ZIG" cc -target arm-linux-gnueabihf.2.23 -O2 -s \
        -DMUSICOS_PANEL_H="$PANEL_H" \
        -o "$STAGE/$dev/bootshow" "$HERE/src/bootshow.c" \
        -L"$BUILD/egl-stub" -lEGL -lGLESv2 -lm
    chmod 0755 "$STAGE/$dev/bootshow"

    for bin in bootui bootshow; do
        desc=$(file -b "$STAGE/$dev/$bin")
        case "$desc" in
            "ELF 32-bit LSB"*"ARM"*) ;;
            *) echo "build-overlay.sh: $dev/$bin is not an ARM 32-bit ELF ($desc)" >&2; exit 1 ;;
        esac
    done
done

GIT_REV="$(git -C "$REPO" describe --always --dirty 2>/dev/null || echo unknown)"
GIT_SHA="$(git -C "$REPO" rev-parse HEAD 2>/dev/null || echo unknown)"
BUILD_UTC="$(date -u +%Y-%m-%dT%H:%M:%SZ)"

python3 - "$STAGE" "$GIT_REV" "$GIT_SHA" "$BUILD_UTC" $DEVICES <<'PY'
import hashlib, json, os, sys

stage, git_rev, git_sha, build_utc = sys.argv[1:5]
devices = sys.argv[5:]

def file_entry(rel_path, target_path, mode="0755"):
    full = os.path.join(stage, rel_path)
    data = open(full, "rb").read()
    return {
        "src": rel_path,
        "path": target_path,
        "mode": mode,
        "size": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
    }

panel_map = {"zx300a": {"name": "Sony NW-ZX300A", "width": 480, "height": 800},
             "wm1a":   {"name": "Sony NW-WM1A",   "width": 480, "height": 854}}

manifest = {
    "schema": 1,
    "git_rev": git_rev,
    "git_sha": git_sha,
    "built_at": build_utc,
    "common": [
        file_entry("common/init", "init", "0755"),
        file_entry("common/boot.sh", "boot.sh", "0755"),
    ],
    "devices": {},
}

for dev in devices:
    info = panel_map[dev]
    manifest["devices"][dev] = {
        "name": info["name"],
        "panel_w": info["width"],
        "panel_h": info["height"],
        "files": [
            file_entry(f"{dev}/bootui", "bootui", "0755"),
            file_entry(f"{dev}/bootshow", "bootshow", "0755"),
        ],
    }

out_path = os.path.join(stage, "manifest.json")
with open(out_path, "w", encoding="utf-8") as f:
    json.dump(manifest, f, indent=2)
    f.write("\n")
PY

rm -rf "$OUT/files"
mkdir -p "$OUT/files"
cp -a "$STAGE"/. "$OUT/files"/

TAR="$OUT/musicos-initramfs-overlay.tar.gz"
tar --owner=0 --group=0 -cf - -C "$STAGE" . | gzip -9 -n > "$TAR"
(cd "$OUT" && sha256sum "$(basename "$TAR")" > "$(basename "$TAR").sha256")

echo "==> overlay artifacts ($OUT):"
ls -lh "$TAR" "$TAR.sha256"
cat "$OUT/files/manifest.json"
