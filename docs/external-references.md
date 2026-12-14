# External references

## 1. Source-level EBOOT reconstruction

<https://zune-eboot.pages.dev/>

- Nine EBOOT builds: pyxis 1.0 TEST, 1.0, 1.1, 1.2, 2.1 TEST, 2.3;
  xray 2.1, 2.5, 3.1.
- Zune 30 target: pyxis 2.3 / build 435 / Oct 5 2007 / firmware 3.30.
- Source tree compiles byte-for-byte outside signature blocks, build-date
  texts and README fields.
- Treat as primary source-level reference.
- Key corrections found:
  - `BOOT_CFG` at NOR `0x40000`
  - `HALT` formats the HDD system partition on failure
  - `checkSignature` config flag dead on retail
  - TEST builds allow bypass but set SCC software alarm
  - signature blocks at `0x1000` and `0x3F000`
  - `OEMIsFlashImageSupported` exact guard

## 2. Deployment

<https://github.com/magicisinthehole/zune-deploy>

- Linux XNA deployment over USB-MTPZ.
- Supports `Keel` / Zune 30.
- Ships `ZuneSD` runtime.
- Deploy Kit folder format, not `.ccgame` yet.
- `.mtpz-data` in `docs/`.

## 3. OpenZDK / EDT

<https://github.com/ZuneRedux/openZDK-quick-start-kit>

- `zune_sd/edt.exe` unlocks the pre-HD Zune XNA runtime.
- Needed if the XNA app throws `SecurityException` at `Run()`.
- XNA 4.0 disables EDT; use XNA 3.1.

## 4. Rockbox

- Rockbox `firmware/target/arm/imx31/` — Gigabeat S baseline.
- Rockbox `firmware/export/imx31l.h` — i.MX31 register definitions.

## 5. NXP documents

- i.MX31 Reference Manual, Rev. 2.4.
- i.MX31 Security White Paper — external boot is a non-secure state.
- AN4581 / AN4547 — HAB secure boot not supported on i.MX27/i.MX31.
- MC13783 User’s Guide.
- ARM1136JF-S TRM.

## 6. Community reports

- Reddit / Zune community NOR experiments:
  - modified NK/recovery fails MinCrypt
  - config bypass only on TEST builds
  - SCC software alarm when bypassed
  - multiple bricks from NOR writes
- Treat as anecdotal; source-level report is authoritative.
