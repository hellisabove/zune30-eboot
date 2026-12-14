# Zune 30 Rockbox driver plan

This is the driver inventory and porting order for the Zune 30 ("Keel",
i.MX31), based on the extracted `nk.bin` modules, the ROM registry
(`default.fdf`), EBoot, and the existing Rockbox `imx31` / Gigabeat S code.

> **Status:** the Tier-0 platform is extracted; the Tier-1 drivers are mostly
> not yet reversed. This is a plan, not a claim that the drivers work.
>
> **Read with:** [Tier 0](platform-tier0.md) for exact platform data,
> [hardware](hardware.md) for board context, and
> [NK contents](nk-os.md) for the OS.

## 1. Status legend

| State | Meaning |
| :--- | :--- |
| **Extracted** | Register values/sequence recovered and documented. |
| **Partial** | Some registers, registry data or EBoot evidence exists; full init is missing. |
| **Not reversed** | Only the module/registry name is known. |
| **Optional** | Not needed for a basic Rockbox port. |

## 2. Official built-in driver inventory

`default.fdf` (`HKLM\Drivers\BuiltIn`) maps the Zune 30 hardware to these
modules:

| Registry key | DLL | Role |
| :--- | :--- | :--- |
| `OWIRE` | `owire.dll` | DS2740 1-wire battery gauge |
| `PXA` | `Accessory_DRV.dll` | Accessory/charger detect |
| `TNR` | `FMTuner.dll` | FM tuner / RDS |
| `MISC` | `misc_pdk.dll` | Misc platform (MSC) |
| `DVFC` | `dvfc_atlas.dll` | DVFS / regulator voltage |
| `pmc_atapi_mx31` | `pmc_atapi_mx31.dll` | ATA/HDD |
| `Battery` | `battdrvr_atlas.dll` | Battery/charger |
| `HCD_HSOTG` | `hcd_hsotg.dll` | USB host (OTG) |
| `UFN` | `usbfn.dll` | USB function/device |
| `XVC` | `imx_xvc.dll` | External video codec / TV-out |
| `Audio` | `wavedev_wm8978.dll` | WM8978 audio codec |
| `Keypad` | `pyxis_keybd.dll` | Keypad / Zune Pad |
| `I2C1`, `I2C2` | `i2c.dll` | I2C buses |
| `PF`, `PP` | `pf.dll`, `pp.dll` | Pyxis platform/framework |
| `IPU_BASE` | `ipu_base.dll` | IPU base |
| `PMI` | `pmicPdk_atlas.dll` | MC13783 PDK (`PMI_*`) |
| `CSPDDK` | `cspddk.dll` | CSPI driver |
| `SDHC_ARM11_1` | `sdhc.dll` | SDHC/SDIO |
| `COM1` | `zserial.dll` | Serial/COM1 |
| `ErrorReporting` | `DwXfer.dll` | Crash dump transfer |
| `Drivers\Display\DDIPU_SDC` | `ddraw_ipu_sdc.dll` | IPU SDC display/backlight |
| `Drivers\KeyVault` | `keyvault.dll` | DRM keys (not needed) |
| `Drivers\SDCARD\...` | `ks7010sd.dll` | Wi-Fi SDIO client |
| `Drivers\USB\FunctionDrivers` | `MtpClientDrvUsb.dll` | MTP over USB |
| `SDBusDriver` | `sdbus.dll` | Secure Digital bus |
| `AFD`, `ZeroConfig`, `NDISUIO`, `PPP`, `NDIS` | network stack | Not needed for basic Rockbox |

`pmicSdk_atlas.dll` is the higher-level PMIC SDK used by the display,
battery, audio and DVFS drivers. It is not a separate `BuiltIn` entry but it
is on the critical path.

## 3. Priority matrix

### Tier 0 — platform foundation (extracted)

These are not separate DLLs; they are in `nk.exe`/the OAL and EBoot. The
exact tables are in [platform-tier0.md](platform-tier0.md).

| Area | Reverse from | Status |
| :--- | :--- | :--- |
| Clocks/PLLs | EBoot `eboot_StartUp`, `nk.exe` OAL | Extracted raw CCM values; frequency decode open. |
| SDRAM | EBoot startup, `nk.exe` | Extracted ESDCTL sequence. |
| MMU/caches | EBoot startup, OAL | OEMAddressTable exact; L1/L2 details open. |
| Interrupts | OAL / `nk.exe` | AVIC init extracted. |
| Timers | OAL, `nk.exe` | Not in startup literals; reuse Gigabeat S, verify. |
| SDMA | OAL, `wavedev`, `pmc_atapi` | Not in startup literals; reuse Gigabeat S. |
| GPIO/IOMUX | EBoot startup, all drivers | Full 195-write IOMUXC table and GPIO defaults extracted. |
| Watchdog | OAL, `pmc_pm`/`misc_pdk` | Enable/disable policy open. |

### Tier 1 — boot into a usable Rockbox

| Rockbox subsystem | Official module(s) | EBoot evidence | Status / what to reverse |
| :--- | :--- | :--- | :--- |
| HDD / ATA | `pmc_atapi_mx31.dll` | `ata_hdd_init`, `ata_set_timings` | **Partial.** Registry gives IRQ 15, IoBase `0x43F8C0A0`/`0x43F8C0C0`, `RegisterStride=4`, `Legacy=1`, `DMAAlignment=8`, `SoftResetTimeout=0x30`, PIO/UDMA timings. Need power sequence (GPIO3_5, GPIO2_16), identify, PMIC rails. |
| LCD / IPU | `ipu_base.dll`, `ddraw_ipu_sdc.dll` | `ipu_lcd_init` | **Partial.** 240x320, 16 bpp, framebuffer `0x80100000`. Need full IPU SDC/DI timing and panel init. |
| Backlight | `pmicSdk_atlas.dll` (`PmicBacklight*`), `ddraw_ipu_sdc.dll` | `backlight_init`, `backlight_set_brightness` | **Partial.** EBoot writes PMIC LED registers; need `LED_CONTROL_0..5`, current/duty/cycle, ramp, GPIO3_12. |
| Audio codec | `wavedev_wm8978.dll`, `pmicSdk_atlas.dll` (`PmicAudio*`) | audio path in EBoot? | **Not reversed.** WM8978 control bus is unresolved (CSPI vs I2C); need register init, SSI/I2S/AUDMUX clocks, SDMA, headphone detect, PMIC anti-pop/routing. |
| Keypad / Zune Pad | `pyxis_keybd.dll` | `keypad_init`, `kpp_keypad_init` | **Partial.** KPP `MemBase=0x43FA8000`, `MemLen=0x800`, IRQ 24, `Prefix=PKB`. Need matrix, touchpad/scroll sensor, hold switch, button mapping. |
| PMIC / regulators | `pmicPdk_atlas.dll`, `pmicSdk_atlas.dll` | `pmic_atlas_init`, `mc13783_spi_xfer` | **Partial.** EBoot has the 32-bit SPI frame and some rails. Need the full regulator table, power sequencing, interrupts, ADC, RTC, charger. |
| Battery / charger | `battdrvr_atlas.dll`, `owire.dll`, `Accessory_DRV.dll`, `detect_sdk.dll` | `gbChargerVChk`, ADC | **Partial.** Need PMIC ADC channels/thresholds, DS2740 1-wire protocol, charger detect, accessory ID. |
| RTC | `pmicSdk_atlas.dll` (`pmicRTC*`) | — | **Not reversed.** MC13783 RTC system time/alarm. |
| Power manager / DVFS | `pmc_pm.dll`, `dvfc_atlas.dll` | — | **Not reversed.** Rails, voltage tables, power states, HDD/LCD/codec power. |

### Tier 2 — desirable features

| Feature | Module(s) | Notes |
| :--- | :--- | :--- |
| USB mass storage | `usbfn.dll`, `hcd_hsotg.dll` | OTG base `0x43F88000`, PHY, VBUS/ID pins, DMA. **Target: Rockbox USB mass storage (UMS), so the host sees a normal disk and Linux can drag/drop files. MTP is explicitly out of scope.** |
| USB MTP | `MtpClientDrvUsb.dll` | Not needed; the Zune MTP stack can be ignored. |
| FM radio | `FMTuner.dll` | CSPI/GPIO tuner. Need chip, pins, RDS. |
| TV-out | `imx_xvc.dll`, `ddraw_ipu_sdc.dll` | `TVSupported=1`; Focus FS456 external encoder (reported). Optional. |
| Serial debug | `zserial.dll`, `serial.dll` | UART1 `0x43F90000`; useful for debug logs. |
| SDHC | `sdhc.dll` | Needed only for SDIO Wi-Fi or an SD slot. Zune 30 may not expose SD. |
| Wi-Fi | `ks7010sd.dll`, `sdhc.dll` | Only if the board populates the SDIO Wi-Fi module; not needed for a basic port. |
| Dock/accessory | `Accessory_DRV.dll`, `detect_sdk.dll` | Line-out, remote, charger, dock ID. |

### Tier 3 — not needed for Rockbox

- `keyvault.dll`, DRM, MTP, Zune services (`zserv`, `zmedia`, `znet`).
- Pyxis shell (`gemstone.exe`, `.gem` resources, `pp.dll`/`pf.dll`).
- Zune content store (`zcstfs.dll`, `zcontent.dll`), FAT/Zune update stack.
- Zune media codecs (`AAXSDKWin.dll`, `mx32_vpu_dec_dshow.dll`, WMA/MP3 DMOs).
- Error reporting (`Dw.exe`, `DwXfer.dll`), networking stack, Wi-Fi unless
  you want it.

## 4. Driver details worth capturing

### ATA / HDD

Registry `Drivers\BuiltIn\pmc_atapi_mx31`:

```text
Irq                  = 15
IoBase               = 0x43F8C0A0, 0x43F8C0C0
IoLen                = 0x20
RegisterStride       = 4
Legacy               = 1
DMAAlignment         = 8
SoftResetTimeout     = 0x30
StatusPollCyclePause = 0x190
StatusPollsPerCycle  = 0x64
StatusPollCycles     = 0x7D0
Prefix               = IDE
Dll                  = pmc_atapi_mx31.dll
```

The EBoot side has the power/reset sequencing and PIO timings. Rockbox's
Gigabeat S `ata-imx31.c` is the closest starting point.

### Display

Registry `Drivers\Display\DDIPU_SDC`:

```text
PanelType      = 1
Bpp            = 0x10 (16bpp)
TVSupported    = 1
TVOutputMode   = 0
VideoMemSize   = configured (framebuffer)
Driver string  = "Toshiba QVGA Panel"
```

EBoot `ipu_lcd_init` has the 240x320 RGB565 setup and framebuffer at
`0x80100000`; combine it with `ddraw_ipu_sdc.dll`/`ipu_base.dll` for the
panel timing and power sequence.

### Keypad

Registry `Drivers\BuiltIn\Keypad`:

```text
MemBase        = 0x43FA8000
MemLen         = 0x800
Irq            = 24
Prefix         = PKB
Dll            = pyxis_keybd.dll
PActivityEvent = PowerManager/ActivityTimer/UserActivity
```

### PMIC

`pmicPdk_atlas.dll` exposes `PMI_*` and uses `CSPDDK.dll`, `CEDDK.dll`,
`DDKClock*`, and GPIO. `pmicSdk_atlas.dll` exposes the high-level API groups:

- `PmicSwitchModeRegulator*` — SW1/SW2/SW3, DVFS
- `PmicBattery*` — charge current/voltage, EOL, coin cell
- `PmicBacklight*` — LED current/duty/cycle/ramp
- `PmicAudio*` — anti-pop, STDAC/VCODEC, input/output routing
- `PmicADC*` — battery/charger/touch ADC
- `pmicRTC*` — system time/alarm
- `PmicPwrctrl*` — power cut, memory hold, warm start

EBoot `pmic_atlas_init` uses the controller at **`0x50010000`**. On the
Rockbox i.MX31 map that is **CSPI2**; CSPI3 is `0x53F84000`. The IOMUXC pin
group is named `CSPI3_*`, so the instance/pin naming is unresolved. Verify
the actual pin mux and `cspddk` instance during porting.

### Audio

`wavedev_wm8978.dll` imports:

```text
CSPDDK.dll
CEDDK.dll
MMTimer.dll
coredll.dll
DDKClockSetGatingMode / DDKClockConfigBaud
DDKGpioReadDataPin / WriteDataPin / SetConfig
DDKSdmaOpenChan / ... / SetBufDesc
```

The imports suggest a CSPI-controlled WM8978, while the Rockbox Gigabeat S
target uses I2C. Treat the control bus, SSI/AUDMUX routing, and headphone
detect as open questions to reverse from `wavedev_wm8978.dll` and the board.

### Battery / charger

`battdrvr_atlas.dll` uses:

```text
PmicRegisterRead / PmicRegisterWrite
PmicADCGetMultipleChannelsSamples
PmicInterrupt*
DDKGpioReadDataPin / WriteDataPin / SetConfig
```

`owire.dll` handles the DS2740 1-wire gauge; `Accessory_DRV.dll` +
`detect_sdk.dll` handle accessory/charger detection. The EBoot has
`gbChargerVChk` and ADC thresholds.

### USB

Registry `Drivers\BuiltIn\HCD_HSOTG` / `UFN`:

```text
HCD_HSOTG -> hcd_hsotg.dll (host)
UFN      -> usbfn.dll (function)
```

The i.MX31 OTG base is `0x43F88000`. Reverse the PHY/VBUS/ID pin setup and
the DMA descriptors for Rockbox USB. Rockbox will expose **UMS**, not MTP.

### FM tuner

`FMTuner.dll` exports `TNR_*` and imports `DDKIomux*`, `DDKGpio*`, and
`CSPDDK.dll`. It is a CSPI/GPIO-controlled tuner. Low priority unless you
want FM radio.

### TV-out / video

`imx_xvc.dll` exports `XVC_*` and `mx31_xvc.dll`; the display registry reports
`TVSupported=1`. It uses `PMICSDK_ATLAS.dll` and GPIO. The external video
encoder is reported to be the Focus FS456. Optional.

## 5. What Rockbox already gives us

The Gigabeat S target already contains much of the i.MX31 platform layer:

- clocks/SDRAM/MMU/interrupts/timers/SDMA
- GPIO/IOMUX
- MC13783 PMIC and WM8978 codec code
- ATA, LCD, backlight, buttons, USB, RTC, power management scaffolding

The Zune port should reuse that code and replace only the board-specific
parts:

1. Zune pinmux/GPIO table.
2. Zune PMIC regulator/LED/audio/charger sequences.
3. Zune ATA power/reset and timing.
4. Zune LCD panel timing and backlight.
5. Zune keypad/Zune Pad mapping.
6. Zune battery/charger/accessory detection.
7. Optional FM/USB/TV-out.

## 6. Suggested reverse-engineering order

1. **Platform:** validate the Zune pinmux/GPIO/CCM/AVIC table on hardware.
   This unblocks every other driver.
2. **PMIC:** reverse `pmicPdk_atlas.dll`/`pmicSdk_atlas.dll` register
   read/write, regulator table, backlight, ADC, RTC, charger.
3. **Display + backlight:** `ipu_base.dll`/`ddraw_ipu_sdc.dll` + EBoot
   `ipu_lcd_init`, then PMIC backlight.
4. **ATA/HDD:** `pmc_atapi_mx31.dll` + EBoot power/timing.
5. **Audio:** `wavedev_wm8978.dll` + WM8978/SSI/AUDMUX/PMIC audio.
6. **Keypad/Zune Pad:** `pyxis_keybd.dll` + EBoot KPP.
7. **Battery/charger/accessory:** `battdrvr_atlas.dll`, `owire.dll`,
   `Accessory_DRV.dll`, `detect_sdk.dll`, PMIC ADC.
8. **USB, FM, TV-out, SDIO/Wi-Fi:** as time allows.

## 7. Known unknowns / corrections

- **CSPI instance:** the PMIC controller base is `0x50010000` (CSPI2 on the
  Rockbox map). The IOMUXC pin group is named `CSPI3_*`; verify the
  controller/pin mapping against the schematic. The base address and pin
  group are the hard evidence.
- **WM8978 control bus:** the official driver imports CSPDDK, suggesting
  SPI, while the Gigabeat S target uses I2C. Verify from the driver and
  board.
- **Zune Pad:** `pyxis_keybd.dll` is the keypad driver, but the touch/scroll
  sensor path (KPP matrix vs ADC/GPIO) is not yet reversed.
- **Panel timing:** EBoot has a partial 240x320 setup; the full Toshiba
  panel timing is in `ddraw_ipu_sdc.dll`/`ipu_base.dll`.
- **Watchdog:** the OS may enable WDOG; long flash operations need a service
  or disable path.
- **HDD power sequencing:** EBoot uses GPIO3_5/GPIO2_16 and PMIC rails; the
  OS ATA driver may add delays or rail ordering that must be matched.

## 8. Reproducing the inventory

```sh
python3 src/tools/extract_nk.py firmware/nk.bin /tmp/nkroot --manifest

# Built-in driver list
strings -el /tmp/nkroot/files/default.fdf | \
    grep -E "Drivers\\\\BuiltIn|Drivers\\\\Display|Drivers\\\\SDCARD|Drivers\\\\USB"

# Driver exports / imported DDK APIs
for f in pmicSdk_atlas pmicPdk_atlas wavedev_wm8978 pmc_atapi_mx31 \
         ddraw_ipu_sdc ipu_base pyxis_keybd battdrvr_atlas owire \
         Accessory_DRV FMTuner imx_xvc usbfn hcd_hsotg; do
    echo "=== $f"
    strings -a "/tmp/nkroot/modules/$f.dll" | head -80
done
```

The extracted module set is the authoritative list of what the official
firmware actually loads. Use it together with the EBoot register evidence and
the Rockbox Gigabeat S target as the porting baseline.
