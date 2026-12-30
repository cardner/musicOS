# RFC-0003: Clean Public Base Rootfs & Local Optional Codec Addons

- **Status**: Implemented
- **Date**: 2026-12-28 (implemented 2026-12-30)
- **Scope**: `br2-external/package/libldac/`, `br2-external/package/musicos-bluez-alsa/`, `br2-external/board/musicos/rootfs-overlay/etc/init.d/S41bluealsa`, `scripts/`, `.github/workflows/`

## 1. Context

musicOS distributes public source code and intends to publish clean, redistributable A/B rootfs images via GitHub Actions / GitHub Releases. Two Bluetooth A2DP codec components have distinct licensing and patent profiles:

1. **LDAC Transmit (A2DP Source / Encoder)**: Sony formally contributed the LDAC encoder (`platform/external/libldac`) to AOSP under **Apache-2.0**, which includes an express patent license (Section 3). Mainstream Linux distributions (Debian, Fedora, Arch) ship the LDAC encoder by default alongside BlueZ (`GPL-2.0-or-later`, compatible with Apache-2.0 under GPLv3) and BlueALSA (`MIT`).
2. **LDAC Receive (A2DP Sink / Decoder)** and **Bluetooth AAC (Fraunhofer FDK-AAC)**:
   - **FDK-AAC** is GPL-incompatible (cannot be legally linked into `bluealsa` alongside `libbluetooth` for public redistribution) and carries no AAC patent grant. It is already disabled in `br2-external/configs/musicos_defconfig` and blocked by CI compliance gates.
   - **LDAC Decoder** is currently pulled from `open-vela/external_libldac` in [libldac.mk](../../br2-external/package/libldac/libldac.mk). Because Sony has never published the LDAC decoder through AOSP or an official Sony open-source channel, third-party redistribution of the decoder binary sits in a legally ambiguous area compared to the AOSP encoder.

At the same time, power users who build locally for personal use on their own Sony Walkman hardware may still want Bluetooth AAC (source/sink) or LDAC sink without rebuilding the entire Buildroot image from scratch or re-installing codecs on every A/B OTA update.

## 2. Goals & Non-Goals

### Goals
1. **Clean public base rootfs**: Public CI artifacts and GitHub Releases ship:
   - **Bluetooth A2DP Source**: `SBC` + upstream AOSP **LDAC Encoder** (`platform/external/libldac`, encoder + ABR only; no `ldacBT-dec.pc`, no `HAVE_LDAC_DECODE`).
   - **Bluetooth A2DP Sink**: `SBC`.
   - **Zero** FDK-AAC and **zero** LDAC decoder binaries or headers in public images.
2. **OTA-persistent local addon hook**: Allow users to drop a locally built codec addon into `/opt3/musicOS/addons/bluealsa/` (writable ext4 partition that survives A/B rootfs upgrades) without modifying the read-only rootfs or requiring kernel `overlayfs` (unavailable on stock Linux `3.10.26`).
3. **Fast user-side local build (~30 s)**: Provide a standalone build recipe script (`scripts/build-codec-addon.sh`) that reuses the prebuilt GHCR Buildroot base container (`ghcr.io/musicos-for-walkman/musicos-br2-base`) to compile only the requested codec libraries and `bluealsa` (~1.5 MB tarball) without rebuilding Buildroot, glibc, FFmpeg, or LVGL.
4. **Safe automatic fallback**: Validate Buildroot ABI compatibility before launching an addon and automatically fall back to the built-in `/usr/bin/bluealsa` if the addon is incompatible, corrupted, or crashes on startup.

### Non-Goals
- Hosting, building, or distributing prebuilt FDK-AAC or LDAC-decoder addon binaries in GitHub Actions, GitHub Releases, or any project-maintained server.
- Patching upstream BlueALSA to introduce a custom `dlopen()` codec plugin ABI (BlueALSA 4.3.1 binds codecs at compile time via `#if ENABLE_AAC` / `#if ENABLE_LDAC` / `#if HAVE_LDAC_DECODE`).
- Requiring kernel changes or `overlayfs` mounts on the stock `3.10.26` kernel.

## 3. Architectural Observation

Inspecting the linked target binaries confirms a clean isolation boundary:
- `bluealsa-cli` links only `libdbus-1`, `libm`, `libc`.
- `libasound_module_pcm_bluealsa.so` links only `libasound`, `libdbus-1`, `libm`, `libc`.
- `musicosd` and frontends communicate with BlueALSA strictly over ALSA PCM and D-Bus (`org.bluealsa`) and never link `libfdk-aac` or `libldac`.
- **Only `/usr/bin/bluealsa`** links `libsbc`, `libldacBT`, `libldacBT_abr`, and (when enabled) `libfdk-aac`.

Therefore, replacing `/usr/bin/bluealsa` at launch time with a self-contained `/opt3/musicOS/addons/bluealsa/` bundle (binary + codec `.so`s) requires zero changes to `musicosd`, ALSA plugins, D-Bus policy, or frontends.

## 4. Public Base Rootfs Changes

### 4.1 Upstream AOSP `libldac` (Encoder-Only) by Default
Update [br2-external/package/libldac/libldac.mk](../../br2-external/package/libldac/libldac.mk) and [Config.in](../../br2-external/package/libldac/Config.in):
- Default source: official AOSP `platform/external/libldac` (or pinned mirror of the exact upstream AOSP commit), Apache-2.0, installing only:
  - `libldacBT_enc.so.2` + `ldacBT-enc.pc`
  - `libldacBT_abr.so.2` + `ldacBT-abr.pc`
  - **No** `ldacBT-dec.pc` (`HAVE_LDAC_DECODE` remains disabled in `musicos-bluez-alsa`).
- Optional local-only Kconfig toggle `BR2_PACKAGE_LIBLDAC_DECODER` (default `n`, clearly marked for local/private builds only) if someone still builds a monolithic local image via `buildroot.sh`.
- Add a CI compliance assertion in `.github/workflows/rootfs-base.yml` and `.github/workflows/rootfs.yml` verifying that public builds contain neither `libfdk-aac*` nor `ldacBT-dec.pc` / `A2DP-sink LDAC` symbols.

## 5. Runtime Addon Contract (`/opt3/musicOS/addons/bluealsa/`)

### 5.1 Directory Layout
```text
/opt3/musicOS/addons/bluealsa/
├── manifest.env              # key=value ABI & metadata guard
├── bin/
│   └── bluealsa              # compiled against matching Buildroot staging
└── lib/
    ├── libfdk-aac.so.2*      # optional (if built with --aac)
    ├── libfreeaptx.so.0*     # optional (if built with --aptx)
    ├── libldacBT.so.2*       # optional (if built with --ldac-dec)
    └── libldacBT_abr.so.2*   # optional
```

Example `manifest.env`:
```sh
ADDON_SCHEMA=1
BUILDROOT_VERSION=2026.02.3
BLUEALSA_VERSION=4.3.1
CODECS="sbc aac ldac-enc ldac-dec"
```

### 5.2 Launch & Fallback Logic (`S41bluealsa`)
Update [S41bluealsa](../../br2-external/board/musicos/rootfs-overlay/etc/init.d/S41bluealsa):
1. Read `buildroot=` from `/etc/musicos-release`.
2. If `/opt3/musicOS/addons/bluealsa/bin/bluealsa` is executable and `/opt3/musicOS/addons/bluealsa/manifest.env` declares `ADDON_SCHEMA=1` with `BUILDROOT_VERSION` matching the running rootfs:
   - Run the addon binary with `LD_LIBRARY_PATH=/opt3/musicOS/addons/bluealsa/lib` and the same `$ARGS` (`-p a2dp-source -p a2dp-sink -c ldac --a2dp-volume` plus `bt.conf` LDAC quality).
   - Verify startup (process remains alive briefly and/or `start-stop-daemon` succeeds).
3. If ABI mismatches, verification fails, or the addon exits immediately on startup:
   - Log a clear warning (e.g., `bluealsa addon rejected/failed; falling back to built-in /usr/bin/bluealsa`).
   - Launch `/usr/bin/bluealsa` with default library search path so Bluetooth remains functional.

### 5.3 Installation Workflows
Two zero-friction ways for users to install their locally built `musicos-addon-bluealsa-armv7.tar.gz`:
1. **SSH install (immediate)**:
   - Unpack into `/opt3/musicOS/addons/bluealsa/` and run `/etc/init.d/S41bluealsa restart`.
2. **Optional USB / internal-storage drop-in installer (no SSH required, on-device confirmation required)**:
   - `S41bluealsa start` **never** silently extracts or applies drop-in files on boot (preventing unattended code execution if a file is written to internal storage over UMS).
   - Instead, `musicosd` detects `/contents/musicOS/addons/bluealsa.tar.gz` (install) or `/contents/musicOS/addons/bluealsa.remove` (uninstall) via `lstat()` only (without reading or decompressing the archive) and surfaces a blocking confirmation modal on the main UI (`musicos-shell`).
   - The user must explicitly choose between:
     - **Install / Uninstall (Continue)**: `musicos-shell` sends `bt.addon_decide` (`primary`/`controller` only; blocked for `webd` and `observer`), and `musicosd` runs `/etc/init.d/S41bluealsa apply-install` or `apply-remove` asynchronously. `apply-install` validates archive structure (no symlinks, no absolute paths, no `..`, regular files/symlinks only, bounded size ≤ 8 MiB, valid `manifest.env` matching `BUILDROOT_VERSION`), swaps atomically into `/opt3/musicOS/addons/bluealsa`, renames the archive to `bluealsa.tar.gz.installed` (or `.rejected` with `.log` on failure), and restarts `bluealsa` immediately (no reboot required).
     - **Cancel & Delete**: `musicosd` unlinks the pending drop-in file (`bluealsa.tar.gz` or `bluealsa.remove`) without modifying `/opt3/musicOS/addons/bluealsa/` or invoking any script.

### 5.4 Future Extensibility (FFmpeg)
If a future release ever splits optional FFmpeg decoders out of the base rootfs, the same `/opt3/musicOS/addons/<name>/` convention applies cleanly: `/opt3/musicOS/addons/ffmpeg/lib/libavcodec.so.*` loaded via `LD_LIBRARY_PATH` in the `musicosd` init script, gated by the same `BUILDROOT_VERSION` manifest check and fallback.

## 6. Local Addon Builder (`scripts/build-codec-addon.sh`)

Provide a self-contained recipe script for local user builds:
```sh
# Example usage (runs inside GHCR base container, ~30 s, no full rootfs build):
./scripts/build-codec-addon.sh --aac --ldac-dec --aptx --out ./musicos-addon-bluealsa-armv7.tar.gz
```

Steps performed inside `ghcr.io/musicos-for-walkman/musicos-br2-base:<tag>` (or a local `out/musicos` Buildroot tree when `--local-out` is passed):
1. Uses the prebuilt `arm-buildroot-linux-gnueabihf` toolchain and staging sysroot (`/opt/musicos-br2/staging` containing `alsa-lib`, `bluez5_utils`, `glib2`, `sbc`).
2. Downloads and verifies upstream tarballs/commits directly from upstream sources (with pinned SHA-256 / commit hash):
   - `--aac`: Fraunhofer `fdk-aac` 2.0.3 (A2DP AAC source & sink)
   - `--ldac-dec`: `open-vela/external_libldac` (combined LDAC encoder + decoder + ABR)
   - `--aptx`: `libfreeaptx` 0.2.2 (LGPL-2.1+, A2DP aptX & aptX HD source & sink)
3. Compiles `bluez-alsa` 4.3.1 against the temporary addon prefix with the requested `--enable-aac` / `--enable-ldac` / `--enable-aptx --enable-aptx-hd --with-libfreeaptx` flags.
4. Packages `manifest.env`, `bin/bluealsa`, and `lib/*.so*` into `musicos-addon-bluealsa-armv7.tar.gz` + `.sha256`.
5. Prints an explicit personal-use compliance reminder (do not redistribute binaries linking FDK-AAC with GPL `libbluetooth`).

## 7. Security & Failure Modes

- **Unattended drop-in RCE mitigation**: Drop-in files under `/contents/musicOS/addons/` (`bluealsa.tar.gz` / `bluealsa.remove`) are never auto-installed or auto-removed during `S41bluealsa start`, and `musicosd` never reads or decompresses an unconfirmed archive (`lstat()` only). Execution requires explicit on-device confirmation via `bt.addon_decide` (restricted to `primary` / `controller` roles; denied to `webd` and `observer`), and tapping outside the modal scrim does not trigger deletion.
- **Archive traversal / symlink escape**: Confirmed `apply-install` extraction validates tar entries (rejects symlink archives, leading `/`, `..`, device nodes, or symlinks pointing outside the addon directory) and enforces a strict size limit (≤ 8 MiB) before swapping into `/opt3/musicOS/addons/bluealsa`.
- **ABI drift after Buildroot upgrade**: Enforced by comparing `BUILDROOT_VERSION` in `manifest.env` against `/etc/musicos-release`; stale addons are skipped cleanly with automatic fallback to `/usr/bin/bluealsa`.
- **Crash loop protection**: If the addon fails to start, `S41bluealsa` immediately falls back to built-in `/usr/bin/bluealsa` rather than leaving Bluetooth dead.

## 8. Resolved Decisions

1. **Base `libldac` source**: Public `br2-external/package/libldac/libldac.mk` now defaults to upstream AOSP `platform/external/libldac` (pinned commit `eeee1a3f5f8df1282e3a6d297085885fd886737b`, installing `libldacBT_enc.so.2` + `libldacBT_abr.so.2` only, no `ldacBT-dec.pc`). `open-vela/external_libldac` is gated behind `BR2_PACKAGE_LIBLDAC_DECODER` (default `n`, local/private builds only) and the local addon builder.
2. **Drop-in USB install**: Supported via `S41bluealsa apply-install` / `apply-remove` gated behind an on-device confirmation modal (`musicosd` `lstat()` monitor + `bt.addon_decide` RPC restricted to `primary`/`controller` + main-UI modal offering **Install/Uninstall** vs **Cancel & Delete**). `S41bluealsa start` never silently processes drop-ins on boot; confirmed installs enforce the 8 MiB size cap, archive entry type/path traversal checks, symlink escape rejection, non-executing `manifest.env` key-value parsing, atomic swap, and `.installed`/`.rejected`+`.log` status handling.
3. **Device status visibility**: `S41bluealsa` writes `/run/musicos/bluealsa-addon.status` (`state=builtin|active|fallback`, `codecs=...`, optional `reason=...`), and the on-device `Settings -> About` page displays a **Bluetooth Codecs** row showing whether the built-in stack, a local addon (with its enabled codecs), or a fallback is active.
4. **Local monolithic build flags**: Kept `MUSICOS_ENABLE_FDK_AAC=1` in [scripts/buildroot.sh](../../scripts/buildroot.sh) and added matching `MUSICOS_ENABLE_LDAC_DEC=1` for private monolithic builds, alongside `scripts/build-codec-addon.sh` for fast standalone addon bundles.
