# musicOS

An open-source Linux userland and native audio player OS for **Sony NW-ZX300A** (480×800) and **NW-WM1A** (480×854) Walkman players.

<p align="center">
  <picture>
    <source srcset="https://media.musicos.ntzyz.io/DSC03657/musicos-walkman-hero-16x9.webp" type="image/webp" />
    <img src="https://media.musicos.ntzyz.io/DSC03657/musicos-walkman-hero-16x9.jpg" alt="Sony NW-WM1A (left) and NW-ZX300A (right) running musicOS" />
  </picture>
</p>

> [!WARNING]
> **Active development**: musicOS is still under heavy development. Expect bugs, unfinished features, and frequent breaking changes to IPC/RPC protocols, C SDK APIs, Web/MCP endpoints, and configuration formats. Always back up your device before flashing.

- **Full Documentation & User Guide**: **https://musicos.ntzyz.io** ([简体中文](https://musicos.ntzyz.io/zh/))
  - [First Installation](https://musicos.ntzyz.io/guide/first-installation) · [Device Support Matrix](https://musicos.ntzyz.io/overview/device-support) · [Backup & Recovery](https://musicos.ntzyz.io/backup-recovery/backup) · [Architecture & Custom UI](https://musicos.ntzyz.io/musicos/architecture-ipc)
- **Control-Plane Protocol Specification (MIT)**: [docs/frontend-protocol.md](docs/frontend-protocol.md)

## Overview

musicOS keeps Sony's stock Linux kernel and hardware drivers while replacing the userland with a clean, open-source Linux audio player system:

- **Safe dual boot & A/B updates**: A built-in boot menu lets you switch between musicOS A/B slots, stock Sony Walkman OS, and USB Mass Storage without touching stock firmware partitions.
- **Native audio playback**: Gapless hi-res playback with 3.5 mm / 4.4 mm balanced output support, loudness normalization, hardware parametric EQ, and a local music library.
- **Split daemon & swappable UIs**: A headless audio daemon (`musicosd`) drives hot-swappable frontends — the default touch UI (`musicos-shell`), a Click Wheel UI (`musicos-ui-classic`), or custom UIs built on the MIT C SDK.
- **Connectivity**: USB DAC mode, bidirectional Bluetooth audio, Wi-Fi, SSH, AirPlay 2 streaming, and a built-in Web UI / MCP server.

## Repository Layout

```text
musicOS/
├── initramfs/       # p8 dual-boot initramfs builder and /boot.sh selector
├── bootui/          # EGL/fbdev boot menu and standalone UMS console
├── br2-external/    # Buildroot external tree (musicos_defconfig, overlay, packages)
├── kernel/          # Out-of-tree GPLv2 modules & patches (hci_stp, cxd3778gf_tone_apply, touch60, wifi)
├── player/          # Native C audio daemon (musicosd), AirPlay sender, MIT SDK/wire, platform layer, frontends & tests
├── webd/            # Unprivileged Rust HTTP/REST + MCP daemon (MIT)
├── webui/           # React management web client (MIT)
├── scripts/         # Buildroot, initramfs, EGL stub, slot-flashing, log collection & lint scripts
├── tools/           # Recovery scripts (backup/restore/verify) and BT/EQ helpers
├── AGENTS.md        # Engineering guardrails, verification gates & contribution invariants
└── docs/
    ├── frontend-protocol.md  # Authoritative IPC protocol v2 spec (verified by arch-check.py)
    └── rfcs/                 # Lightweight design RFCs for protocol & core architecture changes
```

## Quick Build

See the [Build & Install Guide](https://musicos.ntzyz.io/musicos/install) for full prerequisites and flashing instructions.

```sh
# 1. Build Buildroot A/B rootfs (fetches Buildroot 2026.02.3 & LVGL 9.6 on first run)
make -C tools/eq
./scripts/buildroot.sh        # NW-ZX300A (480x800) -> out/musicos/images/
./scripts/buildroot.sh wm1a   # NW-WM1A   (480x854) -> out/musicos-wm1a/images/

# 2. Build p8 initramfs (extracts stock kernel/ramdisk from your own device backup)
./scripts/fetch-device-assets.sh --p8 /path/to/backup/parts/bootimg.img
. .tmp/device-assets/env.sh
./initramfs/build.sh

# 3. Desktop simulator & architectural guardrails
make -C player host
make -C player lint
```

## AI-Assisted Development

AI plays a significant role across musicOS development — from hardware research and low-level systems work to application implementation, debugging, and code review. Many parts of the codebase are heavily AI-assisted, while project direction, architecture, design decisions, verification, and long-term maintenance remain strictly under human responsibility.

AI systems are development tools, not project maintainers, authors, or accountable contributors:

- **Commit messages**: `Co-Authored-By:` and `Assisted-by:` trailers for AI tools are neither required nor recommended (AI tools are not authors or contributors, and musicOS tracks AI disclosure at the PR level rather than in commit trailers, though their presence is not a hard blocker).
- **Pull requests**: Contributors **must** clearly disclose substantive AI assistance in the PR description, covering:
  1. **Scope**: which parts of the change were AI-assisted (e.g. research, implementation, tests, documentation, or refactoring);
  2. **Tools / workflow**: the AI tools or agent workflows involved, at an appropriate level of detail. An exhaustive list of vendors or model names is not required;
  3. **Human review & verification**: how the author reviewed, understood, and tested the changes.
  The human contributor remains solely accountable for code quality, correctness, and license compliance.

## Licensing & Disclaimers

musicOS uses component-specific licenses (GPL-3.0-or-later with Sony EGL linking exception for core player/platform code, MIT for the Frontend SDK, wire layer, protocol spec, `webd`, and `webui`, and GPL-2.0-only for kernel modules). No Sony or MediaTek proprietary binaries are distributed in this repository.

See [LICENSE.md](LICENSE.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for details. Sony, Walkman, Apple, and AirPlay are trademarks of their respective owners; this project is not affiliated with or endorsed by Sony or Apple.
