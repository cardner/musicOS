# AGENTS.md — Engineering Guardrails for musicOS

This file defines repository-wide engineering invariants, verification gates, and change workflows for contributors and coding agents working on `musicOS`.

## 1. Architecture & Layering Boundaries

Keep strict one-way dependencies across components (enforced mechanically by `scripts/arch-check.py`):

- **`player/daemon/`** (`musicosd`): Exclusively owns ALSA/audio output, mixing, decoding (FFmpeg/TagLib/SQLite), Bluetooth/Wi-Fi/AirPlay/USB hardware, power state, and control-plane RPC. Must never depend on LVGL or frontend code (**A1/A2**).
- **`player/shared/wire/`** (`libmusicos_wire.a`, **MIT**): Pure wire utilities (JSON, EQ math, SHM data planes such as `wire/tap_shm.h`). Zero daemon or frontend dependencies.
- **`player/sdk/`** (`libmusicos_frontend.a`, **MIT**): C99 frontend SDK exposing RPC, state views, library queries, and SHM helpers. Must compile with `-Iplayer/sdk/include -Iplayer/shared/wire/include` only (**A11/A12**).
- **`player/platform/`** (`libmusicos_platform.a`): Display/EGL/fbdev presenter and input backend shared by native frontends and `bootui` (**A16**).
- **`player/frontends/{lvgl,classic,ref}/`**: Swappable UI processes (`musicos-shell`, `musicos-ui-classic`, `musicos-ui-ref`). Must talk to `musicosd` exclusively via `libmusicos_frontend.a` / `libmusicos_wire.a` / `libmusicos_platform.a`. **Zero** `daemon/` includes (**A13**), **zero** shadow symbols (**A14**), and **zero** direct links to FFmpeg, ALSA, SQLite, TagLib, or GLib (verified by `shell-audit` / `classic-audit` / `ref-audit`).
- **`webd/`** (Rust, **MIT**) & **`webui/`** (React/TypeScript, **MIT**): Unprivileged HTTP/REST + MCP daemon and management client talking to `musicosd` over IPC.
- **`br2-external/`**: Buildroot external tree (`musicos_defconfig`, overlay, packages, board hooks).

## 2. Mandatory Verification Gates

Run the relevant checks before finishing any change:

```sh
# Architecture, file-size ratchet (A10 <= 600 lines), protocol doc parity (A15), doc links (A6)
make -C player lint

# Bilingual i18n catalog integrity & no hardcoded CJK in C sources
python3 scripts/i18n-check.py --strict-cjk

# Desktop simulator, ARM cross-builds, and dynamic-dependency audits
make -C player host shell-dev ui-classic-dev
make -C player shell-audit classic-audit

# Sanitizers & unit tests (when touching core/wire/SDK/wheel/audio)
SANITIZE=1 make -C player mf-test rpc-test classic-wheel-test
```

When touching `br2-external/configs/musicos_defconfig` or Buildroot packages, verify defconfig resolution (no forbidden packages enabled) and run `git diff --check`.

## 3. Code & i18n Rules

- **File size limit (A10)**: New C source files must stay ≤ 600 lines. Existing ratcheted files must not exceed their recorded ceiling in `scripts/arch-check.py`. Split cohesive sub-pages or helpers into new files rather than raising ceilings.
- **Bilingual UI (English default)**:
  - Default UI language is `en_US`.
  - All user-visible strings in `player/` must live in `player/shared/i18n/str_*.h` (`I18N_ENTRY` / `I18N_TOKEN`), with matching printf/placeholder specs and zero hardcoded CJK literals outside `player/shared/i18n/`.
  - All `webui/` strings must be added in lockstep to both `webui/src/i18n/en.ts` and `webui/src/i18n/zh.ts`.
- **Header contracts**: Whenever module ownership, thread safety, or state invariants change, update the contract comments at the top of the corresponding `.h` file in the same change.

## 4. Open-Source Licensing & Compliance Red Lines

Review [LICENSE.md](LICENSE.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) before adding dependencies or assets:

- **No proprietary vendor assets**: Never commit Sony/MediaTek binaries, firmware blobs, Mali libraries, calibration tables (`ovt.bin`, `tc_*.tbl`), stock fonts, or copyrighted media/artwork.
- **No FDK-AAC in public builds or CI**: `BR2_PACKAGE_MUSICOS_BLUEZ_ALSA_AAC` / `BR2_PACKAGE_FDK_AAC` must remain disabled in `br2-external/configs/musicos_defconfig` and public CI workflows (GPL-incompatible with BlueZ `libbluetooth` + patented).
- **Audio-only LGPL FFmpeg**: Keep `BR2_PACKAGE_FFMPEG_GPL=n`, `BR2_PACKAGE_FFMPEG_NONFREE` unset, encoders/muxers disabled, and decoders restricted to the audio whitelist required by `player/daemon/media/media.c`.
- **Component licenses**: Respect subtree boundaries — `player/` core/frontends are `GPL-3.0-or-later` (with [player/LICENSE-EXCEPTION.md](player/LICENSE-EXCEPTION.md)); `player/sdk/`, `player/shared/wire/`, `docs/frontend-protocol.md`, `webd/`, and `webui/` are `MIT`; kernel helpers are `GPL-2.0-only`. Never relicense upstream GPLv2 code to GPLv3.

## 5. Documentation & RFC Workflow

- **Authoritative protocol spec**: [docs/frontend-protocol.md](docs/frontend-protocol.md) is the single source of truth for IPC methods, events, errors, and SHM data planes. Any wire/RPC change must update it in the same commit (**A15**).
- **Design RFCs ([docs/rfcs/](docs/rfcs/README.md))**: Write a short RFC (`0001-...md`) *only* for non-trivial cross-process protocol/SHM changes, public MIT SDK/wire API changes, core audio/power state-machine redesigns, or build/compliance boundary changes. Do not write RFCs for routine bug fixes or single-frontend visual tweaks.
- **No stale ledgers**: Never commit session logs, personal device IPs/serials, current A/B slot state, or image hash ledgers into repository docs. Track public roadmap items and bugs in GitHub Issues.
- **Real-device claims**: Never claim on-device verification unless the build was actually deployed and verified on target hardware (`NW-ZX300A` / `NW-WM1A`).
- **Commits & AI attribution**: Do not auto-commit or push without explicit user confirmation. Do not add `Co-Authored-By:` or `Assisted-by:` AI trailers to commit messages by default. Their presence alone is not a reason to reject or block a commit. When drafting Pull Request descriptions, disclose substantive AI assistance, including its scope, the tools or workflows involved, and how the human author reviewed and verified the changes.
