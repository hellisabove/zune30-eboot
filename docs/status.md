# Zune 30 project status, blockers and decisions

This is the short, current picture. The detailed evidence lives in the
subject documents linked from the [README](../README.md).

---

## 1. Verified facts

| Fact | Evidence |
| :--- | :--- |
| The Zune 30 boots externally from NOR on CS0. | EBoot starts with `0xEA0007FE` (`b +0x2000`) and has an `ECEC` ROM header at `0x40`; no IVT/CSF. |
| HAB is not authenticating EBoot on this path. | External-boot layout; NXP white paper lists external boot as non-secure; HAB is not supported on i.MX31. Pre-EBoot ROM behaviour remains **unknown**. |
| NOR bricks are not caused by HAB. | HAB cannot authenticate an image with no IVT/CSF. Bricks match damaged EBoot/`BOOT_CFG`/boot path. |
| `BOOT_CFG` is at NOR `0x40000`. | 352 bytes, PA `0xA0040000`, unauthenticated; selects boot source/debug UART/KITL. |
| Retail 3.30 ignores `checkSignature`. | `MinCryptInit` always TRUE; only branch patches bypass the check. |
| Branch patch can set SCC alarm. | `g_iSelectedRoot != 3`; `PMCPlatformLaunch` may write `SCC+0x1004`. |
| Microsoft MinCrypt is the signature gate. | `FUN_88064584`; RSA-1024/SHA-1 certificate extension. |
| Two branches bypass MinCrypt. | File `0x249DC` and `0x25264`: `bne +1` -> `b +1`. May still set SCC alarm because `g_iSelectedRoot != 3`. |
| The NOR EBoot is flat, not B000FF. | NOR offset 0 is executable ARM code; B000FF is the stock updater container. |
| The exact OEMAddressTable is known. | Extracted from `nk.exe`; see [Tier 0](platform-tier0.md). |
| The Tier-0 CCM/ESDCTL/GPIO/IOMUXC/AVIC values are known. | Extracted from `nk.exe` startup and cross-checked against EBoot. |
| The OS is Windows CE 5.0-class. | `coredll.dll` carries `SetKMode`/`VirtualCopy`; CE 5.0 process layout. |
| The Zune UI is Pyxis 3.3 (`gemstone.exe`). | `default.fdf` ZAM default app, `.gem` resources, PDB paths. |
| `\Hard Disk2` is the main writable volume. | ROM registry. |

## 2. Implemented but not hardware-verified

| Item | State |
| :--- | :--- |
| CFI NOR driver | Compiles for ARM and host; host tests pass; not run on the Zune. |
| Windows CE helper | Dumps EBoot, IIM and platform registers; optional flash path; not run on hardware. |
| `zuneslayer` native launch | Upstream template never called `CreateProcess`; this checkout adds a best-effort `LaunchPayload()`. |
| XNA content project | `Content.contentproj` is gitignored upstream; `prepare_zuneslayer_nativeapp.py` recreates it. |
| Rockbox Tier-0 target | Platform files compile against stubs; not wired into a full Rockbox tree. |
| Live NOR parity check | Host-side scripts exist; the live dump has not been taken. |
| Source-level reconstruction | External [zune-eboot.pages.dev](https://zune-eboot.pages.dev/) covers nine EBOOT builds, including pyxis 2.3 / 3.30; corroborates the boot path and patch strategy. |
| WiFi exfiltration | Optional helper mode + `src/tools/wifi_receive.py`; uses the Zune Wi-Fi module and `ws2.dll`; not hardware-verified. |
| Linux deployment | `zune-deploy` supports `Keel`/ZuneSD; `src/tools/make_zune_deploy_kit.py` builds the Deploy Kit. Not hardware-verified. |
| Linux-only build | `src/tools/build_zune30_linux.sh`: csc against ZuneSD runtime + CeGCC Docker image for nativeapp. Not hardware-verified. |

## 3. Open issues / blockers

1. **Device launch path.** The Zune 30 `zuneslayer` template does not launch
   `nativeapp.exe` in upstream form. The added `CreateProcess()` path is
   unverified. The XNA debugger Trace output is the first check.
2. **File retrieval.** The Zune 30 exposes media through MTP, not a normal
   filesystem. It is not yet known whether the app/content directory or
   `\Hard Disk2` can be browsed from the host. Options: optional WiFi
   exfiltration (`src/tools/wifi_receive.py`), MTP browser, UART1, a
   second-stage transfer app, or a direct-memory read after the dump.
3. **JTAG.** The i.MX31 SJC mode is fuse-controlled. Neither the physical
   pads nor the fuse state have been confirmed. Treat JTAG as unavailable
   until proven otherwise.
4. **Live EBoot provenance.** The current patch offsets were derived from an
   update-package image. A live dump must match before those offsets are
   trusted.
5. **Recovery.** A direct TSOP-48 programmer/clip is the only reliable
   recovery from a bad EBoot write. A backup file on the device is not a
   recovery method by itself.
6. **Flash safety.** A reset during erase leaves a partially erased
   bootloader. The watchdog state and battery/power stability must be
   checked before a write.
7. **On-device patching.** The helper currently reads a pre-patched flat
   file. If getting that file onto the device is impractical, an on-device
   patch mode can be added.

## 4. Next actions, in order

1. Add a read-only SCC dump (`0x53FAC000 + 0x1000/0x1004`) to the helper and
   see whether the alarm is set on this unit.
2. If needed, locate and test a third EBoot patch that skips the
   `SMN_COMMAND` alarm write in `PMCPlatformLaunch`.
3. Build the Windows helper and deploy the XNA exploiter.
4. Run read-only: confirm `CreateProcess` success, `SetKMode`/`VirtualCopy`,
   NOR mapping, IIM mapping and CFI geometry.
5. Retrieve `eboot-dump.bin`, `iim-dump.bin` and the `regs-*.bin` files.
6. Compare the live EBoot with `firmware/EBoot-flat.bin`. If different, stop
   and re-analyze the live dump.
7. Confirm the recovery path (direct programmer/clip, or JTAG if verified).
8. Only then enable the flat-image flash path.
9. Start the Rockbox port from the Tier-0 target and work through the driver
   plan.

## 5. Decision log

| Decision | Reason |
| :--- | :--- |
| USB target is **UMS**, not MTP. | The host must see a normal disk for drag-and-drop; MTP is out of scope. |
| The NOR payload is the **flat** image. | The CPU executes NOR at reset; B000FF is only the updater container. |
| The helper **logs before any dialog**. | MessageBox is not reliable on the Pyxis shell and can block. |
| `USE_MESSAGEBOX` defaults to `0`. | The file log and XNA Trace are the real evidence. |
| First run is **read-only**. | No recovery method is confirmed yet. |
| JTAG is **unverified**. | SJC fuses may disable or secure it; direct programming is reliable. |
| The flash path refuses a payload that differs from live EBoot outside the two patch sites. | Prevents writing a different firmware build. |
| `IS_ZUNE_80` must be `false` for this target. | The stock template may default to Zune 80 offsets. |
| WiFi exfiltration is opt-in. | It depends on the Zune being associated and the network stack allowing a socket; keep file logging as the fallback. |
| OpenZDK is not required for the Zune 30 helper. | The helper only uses coredll/corelibc. |

## 6. Risk register

| Risk | Mitigation |
| :--- | :--- |
| Bricking EBoot | Full dump, live-match guard, direct programmer, stable power. |
| Wrong-build patch | Compare live dump first; helper refuses mismatches. |
| Hidden MessageBox hang | Keep `USE_MESSAGEBOX=0`; reset is safe in read-only mode. |
| `CreateProcess` failure | Watch XNA Trace; if it fails, move the dump into the C# exploit. |
| File retrieval failure | UART1 or a second-stage transfer app; do not flash until the dump is off the device. |
| Watchdog reset during erase | Service or disable WDOG before a long erase; verify power. |
| SCC software alarm | TEST builds can skip the check via `checkSignature=0`; this sets `SCC+0x1004` ("Set Software Alarm"). Effect unknown; reset at reboot. Do not rely on it. |
| HALT formats HDD | A failed load/verify on a hard-disk boot can format the system partition and restart. Test with a spare drive or verified images. |
| Branch patch sets SCC alarm | Assume it may. Patch `PMCPlatformLaunch` alarm write only after locating it; test on a sacrificial unit. |
| Missing JTAG | Use a TSOP-48 programmer/clip. |
