# Zune 30 documentation

Canonical documentation for the Zune 30 ("Keel") reverse engineering and
Rockbox port.

> **Status:** research/prototype. No patched EBoot flashed on hardware here.
> Live NOR dump still pending.
>
> **Safety:** read-only first. Keep a full NOR dump. Direct TSOP-48
> programmer/clip is the reliable recovery. JTAG unverified.

## 1. Start here

| Need | Read |
| :--- | :--- |
| Current state, blockers, decisions | [Status](status.md) |
| Board, boot chain, memory map | [Hardware](hardware.md) |
| HAB/MinCrypt, patches, flashing | [Boot security](boot-security.md) |
| NOR map, `BOOT_CFG`, containers | [NOR layout](nor-layout.md) |
| Clocks/SDRAM/GPIO/IOMUXC | [Tier 0](platform-tier0.md) |
| `nk.bin`, shell, logging | [NK/OS](nk-os.md) |
| Rockbox driver priorities | [Driver plan](rockbox-driver-plan.md) |
| Build, deploy, first run | [Device testing](device-testing.md) |
| Linux-only build/deploy | [Linux build](linux-build.md) |
| Scripts | [Tooling](tooling.md) |
| External references | [References](external-references.md) |
| Source tree layout | [src/README.md](../src/README.md) |
| Vendored projects | [vendor/README.md](../vendor/README.md) |

Code-adjacent docs:

- [NOR driver README](../src/drivers/nor_flash/README.md)
- [Rockbox Tier-0 target README](../src/platform/zune30/rockbox/firmware/target/arm/imx31/zune30/README.md)
- [Agent instructions](../AGENTS.md)

## 2. Reading paths

### Understand boot security

1. [Hardware](hardware.md) — board and boot chain.
2. [Boot security](boot-security.md) — HAB, MinCrypt, patch sites, SCC.
3. [NOR layout](nor-layout.md) — `BOOT_CFG`, regions, update/HALT.

### Test on device

1. [Device testing](device-testing.md) — build/deploy/read-only.
2. [Boot security](boot-security.md) — live dump and flash rules.
3. [NOR layout](nor-layout.md) — do not corrupt `BOOT_CFG`.

### Port Rockbox

1. [Tier 0](platform-tier0.md)
2. [Rockbox target README](../src/platform/zune30/rockbox/firmware/target/arm/imx31/zune30/README.md)
3. [Driver plan](rockbox-driver-plan.md)

## 3. Key facts

- Boots externally from NOR CS0 at `0xA0000000`.
- EBoot flat 256 KiB, linked `0x88040000`, first word `0xEA0007FE`.
- No EBoot self-verification.
- MinCrypt checks NK/recovery/update images.
- Retail 3.30: `BOOT_CFG.checkSignature` is dead. Patch branches instead.
- TEST builds can bypass via config but raise SCC software alarm.
- `BOOT_CFG` at `0x40000` is unauthenticated.
- `HALT` on HDD boot formats the system partition.
- `B000FF` is the update container, not NOR content.
- Rockbox USB target is UMS, not MTP.
- JTAG is not guaranteed; direct programmer/clip is reliable.

## 4. Canonical source

- Source-level reconstruction: <https://zune-eboot.pages.dev/> (9 builds,
  including pyxis 2.3 / 3.30).
- Ghidra/REA addresses and patch bytes remain in
  [Boot security](boot-security.md).
- Live NOR dump is the final authority for device-specific offsets.

## 5. Documentation rules

- One canonical table per topic; link instead of copying.
- Mark provenance: live dump, update package, static analysis.
- Preserve VA and PA for MMIO and code.
- Update [Status](status.md) when a blocker or decision changes.
