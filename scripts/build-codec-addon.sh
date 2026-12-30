#!/usr/bin/env bash
#
# RFC-0003: Build a local, OTA-persistent BlueALSA optional codec addon bundle
# for personal use on Sony Walkman (NW-ZX300A / NW-WM1A).
#
# Uses either the prebuilt GHCR Buildroot base container
# (ghcr.io/musicos-for-walkman/musicos-br2-base:latest) or an existing local
# Buildroot output tree (--local-out) to compile only the requested codec
# libraries and BlueALSA 4.3.1 (~20-40 s).
#
# Output: musicos-addon-bluealsa-armv7.tar.gz (+ .sha256)
#
# IMPORTANT: Do NOT publicly redistribute binaries that link Fraunhofer FDK-AAC
# with GPL-covered libraries (including BlueZ libbluetooth).

set -euo pipefail

ROOT="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"

ENABLE_AAC=0
ENABLE_LDAC_DEC=0
ENABLE_APTX=0
OUT_TAR="$PWD/musicos-addon-bluealsa-armv7.tar.gz"
IMAGE="${MUSICOS_BR2_BASE_IMAGE:-ghcr.io/musicos-for-walkman/musicos-br2-base:latest}"
LOCAL_OUT=""
DL_DIR=""
JOBS="${JOBS:-$(nproc)}"
IN_CONTAINER="${MUSICOS_ADDON_IN_CONTAINER:-0}"

# Pinned upstream versions & checksums
FDK_AAC_VER="2.0.3"
FDK_AAC_URL="https://downloads.sourceforge.net/project/opencore-amr/fdk-aac/fdk-aac-${FDK_AAC_VER}.tar.gz"
FDK_AAC_SHA256="829b6b89eef382409cda6857fd82af84fabb63417b08ede9ea7a553f811cb79e"

OPEN_VELA_LDAC_REPO="https://github.com/open-vela/external_libldac.git"
OPEN_VELA_LDAC_REV="6e0474c954103ff7aefb7908b97e65522c9208fa"
OPEN_VELA_LDAC_VER="2.0.72"

FREEAPTX_VER="0.2.2"
FREEAPTX_URL="https://github.com/regularhunter/libfreeaptx/archive/refs/tags/${FREEAPTX_VER}.tar.gz"
FREEAPTX_SHA256="5ab5ebddf3f2eb7ce47a505b87460b00fc1ede99c70010796d3575ab31ea80bf"

BLUEALSA_VER="4.3.1"
BLUEALSA_URL="https://github.com/Arkq/bluez-alsa/archive/refs/tags/v${BLUEALSA_VER}.tar.gz"
BLUEALSA_SHA256="933fe898dfac21fdfeb5f4ffa685c2aa2db9c064d639170ac2652f156e956a2a"

usage() {
	cat <<'EOF'
Usage: ./scripts/build-codec-addon.sh [options]

Build a personal-use BlueALSA codec addon bundle (RFC-0003) that installs into
/opt3/musicOS/addons/bluealsa/ and survives A/B rootfs OTA updates.

Options:
  --aac                Include Fraunhofer FDK-AAC 2.0.3 (A2DP AAC source & sink)
  --ldac-dec           Include LDAC A2DP sink decoder (open-vela/external_libldac)
  --aptx               Include aptX & aptX HD source & sink (libfreeaptx 0.2.2)
  --out <file>         Output tarball path (default: ./musicos-addon-bluealsa-armv7.tar.gz)
  --image <ref>        Docker base image (default: ghcr.io/musicos-for-walkman/musicos-br2-base:latest)
  --local-out <dir>    Build directly against a local Buildroot output tree (no Docker)
  --dl-dir <dir>       Optional download cache directory (e.g. ./build/dl)
  --jobs <N>           Parallel compile jobs (default: nproc)
  -h, --help           Show this help

Examples:
  ./scripts/build-codec-addon.sh --aac --ldac-dec --aptx
  ./scripts/build-codec-addon.sh --aac --ldac-dec --aptx --local-out out/musicos-wm1a --dl-dir build/dl
EOF
}

while [ "$#" -gt 0 ]; do
	case "$1" in
		--aac) ENABLE_AAC=1 ;;
		--ldac-dec) ENABLE_LDAC_DEC=1 ;;
		--aptx) ENABLE_APTX=1 ;;
		--out) OUT_TAR="$2"; shift ;;
		--image) IMAGE="$2"; shift ;;
		--local-out) LOCAL_OUT="$2"; shift ;;
		--dl-dir) DL_DIR="$2"; shift ;;
		--jobs) JOBS="$2"; shift ;;
		-h|--help) usage; exit 0 ;;
		*) echo "build-codec-addon.sh: unknown option '$1'" >&2; usage >&2; exit 2 ;;
	esac
	shift
done

if [ "$ENABLE_AAC" -eq 0 ] && [ "$ENABLE_LDAC_DEC" -eq 0 ] && [ "$ENABLE_APTX" -eq 0 ]; then
	echo "build-codec-addon.sh: specify at least one of --aac, --ldac-dec, or --aptx" >&2
	usage >&2
	exit 2
fi

abs_path() {
	case "$1" in
		/*) printf '%s\n' "$1" ;;
		*) printf '%s/%s\n' "$PWD" "$1" ;;
	esac
}

OUT_TAR="$(abs_path "$OUT_TAR")"
[ -n "$LOCAL_OUT" ] && LOCAL_OUT="$(abs_path "$LOCAL_OUT")"
[ -n "$DL_DIR" ] && DL_DIR="$(abs_path "$DL_DIR")"

# If neither --local-out nor already inside the base container, re-exec in Docker.
if [ -z "$LOCAL_OUT" ] && [ "$IN_CONTAINER" -ne 1 ]; then
	if ! command -v docker >/dev/null 2>&1; then
		echo "build-codec-addon.sh: docker not found (pass --local-out <br2-out-dir> to build locally)" >&2
		exit 1
	fi
	out_dir="$(dirname -- "$OUT_TAR")"
	out_name="$(basename -- "$OUT_TAR")"
	mkdir -p "$out_dir"
	dl_mounts=()
	extra_args=()
	if [ -n "$DL_DIR" ]; then
		mkdir -p "$DL_DIR"
		dl_mounts=(-v "$DL_DIR:/dl-cache")
		extra_args=(--dl-dir /dl-cache)
	fi
	[ "$ENABLE_AAC" -eq 1 ] && extra_args+=(--aac)
	[ "$ENABLE_LDAC_DEC" -eq 1 ] && extra_args+=(--ldac-dec)
	[ "$ENABLE_APTX" -eq 1 ] && extra_args+=(--aptx)
	extra_args+=(--out "/out/$out_name" --local-out /opt/musicos-br2/out --jobs "$JOBS")

	echo "==> Running build inside $IMAGE"
	docker run --rm \
		-e MUSICOS_ADDON_IN_CONTAINER=1 \
		-e HOST_UID="$(id -u)" \
		-e HOST_GID="$(id -g)" \
		-v "$ROOT:/workspace:ro" \
		-v "$out_dir:/out" \
		"${dl_mounts[@]}" \
		-w /workspace \
		"$IMAGE" \
		bash -euo pipefail -c '
			/workspace/scripts/build-codec-addon.sh "$@"
			chown "$HOST_UID:$HOST_GID" /out/"$0" /out/"$0.sha256" 2>/dev/null || true
		' "$out_name" "${extra_args[@]}"
	exit 0
fi

if [ ! -d "$LOCAL_OUT/host/bin" ] || [ ! -d "$LOCAL_OUT/staging" ]; then
	echo "build-codec-addon.sh: invalid Buildroot output directory: $LOCAL_OUT" >&2
	exit 1
fi

BR_VER=""
if [ -r "$LOCAL_OUT/target/etc/musicos-release" ]; then
	BR_VER="$(awk -F= '/^buildroot=/{print $2; exit}' "$LOCAL_OUT/target/etc/musicos-release" | tr -d ' \r\n')"
fi
if [ -z "$BR_VER" ] && [ -r "$ROOT/br2-external/board/musicos/buildroot-version" ]; then
	BR_VER="$(tr -d ' \r\n' < "$ROOT/br2-external/board/musicos/buildroot-version")"
fi
if [ -z "$BR_VER" ]; then
	echo "build-codec-addon.sh: unable to determine BUILDROOT_VERSION" >&2
	exit 1
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/musicos-addon.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

SRC_DIR="$WORK/src"
STAGE_DIR="$WORK/stage"
BUNDLE_DIR="$WORK/bundle"
CACHE_DIR="${DL_DIR:-$WORK/cache}"
mkdir -p "$SRC_DIR" "$STAGE_DIR/usr/lib/pkgconfig" "$BUNDLE_DIR/bin" "$BUNDLE_DIR/lib" "$CACHE_DIR"

HOST_BIN="$LOCAL_OUT/host/bin"
SYSROOT="$LOCAL_OUT/staging"
TUPLE="arm-buildroot-linux-gnueabihf"

export PATH="$HOST_BIN:$PATH"
export CC="$HOST_BIN/${TUPLE}-gcc"
export CXX="$HOST_BIN/${TUPLE}-g++"
export AR="$HOST_BIN/${TUPLE}-ar"
export RANLIB="$HOST_BIN/${TUPLE}-ranlib"
export STRIP="$HOST_BIN/${TUPLE}-strip"
export READELF="$HOST_BIN/${TUPLE}-readelf"

for tool in "$CC" "$CXX" "$AR" "$RANLIB" "$STRIP" "$READELF"; do
	if [ ! -x "$tool" ]; then
		echo "build-codec-addon.sh: missing toolchain binary: $tool" >&2
		exit 1
	fi
done

verify_sha256() {
	file="$1"
	want="$2"
	got="$(sha256sum "$file" | awk '{print $1}')"
	if [ "$got" != "$want" ]; then
		echo "build-codec-addon.sh: SHA-256 mismatch for $file (got $got, expected $want)" >&2
		return 1
	fi
}

fetch_tarball() {
	name="$1"
	url="$2"
	want_sha="$3"
	shift 3
	for candidate in "$@"; do
		if [ -f "$candidate" ] && verify_sha256 "$candidate" "$want_sha" 2>/dev/null; then
			echo "$candidate"
			return 0
		fi
	done
	dest="$CACHE_DIR/$name"
	if [ -f "$dest" ] && verify_sha256 "$dest" "$want_sha" 2>/dev/null; then
		echo "$dest"
		return 0
	fi
	echo "==> Downloading $name" >&2
	curl -fSL --retry 3 -o "$dest.part" "$url"
	verify_sha256 "$dest.part" "$want_sha"
	mv "$dest.part" "$dest"
	echo "$dest"
}

CODEC_LIST="sbc"

# --- 1. Optional Fraunhofer FDK-AAC 2.0.3 ---------------------------------
if [ "$ENABLE_AAC" -eq 1 ]; then
	echo "==> Building fdk-aac $FDK_AAC_VER"
	fdk_tar="$(fetch_tarball "fdk-aac-${FDK_AAC_VER}.tar.gz" "$FDK_AAC_URL" "$FDK_AAC_SHA256" \
		"$CACHE_DIR/fdk-aac/fdk-aac-${FDK_AAC_VER}.tar.gz")"
	tar -xzf "$fdk_tar" -C "$SRC_DIR"
	(
		cd "$SRC_DIR/fdk-aac-${FDK_AAC_VER}"
		CFLAGS="-O3" CXXFLAGS="-O3" \
			./configure \
				--host="$TUPLE" \
				--prefix=/usr \
				--enable-shared \
				--disable-static
		make -j"$JOBS"
		make DESTDIR="$STAGE_DIR" install
	)
	rm -f "$STAGE_DIR/usr/lib"/*.la
	cp -a "$STAGE_DIR/usr/lib"/libfdk-aac.so.2* "$BUNDLE_DIR/lib/"
	"$STRIP" --strip-unneeded "$BUNDLE_DIR/lib"/libfdk-aac.so.2.* 2>/dev/null || true
	CODEC_LIST="$CODEC_LIST aac"
fi

# --- 2. Optional LDAC decoder + encoder (open-vela/external_libldac) ------
if [ "$ENABLE_LDAC_DEC" -eq 1 ]; then
	echo "==> Building libldac (open-vela $OPEN_VELA_LDAC_REV, encoder + decoder + ABR)"
	ldac_src="$SRC_DIR/libldac"
	cached_git_tar="$CACHE_DIR/libldac/libldac-${OPEN_VELA_LDAC_REV}-git4.tar.gz"
	if [ -f "$cached_git_tar" ]; then
		mkdir -p "$ldac_src"
		tar -xzf "$cached_git_tar" --strip-components=1 -C "$ldac_src"
	else
		git clone "$OPEN_VELA_LDAC_REPO" "$ldac_src"
		git -C "$ldac_src" checkout --detach "$OPEN_VELA_LDAC_REV"
	fi
	(
		cd "$ldac_src"
		"$CC" -O3 -fPIC -Iinc -Isrc -c src/ldaclib.c -o ldaclib.o
		"$CC" -O3 -fPIC -Iinc -Isrc -c src/ldacBT.c -o ldacBT.o
		"$CC" -shared -Wl,-soname,libldacBT.so.2 \
			-o "libldacBT.so.${OPEN_VELA_LDAC_VER}" ldacBT.o ldaclib.o -lm
		ln -sf "libldacBT.so.${OPEN_VELA_LDAC_VER}" libldacBT.so.2
		ln -sf "libldacBT.so.${OPEN_VELA_LDAC_VER}" libldacBT.so
		"$CC" -O3 -fPIC -Iabr/inc -Iinc -c abr/src/ldacBT_abr.c -o ldacBT_abr.o
		"$CC" -shared -Wl,-soname,libldacBT_abr.so.2 \
			-o "libldacBT_abr.so.${OPEN_VELA_LDAC_VER}" ldacBT_abr.o -L. -lldacBT
		ln -sf "libldacBT_abr.so.${OPEN_VELA_LDAC_VER}" libldacBT_abr.so.2
		ln -sf "libldacBT_abr.so.${OPEN_VELA_LDAC_VER}" libldacBT_abr.so

		install -D -m 0644 inc/ldacBT.h "$STAGE_DIR/usr/include/ldacBT.h"
		install -D -m 0644 abr/inc/ldacBT_abr.h "$STAGE_DIR/usr/include/ldacBT_abr.h"
		install -D -m 0755 "libldacBT.so.${OPEN_VELA_LDAC_VER}" \
			"$STAGE_DIR/usr/lib/libldacBT.so.${OPEN_VELA_LDAC_VER}"
		ln -sf "libldacBT.so.${OPEN_VELA_LDAC_VER}" "$STAGE_DIR/usr/lib/libldacBT.so.2"
		ln -sf "libldacBT.so.${OPEN_VELA_LDAC_VER}" "$STAGE_DIR/usr/lib/libldacBT.so"
		install -D -m 0755 "libldacBT_abr.so.${OPEN_VELA_LDAC_VER}" \
			"$STAGE_DIR/usr/lib/libldacBT_abr.so.${OPEN_VELA_LDAC_VER}"
		ln -sf "libldacBT_abr.so.${OPEN_VELA_LDAC_VER}" "$STAGE_DIR/usr/lib/libldacBT_abr.so.2"
		ln -sf "libldacBT_abr.so.${OPEN_VELA_LDAC_VER}" "$STAGE_DIR/usr/lib/libldacBT_abr.so"

		cat > "$STAGE_DIR/usr/lib/pkgconfig/ldacBT-enc.pc" <<EOF
prefix=$STAGE_DIR/usr
exec_prefix=\${prefix}
libdir=\${prefix}/lib
includedir=\${prefix}/include

Name: ldacBT-enc
Description: LDAC Bluetooth encoder library
Version: ${OPEN_VELA_LDAC_VER}
Libs: -L\${libdir} -lldacBT
Cflags: -I\${includedir}
EOF
		cat > "$STAGE_DIR/usr/lib/pkgconfig/ldacBT-dec.pc" <<EOF
prefix=$STAGE_DIR/usr
exec_prefix=\${prefix}
libdir=\${prefix}/lib
includedir=\${prefix}/include

Name: ldacBT-dec
Description: LDAC Bluetooth decoder library
Version: ${OPEN_VELA_LDAC_VER}
Libs: -L\${libdir} -lldacBT
Cflags: -I\${includedir}
EOF
		cat > "$STAGE_DIR/usr/lib/pkgconfig/ldacBT-abr.pc" <<EOF
prefix=$STAGE_DIR/usr
exec_prefix=\${prefix}
libdir=\${prefix}/lib
includedir=\${prefix}/include

Name: ldacBT-abr
Description: LDAC Bluetooth adaptive bit rate library
Version: 1.0.0
Libs: -L\${libdir} -lldacBT_abr
Cflags: -I\${includedir}
EOF
	)
	cp -a "$STAGE_DIR/usr/lib"/libldacBT.so.2* "$BUNDLE_DIR/lib/"
	cp -a "$STAGE_DIR/usr/lib"/libldacBT_abr.so.2* "$BUNDLE_DIR/lib/"
	"$STRIP" --strip-unneeded "$BUNDLE_DIR/lib"/libldacBT*.so.2.* 2>/dev/null || true
	CODEC_LIST="$CODEC_LIST ldac-enc ldac-dec"
else
	CODEC_LIST="$CODEC_LIST ldac-enc"
fi

# --- 2b. Optional libfreeaptx (aptX & aptX HD source & sink) --------------
if [ "$ENABLE_APTX" -eq 1 ]; then
	echo "==> Building libfreeaptx $FREEAPTX_VER (aptX & aptX HD)"
	aptx_tar="$(fetch_tarball "libfreeaptx-${FREEAPTX_VER}.tar.gz" "$FREEAPTX_URL" "$FREEAPTX_SHA256" \
		"$CACHE_DIR/libfreeaptx/libfreeaptx-${FREEAPTX_VER}.tar.gz")"
	tar -xzf "$aptx_tar" -C "$SRC_DIR"
	(
		cd "$SRC_DIR/libfreeaptx-${FREEAPTX_VER}"
		make CC="$CC" CFLAGS="-W -Wall -O3" LDFLAGS="" \
			"libfreeaptx.so.${FREEAPTX_VER}" libfreeaptx.so.0 libfreeaptx.so
		install -D -m 0644 freeaptx.h "$STAGE_DIR/usr/include/freeaptx.h"
		install -D -m 0755 "libfreeaptx.so.${FREEAPTX_VER}" \
			"$STAGE_DIR/usr/lib/libfreeaptx.so.${FREEAPTX_VER}"
		ln -sf "libfreeaptx.so.${FREEAPTX_VER}" "$STAGE_DIR/usr/lib/libfreeaptx.so.0"
		ln -sf "libfreeaptx.so.${FREEAPTX_VER}" "$STAGE_DIR/usr/lib/libfreeaptx.so"
		cat > "$STAGE_DIR/usr/lib/pkgconfig/libfreeaptx.pc" <<EOF
prefix=$STAGE_DIR/usr
exec_prefix=\${prefix}
libdir=\${exec_prefix}/lib
includedir=\${prefix}/include

Name: libfreeaptx
Description: Open Source aptX codec library
Version: ${FREEAPTX_VER}
Libs: -L\${libdir} -lfreeaptx
Cflags: -I\${includedir}
EOF
	)
	cp -a "$STAGE_DIR/usr/lib"/libfreeaptx.so.0* "$BUNDLE_DIR/lib/"
	"$STRIP" --strip-unneeded "$BUNDLE_DIR/lib"/libfreeaptx.so.0.* 2>/dev/null || true
	CODEC_LIST="$CODEC_LIST aptx aptx-hd"
fi

# Rewrite staged fdk-aac.pc prefix so pkg-config resolves directly into $STAGE_DIR
# without double-prefixing via PKG_CONFIG_SYSROOT_DIR.
if [ -f "$STAGE_DIR/usr/lib/pkgconfig/fdk-aac.pc" ]; then
	sed -i "s|^prefix=/usr$|prefix=$STAGE_DIR/usr|" "$STAGE_DIR/usr/lib/pkgconfig/fdk-aac.pc"
fi

# --- 3. Build BlueALSA 4.3.1 daemon against staging + addon libs ----------
echo "==> Building bluez-alsa $BLUEALSA_VER"
ba_tar="$(fetch_tarball "bluez-alsa-${BLUEALSA_VER}.tar.gz" "$BLUEALSA_URL" "$BLUEALSA_SHA256" \
	"$CACHE_DIR/musicos-bluez-alsa/musicos-bluez-alsa-${BLUEALSA_VER}.tar.gz" \
	"$CACHE_DIR/bluez-alsa/bluez-alsa-${BLUEALSA_VER}.tar.gz")"
tar -xzf "$ba_tar" -C "$SRC_DIR"

# Create a small pkg-config wrapper that checks $STAGE_DIR first via raw
# pkgconf (without Buildroot's sysroot prefixing) and falls back to Buildroot's
# host pkg-config wrapper (which applies sysroot to staging .pc files).
RAW_PKGCONF="$HOST_BIN/pkgconf"
if [ ! -x "$RAW_PKGCONF" ]; then
	RAW_PKGCONF="$(command -v pkg-config)"
fi

PKGCFG_WRAP="$WORK/pkg-config-addon"
cat > "$PKGCFG_WRAP" <<EOF
#!/bin/sh
if PKG_CONFIG_LIBDIR="$STAGE_DIR/usr/lib/pkgconfig" \
   PKG_CONFIG_PATH="" \
   PKG_CONFIG_SYSROOT_DIR="" \
   "$RAW_PKGCONF" "\$@" 2>/dev/null; then
	exit 0
fi
exec "$HOST_BIN/pkg-config" "\$@"
EOF
chmod +x "$PKGCFG_WRAP"

# When --ldac-dec is NOT requested, prevent an older local staging tree that
# still carries ldacBT-dec.pc from accidentally enabling HAVE_LDAC_DECODE.
if [ "$ENABLE_LDAC_DEC" -eq 0 ]; then
	cat > "$PKGCFG_WRAP" <<EOF
#!/bin/sh
for arg in "\$@"; do
	case "\$arg" in
		*ldacBT-dec*) exit 1 ;;
	esac
done
if PKG_CONFIG_LIBDIR="$STAGE_DIR/usr/lib/pkgconfig" \
   PKG_CONFIG_PATH="" \
   PKG_CONFIG_SYSROOT_DIR="" \
   "$RAW_PKGCONF" "\$@" 2>/dev/null; then
	exit 0
fi
exec "$HOST_BIN/pkg-config" "\$@"
EOF
	chmod +x "$PKGCFG_WRAP"
fi

BA_CONF_OPTS=(
	--host="$TUPLE"
	--prefix=/usr
	--disable-a2dpconf
	--disable-aplay
	--disable-cli
	--disable-debug-time
	--enable-ldac
	--disable-mp3lame
	--disable-mpg123
	--disable-msbc
	--disable-opus
	--disable-hcitop
	--disable-rfcomm
	--disable-midi
	--disable-systemd
	--disable-ofono
	--disable-upower
	--disable-lc3-swb
)
if [ "$ENABLE_AAC" -eq 1 ]; then
	BA_CONF_OPTS+=(--enable-aac)
else
	BA_CONF_OPTS+=(--disable-aac)
fi
if [ "$ENABLE_APTX" -eq 1 ]; then
	BA_CONF_OPTS+=(--enable-aptx --enable-aptx-hd --with-libfreeaptx)
else
	BA_CONF_OPTS+=(--disable-aptx --disable-aptx-hd)
fi

(
	cd "$SRC_DIR/bluez-alsa-${BLUEALSA_VER}"
	patch -p1 < "$ROOT/br2-external/package/musicos-bluez-alsa/0001-ldac-abr-new-api.patch"
	autoreconf -fi
	PKG_CONFIG="$PKGCFG_WRAP" \
	CFLAGS="-O3 -I$STAGE_DIR/usr/include" \
	LDFLAGS="-L$STAGE_DIR/usr/lib -Wl,-rpath-link,$STAGE_DIR/usr/lib" \
		./configure "${BA_CONF_OPTS[@]}"
	make -j"$JOBS" -C src bluealsa
	install -D -m 0755 src/bluealsa "$BUNDLE_DIR/bin/bluealsa"
)

"$STRIP" --strip-unneeded "$BUNDLE_DIR/bin/bluealsa"

# --- 4. Verify dynamic dependencies & write manifest.env ------------------
echo "==> Verifying linked codec dependencies"
NEEDED="$("$READELF" -d "$BUNDLE_DIR/bin/bluealsa" | grep NEEDED || true)"
echo "$NEEDED"
if [ "$ENABLE_AAC" -eq 1 ] && ! printf '%s\n' "$NEEDED" | grep -q 'libfdk-aac\.so\.2'; then
	echo "ERROR: --aac requested, but bluealsa did not link libfdk-aac.so.2" >&2
	exit 1
fi
if [ "$ENABLE_APTX" -eq 1 ] && ! printf '%s\n' "$NEEDED" | grep -q 'libfreeaptx\.so\.0'; then
	echo "ERROR: --aptx requested, but bluealsa did not link libfreeaptx.so.0" >&2
	exit 1
fi
if [ "$ENABLE_LDAC_DEC" -eq 1 ]; then
	if ! printf '%s\n' "$NEEDED" | grep -q 'libldacBT\.so\.2'; then
		echo "ERROR: --ldac-dec requested, but bluealsa did not link libldacBT.so.2" >&2
		exit 1
	fi
	if ! "$READELF" -s "$BUNDLE_DIR/bin/bluealsa" | grep -q 'ldacBT_decode'; then
		echo "ERROR: --ldac-dec requested, but bluealsa lacks ldacBT_decode symbol" >&2
		exit 1
	fi
fi

cat > "$BUNDLE_DIR/manifest.env" <<EOF
ADDON_SCHEMA=1
BUILDROOT_VERSION=$BR_VER
BLUEALSA_VERSION=$BLUEALSA_VER
CODECS="$CODEC_LIST"
EOF
chmod 0644 "$BUNDLE_DIR/manifest.env"

# --- 5. Pack tarball & sha256 ---------------------------------------------
mkdir -p "$(dirname -- "$OUT_TAR")"
tar --owner=0 --group=0 -czf "$OUT_TAR" -C "$BUNDLE_DIR" manifest.env bin lib
(
	cd "$(dirname -- "$OUT_TAR")"
	sha256sum "$(basename -- "$OUT_TAR")" > "$(basename -- "$OUT_TAR").sha256"
)

ls -lh "$OUT_TAR" "$OUT_TAR.sha256"
cat "$OUT_TAR.sha256"

cat <<EOF

==> Addon built successfully (BUILDROOT_VERSION=$BR_VER, CODECS="$CODEC_LIST")

Install via SSH (immediate):
  ssh root@<walkman-ip> 'mkdir -p /opt3/musicOS/addons/bluealsa && gzip -dc | tar -xof - -C /opt3/musicOS/addons/bluealsa && /etc/init.d/S41bluealsa restart' < "$OUT_TAR"

Or install via USB / internal storage drop-in (applies on next boot):
  Copy "$OUT_TAR" to /contents/musicOS/addons/bluealsa.tar.gz and reboot.

REMINDER: Built for personal use only. Do NOT redistribute binaries linking
Fraunhofer FDK-AAC with GPL-covered libraries (including BlueZ libbluetooth).
EOF
