# Zune 30 ("Keel") Reverse Engineering & Rockbox Port

Reverse engineering notes, firmware tools, a CFI NOR driver, and a Tier-0
Rockbox target for the Microsoft Zune 30 (Freescale i.MX31 / ARM1136,
Windows CE 5.0-class OS).

> **Status:** research and prototype. No patched bootloader has been flashed
> on hardware in this repository, and the device-side helper has not been
> run on a Zune 30 here. Treat every write path as experimental.
>
> **Safety first:** run the helper read-only, keep a full 2 MiB NOR dump, and
> have a direct TSOP-48 NOR programmer/clip available before changing EBoot.
> JTAG is **not** guaranteed on a retail unit.

---

## 1. What this repository contains

| Area | What is here |
| :--- | :--- |
| Boot security | HAB ruled out for the external-NOR boot path; the Microsoft MinCrypt verifier and its two patch sites are documented. |
| NOR flash | A freestanding CFI driver (`src/drivers/nor_flash/`) reconstructed from EBoot, with a Windows CE helper app. |
| Platform | Exact `nk.exe` OEMAddressTable, CCM values, 195 IOMUXC writes, GPIO defaults, ESDCTL and AVIC setup. |
| Rockbox | A drop-in Tier-0 target skeleton in `src/platform/zune30/rockbox/`. |
| Device path | A prepared `zuneslayer` Zune 30 native helper for read-only dumps and, later, direct NOR flashing. |
| Tooling | Python unpack/patch/verify scripts for Windows CE images. |

---

## 2. Current status

| Item | State | Details |
| :--- | :--- | :--- |
| HAB on EBoot | **Ruled out** for EBoot | EBoot has no IVT/CSF; pre-EBoot ROM behaviour remains unknown. See [boot security](docs/boot-security.md). |
| MinCrypt verifier | **Reversed** | `FUN_88064584`; patch sites at file `0x249DC` and `0x25264`. |
| NOR driver | **Implemented, not HW-tested** | ARM and host builds; host-side logic tests only. See [driver README](src/drivers/nor_flash/README.md). |
| Tier-0 platform | **Extracted** | Exact map, clocks, IOMUXC, GPIO, ESDCTL and AVIC. See [Tier 0](docs/platform-tier0.md). |
| Rockbox target | **Tier 0 only** | Compiles against stubs; not yet wired into a full Rockbox tree. |
| Device helper | **Prepared, unverified** | Read-only by default; optional WiFi exfiltration; the XNA-to-native launch path is best-effort. See [device testing](docs/device-testing.md). |
| Recovery | **JTAG unverified** | A direct NOR programmer/clip is the reliable recovery path. |
| Live NOR dump | **Not yet taken** | The live dump is the remaining proof for build-specific patch offsets. |

See [docs/status.md](docs/status.md) for the fuller status, blockers and
next actions.

---

## 3. Safety rules

1. **Do not flash on the first run.** Dump EBoot, IIM and the platform
   registers first. The helper defaults to `DUMP_ONLY=1`, `ALLOW_FLASH=0`.
2. **Keep a full 2 MiB NOR dump and its SHA-256.** A dump is not a recovery
   method by itself; you also need a way to write it back.
3. **Do not rely on JTAG.** The i.MX31 SJC mode is fuse-controlled
   (`JTAG enabled`, `Secure JTAG`, `No Debug`, or `SJC_DISABLE`). Verify the
   IIM bits and the physical pads before counting on it.
4. **Do not write a B000FF container at NOR offset 0.** The NOR EBoot is a
   raw XIP image; B000FF is only the stock updater container.
5. **The helper must run from SDRAM.** Never erase or program the sector you
   are executing from.
6. **No MTP.** The Rockbox target is USB mass storage (UMS), so Linux sees a
   normal disk. MTP is explicitly out of scope.

---

## 4. Documentation map

| Document | Read it for |
| :--- | :--- |
| [docs/](docs/README.md) | Documentation index and reading paths. |
| [src/README.md](src/README.md) | Source tree layout. |
| [vendor/README.md](vendor/README.md) | Vendored zuneslayer notes. |
| [docs/status.md](docs/status.md) | Verified facts, implementation state, blockers, decisions, risks. |
| [docs/hardware.md](docs/hardware.md) | Board, boot chain, memory map, function catalog, PMIC. |
| [docs/boot-security.md](docs/boot-security.md) | HAB/MinCrypt, patch bytes, SCC alarm, flashing, recovery. |
| [docs/nor-layout.md](docs/nor-layout.md) | NOR map, `BOOT_CFG`, flat vs B000FF, update/HALT. |
| [docs/platform-tier0.md](docs/platform-tier0.md) | OEMAddressTable, CCM, ESDCTL, GPIO, IOMUXC, AVIC. |
| [docs/nk-os.md](docs/nk-os.md) | `nk.bin`, CE version, Pyxis shell, logging APIs. |
| [docs/rockbox-driver-plan.md](docs/rockbox-driver-plan.md) | Driver inventory and Tier 0/1/2/3 porting order. |
| [docs/device-testing.md](docs/device-testing.md) | Build, deploy, read-only tests, flash run. |
| [docs/linux-build.md](docs/linux-build.md) | Linux-only build with CeGCC + csc + zune-deploy. |
| [docs/tooling.md](docs/tooling.md) | Script reference. |
| [docs/external-references.md](docs/external-references.md) | Source-level report, zune-deploy, OpenZDK, NXP docs. |
| [src/drivers/nor_flash/README.md](src/drivers/nor_flash/README.md) | CFI driver API, evidence, safety. |
| [src/platform/zune30/rockbox/.../README.md](src/platform/zune30/rockbox/firmware/target/arm/imx31/zune30/README.md) | Tier-0 Rockbox target. |
| [AGENTS.md](AGENTS.md) | Reverse-engineering conventions for agents. |

---

## 5. Quick paths

### "I want to understand the boot security"

Read [docs/boot-security.md](docs/boot-security.md), then the boot-chain
section of [docs/hardware.md](docs/hardware.md).

### "I want to test on the device"

Follow [docs/device-testing.md](docs/device-testing.md).
The first run is read-only. Do not enable flashing until the live EBoot dump
matches and a recovery path is available. If MTP/file retrieval is a problem,
the helper can optionally send the dumps to a host over WiFi
(`src/tools/wifi_receive.py`). Deployment can also be done from Linux with
`zune-deploy`; see [docs/linux-build.md](docs/linux-build.md).

### "I want to port Rockbox"

Start with [docs/platform-tier0.md](docs/platform-tier0.md) and the drop-in
target README, then use [docs/rockbox-driver-plan.md](docs/rockbox-driver-plan.md)
to choose the next driver.

---

## 6. Key facts

### Address model for EBoot

`EBoot-flat.bin` is linked at **VA `0x88040000`**:

```text
file offset = VA - 0x88040000
VA          = file offset + 0x88040000
PA (SDRAM)  = file offset + 0x80040000
PA (XIP)    = file offset + 0xA0000000
```

The NOR image starts with `FE 07 00 EA` (`0xEA0007FE`, `b +0x2000`) and has
the `ECEC` ROM header at `0x40`. It is **not** a B000FF file.

### NOR vs update container

| Thing | Format | Where |
| :--- | :--- | :--- |
| Bootloader in NOR | raw 256 KiB XIP image | `0xA0000000`, offset 0 |
| Stock update file | Windows CE `B000FF\n` container | updater input, not NOR |
| Kernel image | `B000FF` in `nk.bin` | flashed into the NK region |

The direct helper flashes the flat image. `src/tools/flat2bin.py` is only for
building a stock-updater file.

### Patch bytes

```text
0x249DC: 01 00 00 1A  ->  01 00 00 EA   boot-path MinCrypt check
0x25264: 01 00 00 1A  ->  01 00 00 EA   update-path MinCrypt check
```

Verify a live image first. If it differs from `firmware/EBoot-flat.bin`, use
`src/tools/find_patch_sites.py` on the live dump.

---

## 7. Repository layout

```text
.
├── README.md
├── AGENTS.md
├── docs/                       documentation index + subject docs
├── firmware/                   EBoot-flat.bin, nk.bin (inputs)
├── src/
│   ├── drivers/nor_flash/      CFI driver + README + LICENSE
│   ├── helper/                 CE helper: main.cpp, wifi_exfil, cegcc_entry
│   ├── platform/zune30/        CSV tables + Rockbox Tier-0 target
│   └── tools/                  Python + shell build/analysis tools
├── vendor/zuneslayer/          Zune 30 XNA exploit + nativeapp project
├── assets/                     board photos / reference images
└── build/                      generated outputs (gitignored)
```

---

## 8. Provenance and limits

- The external source-level reconstruction at <https://zune-eboot.pages.dev/>
  independently covers the same boot path and adds exact source lines.
- The static analysis was done with REA/Ghidra against
  `firmware/EBoot-flat.bin` (SHA-256
  `dc92d013187e5e4108b7a1a10fa579069e8709f454fdba15bfab4c1297eecac8`).
- `EBoot-flat.bin` is reported to be an update-package/CAB payload, not a
  live NOR dump. The live dump is the ground truth for patch offsets.
- The NOR driver and Windows CE helper have not been run on a Zune 30 here.
- No code from the target was executed during the static analysis.
- The Zune 30 is a closed retail device. Modifying it can brick it.

---

## 9. License

Documentation and custom code are released under the
[MIT License](src/drivers/nor_flash/LICENSE). This is an independent research
project, not affiliated with Microsoft or Freescale/NXP.
