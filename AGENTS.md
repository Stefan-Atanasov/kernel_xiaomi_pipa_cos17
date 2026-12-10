# AGENTS.md

This file gives instructions to AI coding agents (Claude Code, Codex, Cursor and others) that work in this kernel
repository. Human readers: start at [README.md](README.md). Style: short sentences, active voice (ASD-STE100).

## What this repository is

The kernel (Linux 4.19.325, WALT) of the ColorOS 17 port for the Xiaomi Pad 6 (`pipa`, SM8250 / SD870). The ROM, its
build scripts and the port docs are in https://github.com/Stefan-Atanasov/pipa-cos17-port (see its `KERNEL.md`,
`SM8250-FINDINGS.md`, `GOTCHAS.md` and the `skills/pipa-kernel/SKILL.md` procedure).

- Branch `oppo` is the only maintained branch (default). Archived experiments are tags `archive/*`.
- Sources: LineageOS `lineage-24.0` core, liyafe1997 pipa drivers, E404R display/touch, OPPO sm8250 UI First / Hans /
  hybridswap code, SukiSU Nova (built in) + susfs. Table: README "What it is made of".
- Config: `kona-perf_defconfig` + `xiaomi/sm8250-common.config` + `xiaomi/pipa.config` + `xiaomi/pipa-cos17.config`
  + `xiaomi/pipa-oplus.config`, merged by `build-pipa-cos17.sh`.

## Rules for agents

- **The tablet is a real device that a person uses.** Test-boot first (`fastboot boot` of a trimmed image writes
  nothing; a reboot returns to the old kernel). Ask before you flash. Say what you flash and how to roll back
  (the previous boot image).
- **Never repack with `magiskboot repack` alone.** It rewrites the header's os_version / patch level and the
  bootloader refuses the kernel with a black screen and no log. Use `pack-boot.sh` (it restores those bytes).
- **A boot image for a flash or an OTA needs the first-stage `snapuserd`** in its ramdisk. Take the boot.img of the
  current port release as the base. A test boot does not show a missing snapuserd; the first start after an OTA
  does (fallback to the old slot).
- `fastboot boot` hangs with images above about 92 MB: use `TRIM=1 ./pack-boot.sh ...` and a gzip Image.
- Code under `CONFIG_DRM_MSM` does not run on pipa (unset; `msm_drm_register_client` is a stub). Use `mi_drm`
  (`drm_notifier_mi.h`).
- Host OpenSSL 4 breaks the build (`extract-cert`: no ENGINE API). Install the openssl-3 compat package.
- Fixes follow stock OPPO / Xiaomi kernel behaviour where one exists. Measure before and after (perfetto traces,
  `dmesg`, app start times). Do not add polling loops.
- Never commit secrets (KPM superkey, signing keys).

## How to make a change

1. One commit per change. Message: `<subsystem>: <what changes> (<kernel version>, BUGS <n>)`, for example
   `proc/reclaim: stop the walk when the mm lock is contended (hi20a)`. The body says the cause and the measurement.
2. Version names: `walt-hiNN` plus a letter for each build (hi19x, hi20a). Test builds keep `-test` out of the
   shipped name.
3. Build: `CLANG=/path/to/clang-r547379 ./build-pipa-cos17.sh` (AOSP clang 20). Pack: `./pack-boot.sh
   out/arch/arm64/boot/Image <release boot.img> boot-new.img`.
4. Test-boot the trimmed image, check `uname -v`, `dmesg`, touch, display, Wi-Fi, Bluetooth, then the change itself.
5. When a version ships with a port release, add it to the README ("Which release ships which kernel" and "Changes
   by version") and to the port repo's `KERNEL.md`.
