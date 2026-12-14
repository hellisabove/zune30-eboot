# Zune 30 `nk.bin`: OS, ROM files and logging options

This document records what is inside the Zune 30 kernel image and which
facilities a native helper can use for logging, file output and flashing.

> **Status:** extracted and inspected statically. The OS is Windows CE
> 5.0-class; the Zune UI is Pyxis 3.3 (`gemstone.exe`).
>
> **Read with:** [device testing](device-testing.md) for
> the helper, and [Tier 0](platform-tier0.md) for the platform values.

## 1. Extraction

```sh
python3 src/tools/extract_nk.py firmware/nk.bin /tmp/nkroot --manifest
```

Outputs:

```text
/tmp/nkroot/files/      26 ROM files (FILESentry)
/tmp/nkroot/modules/    128 PE modules (TOCentry)
/tmp/nkroot/raw/        raw module sections
/tmp/nkroot/manifest.json
```

The extractor parses the image's own `ECEC` / ROMHDR, so it does not depend
on hard-coded TOC offsets.

## 2. Image facts

| Item | Value |
| :--- | :--- |
| Container | Windows CE `B000FF\n` |
| Image start | `0x88200000` |
| Image length | `0xD82D8C` (14,167,436 bytes) |
| Entry point | `0x88201000` |
| ROMHDR (`pTOC`) | `0x88F81A60` |
| Modules | 128 |
| ROM files | 26 |

The flat image starts with `0xEA0003FE` (`b +0x1000`) at offset 0 and has the
standard `ECEC` ROM header at `0x40`.

This is the **kernel/OS update container**. It is not the same format as the
raw EBoot NOR image; see the container section in
[hardware.md](hardware.md).

## 3. OS level: Windows CE 5.0-class

The kernel and `coredll.dll` show a CE 5.0-style architecture:

* `coredll.dll` contains the export-name strings for **`SetKMode`** and
  **`VirtualCopy`**. `SetKMode` was removed in Windows CE 6.0, so the
  zuneslayer `SetKMode` path fits this image.
* The module list contains `device.exe`, `gwes.exe`, `filesys.exe`,
  `services.exe`, `coredll.dll`, `nk.exe` — the CE 5.0 process layout.
* The Zune UI is Pyxis 3.3 "Keel":
  - `gemstone.exe` is the shell (`Services\ZSERV\ZAM\DefaultApp`)
  - `pyxis_keybd.dll`, `pp.dll`, `pf.dll`
  - `.gem` UI resources (`scenes.gem`, `strings.gem`, `skin_default.gem`,
    `xnascenes.gem`, `zdkscenes.gem`, ...)
  - PDB paths: `E:\pyxis\v3.3\platform\Keel\target\ARMV4I\retail\...`

`gwes.exe` is present, but the shell is custom. Standard Win32 dialogs such
as `MessageBox` are not a reliable output channel. A headless process is a
better fit than trying to integrate with Pyxis.

## 4. Root ROM files (all 26)

```text
ceconfig.h
wince.nls
initobj.dat
default.fdf
rsaenh.dll
sysroots.p7b
netmui.dll
ZegoeUI.ttf
ZegoeUI_L.ttf
ZegoeUI_SB.ttf
scenes.gem
scenes_tv.gem
strings.gem
skin_default.gem
Acs_045E_081C_3_90_ClutchFW.hex
xnascenes.gem
xnascenes_tv.gem
xnastrings.gem
zdkscenes.gem
zdkscenes_tv.gem
zdkstrings.gem
zuneroots.p7b
zuneca.p7b
devicon.ico
ks7010sd.rom
devcerttemplate.dat
```

Useful ones:

| File | Why it matters |
| :--- | :--- |
| `default.fdf` | Registry hive: launch order, services, storage paths, error reporting |
| `ceconfig.h` | Enabled CE/Pyxis components |
| `initobj.dat` | CESYSGEN component filters (mostly build metadata) |
| `zuneroots.p7b` / `zuneca.p7b` | Zune code-signing trust stores |
| `sysroots.p7b` | System root certificates |
| `devcerttemplate.dat` | Device certificate template |
| `rsaenh.dll` | RSA crypto provider |
| `*.gem` | Pyxis/XNA/ZDK UI resources; not needed for a headless app |
| `ks7010sd.rom`, `Acs_...ClutchFW.hex` | Wi-Fi module firmware |

## 5. Registry findings (`default.fdf`)

The ROM registry is UTF-16LE. Interesting entries:

### Boot launch order (`HKLM\init`)

```text
Launch20 = device.exe
Launch30 = gwes.exe
Launch60 = services.exe
```

### Zune services / shell

```text
Services\ZSERV
Services\ZSERV\ZMedia
Services\ZSERV\ZNet
Services\ZSERV\ZAM
Services\ZSERV\ZAM\DefaultApp = gemstone.exe
```

`gemstone.exe` is the Pyxis shell, launched by the Zune Application Manager
(ZAM) under `services.exe`.

### Storage

```text
DefaultVolume
\Hard Disk2\
\Hard Disk2\drmstore.dat
\Hard Disk
```

`\Hard Disk2` is the main writable volume. The ROM itself is read-only, so
the helper should write logs/dumps to `\Hard Disk2\...`, the XNA content
directory, or `GetTempPathW()`.

### Error reporting / dumps

```text
System\ErrorReporting\DumpSettings
    DumpType / DumpEnabled / MaxDiskUsage are configured
    UploadClient         = \Windows\Dw.exe
    CabDirectory         = \Hard Disk2\DumpFiles\CabFiles
    ExtraFilesDirectory  = \Hard Disk2\ExtraDumpFiles
    DumpDirectory        = \Hard Disk2\DumpFiles

System\ErrorReporting\UploadSettings
    UploadFailedDlg
    UploadSucceededDlg
    MaxDailyReports
    MaxWeeklyReports
    DontUpload
    NoConsentRequired
```

The OS has Dr. Watson/error reporting enabled and uses `\Hard Disk2\DumpFiles`
for crash dumps. `Dw.exe` and `DwXfer.dll` are present. This is a system
facility, not a general-purpose log channel.

### Certificates

```text
\windows\zuneca.p7b
\windows\zuneroots.p7b
```

These are provisioned at boot (`InitFile`). They are the trust stores for
Zune package/code signing. `zcab.dll` exposes `ZCabVerifyFileSignature`,
`ZCabOpen`, `ZCabExtractAllFilesToPath`, etc.; the OS update path uses CAB
signature verification. This is separate from HAB.

## 6. Logging APIs in `coredll.dll`

The extracted `coredll.dll` contains export-name strings for:

| API | Use |
| :--- | :--- |
| `OutputDebugStringW` | Standard CE debug output; no-op in retail unless a debugger/KITL is attached |
| `NKDbgPrintfW` / `NKDbgPrintfA` | Kernel debug print; same caveat |
| `CeLogData`, `CeLogSetZones`, `CeLogGetZones`, `CeLogReSync` | CE kernel event logging; requires zones/flush setup and is likely disabled in retail |
| `RegisterEventSourceW`, `ReportEventW`, `DeregisterEventSource` | Windows CE event log, if the service is running |
| `OpenEventLogW`, `ReadEventLogRaw`, `ClearEventLogW`, `BackupEventLogW`, `LockEventLog`, `UnLockEventLog` | Read/manage the event log |
| `CreateFileW`, `WriteFile`, `ReadFile` | File logging (most reliable) |
| `GetTempPathW` | Find a writable temp directory |
| `CreateDirectoryW`, `GetFileAttributesW`, `FindFirstFileW` | Directory/file management |
| `GetDiskFreeSpaceExW`, `GetStoreInformation`, `CeGetVolumeInfo` | Check space/volume before writing dumps |
| `RegOpenKeyExW`, `RegQueryValueExW`, `RegSetValueExW` | Read/write registry settings |
| `GetSystemPowerStatusEx2`, `GetSystemPowerState`, `PowerPolicyNotify` | Check battery/power before flashing |
| `KernelIoControl` | OEM IOCTLs (watchdog/power/etc., board-specific) |
| `QueryPerformanceCounter`, `QueryPerformanceFrequency`, `GetTickCount` | Timeouts/timing |
| `CreateThread`, `CreateMutexW`, `CreateEventW`, `WaitForSingleObject` | Watchdog/service threads |
| `SetKMode`, `VirtualCopy` | Kernel mode + physical NOR/IIM mapping |

### Recommended logging strategy

1. **Primary:** append to a file under `\Hard Disk2\...` or the XNA content
   directory via `CreateFileW`/`WriteFile`. This survives a reboot.
2. **Secondary:** `OutputDebugStringW` / `NKDbgPrintfW` are a debug tap, not
   a log. They are no-ops in retail unless a debugger, KITL, or serial debug
   channel is attached. Use them for development or as a last-resort
   fallback if the file cannot be created; do not treat them as the log.
3. **Optional:** use `ReportEventW` if the event log service is available;
   fall back to the file if it is not.
4. **Do not use `MessageBox` as the only output.** The Pyxis shell may not
   show standard dialogs, and a blocking dialog can hang an automated
   exploit run. The helper logs first and shows at most one optional dialog
   at the end.

The sample helper
([`src/helper/zune30_nor_tool.cpp`](../src/helper/zune30_nor_tool.cpp))
does 1 + 2 and writes `nor-tool.log` next to the dump files.

## 7. Modules worth knowing about

| Module | Role |
| :--- | :--- |
| `nk.exe` | Kernel |
| `coredll.dll` | Core CE APIs (including the logging/kernel APIs above) |
| `filesys.exe`, `fatfsd.dll`, `fscache.dll`, `fsdmgr.dll` | Filesystem |
| `device.exe`, `devmgr.dll`, `busenum.dll`, `regenum.dll` | Device manager |
| `gwes.exe`, `gemstone.exe`, `pyxis_keybd.dll`, `.gem` files | Pyxis UI/shell |
| `services.exe`, `zserv.dll`, `zmedia*.dll`, `znet.dll` | Zune services/media/network |
| `zcab.dll` | CAB extraction and signature verification |
| `zmediaupgrade.dll` | Firmware/media update logic (`FWUpdate_LastError.dat`) |
| `pmc_pm.dll`, `battdrvr_atlas.dll`, `dvfc_atlas.dll`, `pmicPdk_atlas.dll`, `owire.dll` | Power/PMIC/battery |
| `pmc_atapi_mx31.dll` | ATA/HDD driver |
| `usbfn.dll`, `hcd_hsotg.dll` | USB function/host |
| `ks7010sd.dll`, `sdhc.dll` | SDIO Wi-Fi module (optional) |
| `ws2.dll`, `afd.dll`, `tcpstk.dll`, `dhcp.dll`, `ndisuio.dll` | Winsock/TCP/IP, DHCP and raw NDIS I/O |
| `serial.dll`, `com16550.dll`, `zserial.dll` | Serial/UART |
| `zcstfs.dll`, `zcontent.dll` | Zune content store |
| `crypt32.dll`, `rsaenh.dll`, `msasn1.dll` | Crypto |

## 8. Practical implications for the NOR helper

- The OS is CE 5.0-class, so `SetKMode` + `VirtualCopy` is the right mapping
  path. If a future image is CE 6.0, that path will not work.
- Write logs to `\Hard Disk2\...` or the content directory; do not rely on
  `OutputDebugString`/`NKDbgPrintfW` alone.
- Use `GetSystemPowerStatusEx2`/`GetSystemPowerState` before a long erase.
- Use `GetDiskFreeSpaceExW` before writing a full 2 MiB dump.
- `\Hard Disk2\DumpFiles` and `FWUpdate_LastError.dat` are useful places to
  look after a failed update, but they are not a general logging API.
- Pyxis is not needed. A headless native app avoids the shell entirely.
- The Rockbox USB target is **UMS**, not MTP. MTP is only relevant when
  retrieving files from the stock Zune OS; it is not part of the Rockbox
  design.
- The Zune 30 has 802.11b/g. The helper can optionally send dumps to a host
  over TCP (`ws2.dll`); see [device testing](device-testing.md).
  This is a useful fallback when MTP/file retrieval fails.

## 9. Reproducing

```sh
# Convert and extract everything
python3 src/tools/extract_nk.py firmware/nk.bin /tmp/nkroot --manifest

# Inspect the registry strings
strings -el /tmp/nkroot/files/default.fdf | \
    grep -iE "Launch|ZSERV|ZAM|ErrorReporting|Hard Disk|Dump"

# Inspect coredll logging exports
strings -a /tmp/nkroot/modules/coredll.dll | \
    grep -E "OutputDebugString|NKDbgPrintf|CeLog|EventLog|ReportEvent|GetTempPath|SetKMode|VirtualCopy"
```

The extracted files are large and are intentionally written outside the
repository; `sysroot/` is gitignored by this project.
