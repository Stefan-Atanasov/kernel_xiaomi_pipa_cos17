# Kernel for the ColorOS 17 port on Xiaomi Pad 6 (pipa)

Kernel for the [ColorOS 17 port](https://github.com/Stefan-Atanasov/pipa-cos17-port) on the Xiaomi Pad 6 (`pipa`,
SM8250 / SD870). Linux 4.19.325 with WALT, OPPO's ColorOS kernel features and SukiSU Nova (root, built in).

- **Current:** `walt-hi20b`, shipped with port release v12.2 (2026-12-10).
- **Branch:** `oppo` is the only maintained branch (default). Old experiments are archived as tags `archive/*`
  (`archive/own-20261024` = the WALT base without OPPO's UI First code).
- Per-commit details: `git log`. Port side of each change: `KERNEL.md` in the port repository.
- AI agents: read [AGENTS.md](AGENTS.md).

## Which release ships which kernel

| Port release | Kernel |
|---|---|
| v12.2 (2026-12-10) | `walt-hi20b` |
| v12.1 (2026-12-10) | `walt-hi20a` |
| v12 (2026-12-10) | `walt-hi19x` |
| v10.3, v10.4, v11 (2026-11-29 to 2026-12-03) | `walt-hi18` |
| v10, v10.1, v10.2 (2026-11-27) | `walt-hi17` |
| v9.3 (2026-11-21) | `walt-hi15` |
| v9.2 (2026-11-21) | `walt-hi13` |
| v9, v9.1 (2026-11-19) | `walt-hi9` |
| beta7 | `walt-r17` |
| beta5 | `walt-r6` |

## Changes by version

**Newest (v12, v12.1 and v12.2)**

- hi20b: on a 60 -> 144 Hz switch (60 -> anything but 120) Xiaomi's driver sends the PEN_CLEAR panel command; with
  the hi19t/u VRR window it landed in the front porch and the NT36532 touch IC reset (all fingers released, ~230 ms
  firmware reload: a scroll start became a tap). That path uses Xiaomi's stock wait window again; 60 -> 120 keeps the
  faster window.
- hi20a: `/proc/<pid>/reclaim` (QCOM per-process reclaim, used by OPPO Osense idle compression) stops its walk when
  `mmap_lock_is_contended()`. Before, it held the app's mmap lock for up to 962 ms while an app open waited.
- hi19y/hi19z: the input_boost hrtimer is set up at boot (`device_initcall`). Writing the input boost sysctls could
  crash the kernel before.
- hi19x: touch firmware v25 from the stock HyperOS kernel (was v18): 180 touch reports per second at 90 Hz.
- hi19w: Bluetooth calls with the tablet as hands-free unit (TERT_TDM_RX_0 port mixer SLIM_7_TX).
- hi19t/hi19u: the 60 -> 120 Hz switch no longer waits a whole frame (the switch window accepts the front porch and is
  measured on the current frame length). hi19v was reverted.

**Display and refresh rate**

- hi17: the panel's dimming-on command goes out as one DSI batch (it stalled one display commit for 25 ms after wake).
- hi10: SDE refresh boost on every refresh-rate change, also on a rise (white flash on some Tianma panels).
- hi8: after a refresh-rate drop the display keeps maximum MDP clock and bandwidth for 8 frames / 200 ms (no SDE
  underruns with O+ Connect PC Extend). Parameters `pipa_vrr_boost`, `pipa_vrr_log` in `/sys/module/msm_drm/parameters/`.
- r15: DisplayPort (USB-C monitor) prefers the highest refresh rate at the monitor's preferred resolution
  (`pipa_dp_prefer_max_rate`; off until reboot after two quick HPD drops).
- r14: DisplayPort at most 8 bpc by default (a GO27Q24 dropped the link at 10 bpc). Parameters `pipa_dp_hdcp`,
  `pipa_dp_max_bpc`, `pipa_dp_log`.

**Touch, pen and keyboard cover**

- hi18: the keyboard cover reports its touchpad in the right unit (HID unit exponent -3 -> -2; pointer and gestures
  did not move on Android 16).
- hi16: `near_mode 1`: a near pen press is the page key held for the press, as on HyperOS (Notein, StarNote).
- hi15: a far press becomes near when the pen reaches the display before the long press (near window 800 ms, long
  press 500 ms); held buttons are released on disconnect.
- hi14: a near pen press is also held as BTN_STYLUS/BTN_STYLUS2 on the virtual device (StarNotes).
- hi13: keyboard Super key alone -> KEY_F18 on `pipa_pen_buttons` (Super shortcuts stay).
- hi12: pen buttons: display path = BTN_STYLUS/2; Bluetooth keys filtered by distance; `far_mode 3` = custom short /
  double press actions (KEY_F19-F22), short press also KEY_F13/F14 (OPPO pencil click).
- hi11: keyboard cover Caps Lock LED (MCU feature 0x26, as HyperOS), off before the keypad MCU sleeps.
- hi5: NT36532 resends the touch features (Game Space Ultra touch, sliders, edge, orientation) after each resume
  firmware download.
- r18-r22: NT36532 fixes (pen/USB command lock, IRQ and pin state on resume, firmware download retry, panel power
  cycle if the firmware stays dead); nanosic keyboard cover fixes (fold request, `/proc/nanokbd`, key cache drain).
- r9: NT36532 charger mode (the driver tells the touch firmware the USB state; no touch lag while charging).
- r7: keypad input devices only while the keypad is attached (nanosic).

**ColorOS scheduler, memory and services**

- hi3: sched_assist GPU-composition scene always on (`gpu_comp_static=1`): the stock perf HAL cannot move
  SurfaceFlinger to the little cores.
- hi1: healthinfo-lite (`/proc/oplus_healthinfo/{cpu_loading,kswapd_loading}`, `/proc/fg_info/fg_uids`).
- r26: hybridswapd stays idle while the panel is off, as on stock (panel events through mi_drm).
- r24: OPPO hybridswap (memcg-aware zram, hybridswapd, eswap to a loop file on /data = ColorOS RAM expansion).
- r23: OPPO memory path from the stock OPPO Pad 1 kernel: OPLUS_ZRAM_OPT (swappiness up to 200), OPLUS_MULTI_KSWAPD,
  KSWAPD_UNBIND_MAX_CPU.
- r16: `/proc/shell-temp` for ColorOS horae (highest written value; Xiaomi/Qualcomm thermal handling unchanged).
- r13: qos_sched hardening and a no-op `cpu.schedtune.boost` cgroup file (the ColorOS group setup writes it).
- r12: OPPO qos_sched (`/proc/oplus_qos_sched`) for the ColorOS QoS scheduler.
- r11: ColorOS 16+ IM_FLAG table and the IM_FLAG_CLEAR form (64+N clears N).
- r10: `/proc/oplus_binder/ux_flag` accepts the ColorOS 16+ binder UX ioctl as a no-op (no SchedAssist log spam).
- r7: no NV MAC wait for Wi-Fi (cnss2); `ovnet` virtual netdev for OPPO interconnect network sharing.

**Root**

- hi9: SukiSU Nova built in (`4bec532d`, kernel version 30691, manager `com.sukisu.nova` 3.0.0) with 4.19 fixes;
  susfs v2.3.0.
- r17: SukiSU-Ultra `1cfa5734` (v4.3.0-r1 level). r8: SukiSU-Ultra `85d3b048` (v4.3.0 level) with 4.19 compat,
  susfs priority-uid-filter backport. r8kpm: r8 + KPM (KernelPatch 0.14.0, see Build).

## What it is made of

| Part | Source |
|---|---|
| Core kernel (WALT, BPF backports, f2fs, mm, net, binder, drm core) | LineageOS `android_kernel_xiaomi_sm8250`, branch `lineage-24.0` |
| pipa device drivers (charger, fuel gauge, pen charger, amps, haptics, camera, dts) | liyafe1997 `kernel_xiaomi_sm8250_mod` (`android15-lineage22-mod`); his original README: `README.liyafe.md` |
| Display (`techpack/display`) + touch | E404R kernel (kvsnr113) |
| Root | SukiSU Nova (`4bec532d`, manager `com.sukisu.nova` 3.0.0; manual 4.19 hooks, no kprobes) + susfs 2.3.0 (+ priority uid filter backport); KPM (KernelPatch 0.14.0) optional |
| ColorOS "UI First" (sched_assist, frame boost, `/proc/oplus_scheduler`, `/proc/sys/fbg`) | OPPO's open-source sm8250 kernel + modules (`oppo/sm8250_u_14.0.0_oslo`), ColorOS 17 `ux_task` interface ported from sm8450 |
| ColorOS "Hans" app freezer channel (netlink 29; binder, binder_alloc, signal and network reports; `CONFIG_OPLUS_HANS`) | the same OPPO sm8250 kernel (OPD2101). The `hans` daemon is exempt from the 5.10 uname spoof, so it picks this legacy channel |

Changes of our own, outside the version list (see `git log`): WALT frequency/colocation wired to uclamp; SurfaceFlinger GPU contexts on the top
kgsl ringbuffer; SurfaceFlinger + RenderEngine kept off the little cores in a sched_assist scene (`is_sf()`);
`kernel.ux_prefer_big` (heavy UX UI threads on the big cluster without OPPO's vendor daemon), `kernel.frame_rate`
default 120; pstore, boot watchdog (`CONFIG_PIPA_BOOTDBG`), uname spoof for the A17 BPF loaders, config fragment
`arch/arm64/configs/vendor/xiaomi/pipa-cos17.config` (+ `pipa-oplus.config`).

## Needs

The ColorOS 17 port, v9 or newer (SELinux labels for the UI First nodes, SurfaceFlinger scene at boot). Root manager:
SukiSU Nova 3.0.0 (`com.sukisu.nova`, included in the ROM). Older ROMs boot, but ColorOS gets EACCES on the UI
First nodes.

## Build

    ./build-pipa-cos17.sh                     # CLANG=/path/to/clang-r547379 (AOSP clang 20); DBG=1 = boot watchdog
    ./pack-boot.sh out/arch/arm64/boot/Image <a pipa boot.img> boot-new.img   # needs magiskboot in PATH

Take the boot.img of the current port release as the base: its ramdisk has the first-stage `snapuserd` that the
first start after an OTA (Virtual A/B) needs. Without it the tablet falls back to the old slot.

Config = `kona-perf_defconfig` + `xiaomi/sm8250-common.config` + `xiaomi/pipa.config` + `xiaomi/pipa-cos17.config`
(+ `xiaomi/pipa-oplus.config` on branch `oppo`), merged by `merge_config.sh` in the script; KernelSU/susfs options
are switched on there. Never repack with `magiskboot repack` alone: it rewrites the header's os_version/patch level
and the bootloader then refuses the kernel without any log (black screen); `pack-boot.sh` restores those 4 bytes.

Test without writing anything: `fastboot boot` a trimmed image (`TRIM=1 ./pack-boot.sh ...`; the full 196 MB image
hangs `fastboot boot`). Flash: `fastboot flash boot_b boot-new.img`.

KPM (walt-r8kpm): patch the built Image with KernelPatch before you pack it:

    kptools-linux -p -i out/arch/arm64/boot/Image -k kpimg -s <your superkey> -o Image-kpm
    kptools-linux -l -i Image-kpm             # must show patched=true

Then gzip the Image, so that the trimmed test image stays below the ~92 MB `fastboot boot` limit (a bigger image hangs
the bootloader; `fastboot reboot` recovers). Known problem: a live `ksud sepolicy patch` on r8kpm hung the big cores
(watchdog reset). Put SELinux rule changes into the ROM instead.
