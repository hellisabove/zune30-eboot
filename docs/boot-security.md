# Zune 30 boot security: HAB, MinCrypt and EBoot patching

This document records what protects the Zune 30 boot chain, how to verify it
on a real device, how to patch EBoot, and how to get the patched image into
NOR without bricking the player.

> **Status:** static analysis complete; no patched EBoot has been flashed on
> hardware here. The live NOR dump is still the missing proof for
> build-specific offsets.
>
> **Read with:** [Tier 0](platform-tier0.md) for the exact memory map,
> [NK contents](nk-os.md) for the OS, and
> [device testing](device-testing.md) for the helper.

## 1. Verdict and provenance

| Question | Answer |
| :--- | :--- |
| Does HAB authenticate EBoot? | **No** on the Zune's external-NOR boot path. |
| Is there an IVT/CSF in EBoot? | **No.** |
| What checks the next image? | Microsoft **MinCrypt** inside EBoot (`FUN_88064584`). |
| Does EBoot verify itself? | **No.** There is no earlier stage on this path. |
| What bypasses it? | Two `bne` -> `b` patches at file `0x249DC` and `0x25264`. |
| Is the NOR image B000FF? | **No.** The NOR bootloader is a raw XIP image; B000FF is the stock update container. |
| Is JTAG a guaranteed recovery? | **No.** The i.MX31 SJC mode is fuse-controlled. |

Analyzed image:

```text
firmware/EBoot-flat.bin
SHA-256 dc92d013187e5e4108b7a1a10fa579069e8709f454fdba15bfab4c1297eecac8
size    0x40000 (256 KiB)
first   0xEA0007FE  (b +0x2000)
```

Provenance caveat: the file is reported to be an update-package/CAB payload,
not a live NOR dump. The code and patch analysis are valid for that build; a
live dump is required before treating the offsets as device-specific.

### Source-level corroboration

The reconstruction at <https://zune-eboot.pages.dev/> covers nine EBOOT
builds, including **pyxis 2.3 / build 435 / Oct 5 2007** for firmware 3.30
(the Zune 30 target). Its source tree compiles to the shipped image
byte-for-byte outside the two signature blocks, build-date texts and a few
README fields. It confirms the external-boot layout, the always-on MinCrypt
check and the absence of self-verification. Use it as the primary source
reference; this document keeps the Ghidra-facing addresses and patch bytes.

## 2. Why HAB is not the gate

### 2.1 What HAB needs

An i.MX HAB image must contain an **Image Vector Table** at a fixed offset
(usually `0x400` or `0x1000`):

```text
D1 00 20 40    tag 0xD1 (IVT), length 0x0020, version 0x40
```

The IVT points at a DCD, boot data and a **Command Sequence File** (CSF, tag
`0xD7`). The CSF contains the certificates and signatures the boot ROM
verifies before jumping to the image.

### 2.2 What the Zune image contains

```text
$ python3 src/tools/check_hab.py firmware/EBoot-flat.bin
first instruction: 0xEA0007FE (ARM branch, +0x2000)
HAB IVT: 0
HAB CSF: 0
MinCrypt/certificate markers: True
verdict: No HAB IVT/CSF. The image starts with an ARM branch ...
```

The first word is an ARM branch, which is the external-boot reset layout. A
HAB image would start with an IVT for the internal boot ROM to parse. There
is neither an IVT nor a CSF anywhere in the 256 KiB image.

The certificate block around file `0x1000` is a Microsoft MinCrypt signature
extension. It contains Motorola PKI subjects such as `HAB CA 42`, but the
structure is MinCrypt, not an i.MX IVT/CSF. The CA name is historical; the
shipped Zune boot path does not run HAB.

### 2.3 The boot path

The i.MX31 white paper describes a HAB block, but HAB is a service of the
**internal boot ROM**: the ROM loads an image, finds the IVT, and verifies
the CSF. The same white paper says external boot puts the Security Controller
in the non-secure state:

> For the Secure RAM, it ensures that the secret on-chip key can be used only
> in secure state ... Any of the following conditions is considered a
> security violation ...:
> * **External boot**
> * Any JTAG access
> * ...

The Zune 30 boots externally from NOR on CS0: the ARM core fetches the first
instruction from `0xA0000000`. No ROM image loader is documented on this
path, so no HAB verification is documented. NXP's HAB application notes also
state that HAB secure boot is not supported on i.MX27/i.MX31
(AN4547/AN4581).

The source-level reconstruction marks one item **unknown**: what runs before
EBoot and whether the chip's ROM executes first. It does not show HAB
authenticating EBoot.

Bricks from NOR writes are explained by damaging EBoot, `BOOT_CFG`, or the
boot path, not by HAB rejecting a modified image. HAB cannot authenticate
this image anyway: there is no IVT/CSF.

**Conclusion:** HAB is not the signature mechanism on this device. The only
cryptographic gate is MinCrypt inside EBoot.

### 2.4 Optional functional check

If you want a hardware confirmation, use a spare NOR or a **direct NOR
programmer/clip** for recovery: change one byte in a non-executed padding
area, flash it, and confirm the device still boots. That proves there is no
hardware hash over the whole image. Do not do this on a device you cannot
recover. JTAG is only an option if the SJC fuses are verified to allow it.

If JTAG is verified available, you can also halt the CPU immediately after
reset and confirm that it fetches from CS0 (`0xA0000000`), not from the
internal boot ROM at `0xF0000000`. If JTAG is fused off or secured, the
image/layout evidence must stand on its own.

## 3. What actually checks the signature

### 3.1 MinCrypt verifier

`FUN_88064584` (file `0x24584`, VA `0x88064584`, SDRAM PA `0x80064584`,
XIP PA `0xA0024584`) is EBoot's image verifier. Strings around it identify
the library:

```text
ERROR: Invalid signature offset/length.
ERROR: MinCryptVerifyHashInCatalogs returned 0x%x (rglErr=0x%x).
ERROR: MinCryptVerifyExtension failed to verify Model
ERROR: MinCryptVerifyExtension failed to verify manufacturer
INFO: Signature check passed!
INFO: Found signature (Address=0x%x Length=0x%x).
ERROR: No signature extension found.
ERROR: No ROM signature found.
```

It walks the ROM signature extension in the image header, copies the
certificate/signature records, calls the MinCrypt hash and RSA routines
(`FUN_88068ABC`, `FUN_88068B78`), and returns 1 on success.

The image has two signature blocks: block 1 at file `0x1000` (1,264 bytes)
and block 2 at file `0x3F000` (3,341 bytes). Block 2 holds the `cat_sig`
record and catalog used when this image is loaded as an update; the boot
loader never checks its own copy. Block 1 is not read by this image. The
certificate chain is Microsoft MinCrypt/RSA-1024/SHA-1, not a HAB CSF.

### 3.2 What is and is not verified

EBoot never verifies itself. At reset the ARM core executes the NOR image
directly; there is no earlier stage to check it. `FUN_88064584` is called
for two *other* images:

* the OS image copied from NOR `0xA0080000` to SDRAM PA `0x80200000`
  (VA `0x88200000`),
* the recovery image copied from the same region before it is started, and
* a new image received by the download/update path before it is flashed.

That is why patching the two call-site branches is enough to boot and flash
unsigned content while the stock EBoot remains self-consistent.

### Retail vs TEST builds

The `BOOT_CFG.checkSignature` member behaves differently by build:

* **Retail pyxis 2.3 (firmware 3.30, our target):** the only test is
  `!MinCryptInit() && !checkSignature`, and `MinCryptInit` always returns
  TRUE. The config word has **no effect**. The check is always on; the two
  branch patches are the practical bypass.
* **TEST builds** (pyxis 1.0 build 186 TEST, pyxis 2.1 build 4 TEST):
  `MinCryptInit` always returns FALSE, so `checkSignature = 0` skips the
  check. The developer shell or menu can set it. A modified `nk.bin` or
  `recovery.bin` still fails with the default `checkSignature = 1`; that is
  the behaviour reported by the Reddit experimenter.

### SCC software alarm

On TEST builds, skipping the check leaves no selected root. At launch,
`PMCPlatformLaunch` writes `1` to the Security Controller word at
`SCC + 0x1004` (“Set Software Alarm”) unless the selected root is 3 and
status bit 18 is set. The reconstruction names the registers
`SMN_COMMAND`/`SMN_STATUS` and marks the alarm's effect as unknown. It is a
volatile software alarm, reset at reboot, but the stock OS may inspect it.
Do not assume it is harmless.

The branch patch can also leave `g_iSelectedRoot != 3`, so it may raise the
same alarm even on retail 3.30. A possible third patch is to skip the
`SMN_COMMAND` write in `PMCPlatformLaunch` (or force `g_iSelectedRoot = 3`).
That address is not yet verified here; locate it against the source-level
reconstruction before using it.

Practical rule:

- Keep the correctly signed catalog and normal signed boot where possible.
  That selects root 3 and avoids the alarm.
- Do not edit `BOOT_CFG.checkSignature`; retail ignores it and the block is
  unauthenticated.
- For custom unsigned images, branch patches are required. Assume the SCC
  alarm may be raised. If that matters, locate and test a third patch that
  skips the `SMN_COMMAND` write.

The source-level reconstruction is the authority here:
<https://zune-eboot.pages.dev/> (trust/SCC and devpath/switch sections).

### 3.3 Call sites

**Boot path** — `FUN_8806496C` (file `0x2496C`):

```text
copy NOR region 0x65 (0xA0080000, 1.5 MiB) -> SDRAM PA 0x80200000 (VA 0x88200000)
verify SDRAM image with FUN_88064584
if (verify == 0) halt(0xFFFFFFF3)
launch
```

The check branch is at file `0x249DC`:

```text
0x249D8  cmp r0, #0
0x249DC  bne 0x249E8      ; 1A 00 00 1A  (stock)
0x249E0  mov r0, #0xFFFFFFF3
0x249E4  bl  halt
0x249E8  ... continue ...
```

**Update/flash path** — `FUN_8806505C` (file `0x2505C`):

```text
read B000FF header and records
verify image with FUN_88064584
if (verify == 0) halt(0xFFFFFFF3)
if target != SDRAM: validate + flash NOR
```

The check branch is at file `0x25264`:

```text
0x25260  cmp r0, #0
0x25264  bne 0x25270      ; 1A 00 00 1A  (stock)
0x25268  mov r0, #0xFFFFFFF3
0x2526C  bl  halt
0x25270  ... continue ...
```

Both are plain `bne +1`. `bne` and `b` differ only in the condition field:
`0x1A000001` vs `0xEA000001`.

## 4. Patch bytes

Patch these two 32-bit words in the flat image:

| File offset | Stock | Patched | Meaning |
| ---: | :--- | :--- | :--- |
| `0x249DC` | `01 00 00 1A` | `01 00 00 EA` | boot: accept unsigned NK |
| `0x25264` | `01 00 00 1A` | `01 00 00 EA` | update: accept unsigned flash image |

Nothing else is required. The verifier still runs; its result is ignored.

Minimal patcher:

```python
import pathlib

p = pathlib.Path("firmware/EBoot-flat.bin")
d = bytearray(p.read_bytes())
for off in (0x249DC, 0x25264):
    assert d[off:off + 4] == b"\x01\x00\x00\x1a", hex(off)
    d[off:off + 4] = b"\x01\x00\x00\xea"
p.with_name("EBoot-patched-flat.bin").write_bytes(d)
```

Verify:

```sh
python3 src/tools/check_hab.py firmware/EBoot-patched-flat.bin
python3 src/tools/find_patch_sites.py firmware/EBoot-patched-flat.bin
```

Both sites should report `patched (unconditional branch over the halt)`.

### What not to patch

* Do not patch `FUN_88064584` to return 1 unless you handle callers that
  expect side effects (the extension parsing fills state used elsewhere).
  The two branch patches are safer and easier to audit.
* Do not change the image size or remove the MinCrypt blob: the header parser
  and the update-image validator expect its offsets to remain coherent.
* If you rebuild EBoot from source, keep the first instruction a branch and
  keep the ROM header at `0x40`.

## 5. Flashing paths

There are two separate problems:

1. **First flash:** getting the patched EBoot into NOR while stock EBoot is
   still in control.
2. **Subsequent updates:** using the patched EBoot's own updater.

### 5.1 Direct flat-image flash (preferred for EBoot)

The native helper talks to the CFI NOR directly. It expects the **flat**
256 KiB image, erases NOR offset 0 and programs the bytes. Do **not** feed it
a B000FF container.

The safest workflow:

1. Dump the live 256 KiB EBoot with `DUMP_ONLY=1`.
2. On the host, confirm the dump starts with `0xEA0007FE` and compare it with
   `firmware/EBoot-flat.bin`.
3. If they differ, patch the **live dump** at the offsets found by
   `src/tools/find_patch_sites.py`, not the CAB image.
4. If the dump is byte-identical to `EBoot-flat.bin`, the default offsets are
   valid:

   ```sh
   python3 src/tools/patch_eboot.py eboot-dump.bin \
       --flat-out EBoot-patched-flat.bin
   ```

   Or, using the pattern scanner directly:

   ```sh
   python3 src/tools/find_patch_sites.py eboot-dump.bin \
       --patch EBoot-patched-flat.bin
   ```

5. Put `EBoot-patched-flat.bin` where the helper can read it, then set
   `DUMP_ONLY=0` / `ALLOW_FLASH=1`.
6. The helper refuses to flash unless the payload is byte-identical to the
   live EBoot **except** at the two patch sites. It then takes a second
   backup, erases the whole 256 KiB region, programs it and verifies the
   whole range.

The helper logs the live first word and the two patch words before enabling
any write:

```text
live EBoot first word=0xEA0007FE (raw XIP ARM branch);
patch words 0x1A000001 / 0x1A000001
```

If the first word is not `0xEA0007FE`, stop. If a dump starts with
`B000FF\n`, it is a wrapper image, not the NOR boot image.

### 5.2 B000FF repack — stock updater only

`B000FF` is only the container used by the stock update/download path. EBoot
parses it, verifies the payload, then writes the records to the target.

For a stock-updater flash file, the B000FF `ImageStart` is the NOR VA
`0x80000000` (not the linked VA `0x88040000`). EBoot checks that the image
start lies inside `[0x80000000, 0x80200000)` and is 64 KiB aligned, then
converts it to a NOR offset by subtracting `0x80000000`.

The repository's `src/tools/flat2bin.py` defaults match this:

```sh
python3 src/tools/flat2bin.py firmware/EBoot-patched-flat.bin \
    firmware/EBoot-patched.bin \
    --start 0x80000000 --entry 0x80002000
```

If you have the original Microsoft `EBoot.bin`, prefer template mode
(`--template EBoot.bin`) so the record layout, image length and entry record
match the stock updater's expectations exactly. The script recomputes each
record checksum.

**Stock update sequence.** Once a patched EBoot is in NOR, its updater can
handle `nk.bin`/`recovery.bin`:

1. Put the file where `OEMPreDownload` looks for it. EBoot probes the FAT
   volume for `eboot.bin`, `nk.bin` and `recovery.bin` (strings at file
   `0x9018`, `0x9020`, `0x9118`; resolved pointers `0x88049018`,
   `0x88049020`, `0x88049118`).
2. Enter recovery/update mode. EBoot falls back to recovery when no binaries
   are found (`OEMPreDownload: no binaries found, falling back to recovery
   mode`).
3. EBoot compares the file timestamp with the timestamp at
   `image_offset + 0xF00`. If they match it prints
   `OEMPreDownload: skipping bootloader/recovery update` and does not flash.
4. Otherwise it parses the B000FF records, verifies the image (the patched
   `0x25264` branch ignores the result), erases the target with the CFI
   geometry and programs it through `FUN_88064E84` / `FUN_880661CC`.
5. It writes the new timestamp at `image_offset + 0xF00` and resets.

Do not write a B000FF file at NOR offset 0. The CPU would execute the ASCII
header as instructions.

### 5.3 SDRAM payload

For a payload that is not a NOR image, the B000FF image start is
`0x88200000` (region 3 VA: PA `0x80200000` + `0x08000000` translation), and
the entry point is the payload entry. This path is not needed for EBoot/NK
flashing.

### 5.4 Extra non-cryptographic guard on EBoot images

There is a second validator before the stock flash write,
`OEMIsFlashImageSupported` (the reconstruction's name; Ghidra
`FUN_8805C1AC`, file `0x1C1AC`). For an image whose B000FF start address is
`0x80000000` it tests bit 18 of the word at image offset `0x1000`. If that bit
is clear, the image is accepted only when:

* its length is at least `0x1800`,
* its first word is **not** `0xEA0003FE` (`b +0x1000`), and
* at least one byte in `image + 0x1008 .. image + 0x17FF` is non-zero.

The Zune EBoot flat image starts with `0xEA0007FE` (`b +0x2000`), so it fails
the first-word test, and the stock software update path is not a reliable way
to reflash EBoot itself. NK/recovery images have a different layout and are
the intended update payloads. Do not assume the `0x25264` patch alone is
enough to reflash EBoot through the stock updater. The direct helper or a
programmer/clip remains the reliable EBoot path.

## 6. Device bootstrap through zuneslayer

The Zune 30 kernel exploit is the practical way to run a flasher from SDRAM.

### 6.1 Flow

1. Deploy the Zune 30 v3.3 firmware with EDT and install the XNA exploiter
   plus the native helper.
2. The XNA exploiter opens the vulnerable `WAV1:` driver and uses the
   `0x1d000c` IOCTL to clear `g_seggregate` and write the target page.
3. It verifies success with `IsBadReadPtr(0x80000000, 0x10) == 0`.
4. The native helper runs with kernel privileges, calls `SetKMode(TRUE)`,
   and maps the physical NOR (`0xA0000000`) and IIM (`0x5001C000`) pages with
   `VirtualCopy(..., PAGE_PHYSICAL | PAGE_NOCACHE)`.
5. The helper attaches the NOR driver to the returned VA and performs the
   read-only dump.

### 6.2 Launcher caveat

Upstream zuneslayer's Zune 30 `Program.cs` declares `CreateProcess` and
defines the payload path, but never calls it. This checkout adds a
best-effort `LaunchPayload()`:

```text
\gametitle\584E07D1\Content\nativeapp.exe
```

It runs after the WAV1 exploit, and again on the second run when the process
is already kernel-privileged. The path is **not hardware-verified**. The XNA
debugger Output window is the first check:

```text
[*] CreateProcess(\gametitle\584E07D1\Content\nativeapp.exe) = 1, LE=...
[*] nativeapp launched, pid=...
```

If those lines do not appear, the native helper never ran. The
`Content.contentproj` file is gitignored upstream and is recreated by
`src/tools/prepare_zuneslayer_nativeapp.py`; without it the XNA content
deployment does not include the exe.

### 6.3 MessageBox is not a test signal

`MessageBoxW` is a coredll/GWES call and GWES exists in the Zune 30
firmware, but the Zune shell is the custom Pyxis/`gemstone.exe` UI. A
standard dialog may be hidden behind the full-screen XNA game, may not get
input focus, or may block forever. The helper defaults to
`USE_MESSAGEBOX=0`, logs before any dialog, and shows at most one optional
dialog at the end of the read-only run. The file log and XNA Trace are the
real evidence.

### 6.4 What the helper dumps

The read-only run writes, in order:

```text
eboot-dump.bin       256 KiB live EBoot
nor-dump.bin         optional full 2 MiB NOR (DUMP_FULL_NOR=1)
iim-dump.bin         4 KiB IIM page
regs-iomuxc.bin
regs-ccm.bin
regs-gpio1.bin
regs-gpio2.bin
regs-gpio3.bin
regs-esdctl.bin
regs-weim.bin
regs-avic.bin
nor-tool.log
```

It also performs a read-only CFI probe and logs the command set, total size,
region count and manufacturer/device ID.

### 6.5 OS assumptions

* The helper targets Windows CE 5.0-class (`SetKMode`, `VirtualCopy`). On a
  CE 6.0 image, `SetKMode` is gone and the mapping path would need a kernel
  driver and `VirtualCopyEx`-style access instead.
* The exploit is firmware-specific (Zune 30 v3.3). Confirm the version.
* The `zuneslayer` README notes that reading the internal **boot ROM** is
  blocked. That is a different address range (`0xF0000000`) from the external
  NOR (`0xA0000000`); the NOR dump is expected to work.

## 7. Verification after flashing

* Dump the first 256 KiB and compare it with the patched flat image. The
  direct helper writes exactly the payload, so the comparison should be
  byte-for-byte. If the image was written by the stock updater instead,
  allow for a possible 4-byte timestamp at `image_offset + 0xF00`.
* Dump `0xA0080000..0xA01FFFFF` and compare with the intended NK payload.
* Run `python3 src/tools/check_hab.py <dump>` to confirm the patch sites and
  the absence of HAB structures.
* Run `python3 src/tools/check_iim.py iim-dump.bin` and record the SJC/JTAG
  best-effort decode and the fuse words.

## 8. Risks and recovery

* Keep a full 2 MiB NOR dump and its SHA-256 before touching anything.
* A failed EBoot flash leaves the device unable to boot from NOR. A direct
  TSOP-48 NOR programmer/clip is the reliable recovery path. JTAG is only an
  option if the SJC fuses are verified to allow it.
* A failed load or signature check on a hard-disk boot can call the
  bootloader's `HALT`, which formats the system partition, flushes the drive
  and restarts. It does not merely spin. Do not test bad update images on a
  player whose HDD data you need.
* Do not rely on the device's own updater to fix a broken EBoot.
* Do not erase sector 0 while executing from NOR. The CPU will fetch garbage
  and the write will not complete.
* Do not call `nor_weim_init()` while fetching from CS0; the next instruction
  fetch uses the new timing.
* `WP#` may protect the first 16 KiB sector. If erase fails there, check the
  board strap before assuming a driver bug.
* A reset during erase leaves a partially erased bootloader. Check the
  watchdog and power state before starting.
* The helper's flash path refuses a payload that differs from the live EBoot
  outside the two patch sites. This is a guard against wrong-build bricks,
  not a substitute for a backup.

## 9. JTAG and IIM

The i.MX31 IIM is at `0x5001C000`:

| Register | Address | Use |
| :--- | ---: | :--- |
| `IIM_PREV` | `0x5001C020` | chip signature/revision |
| `IIM_SREV` | `0x5001C024` | silicon revision |
| fuse bank 0 | `0x5001C800` | UID/MAC and control fuses |
| fuse bank 1 | `0x5001CC00` | user fuses |

Best-effort SJC decode (from the i.MX25/i.MX35 family layout; **verify the
i.MX31 map before trusting it**):

| Bit | Field |
| :--- | :--- |
| bank0 word 4 bit 7 | `SJC_DISABLE` |
| bank0 word 4 bits 6:5 | `JTAG_SMODE` (00 enabled, 01 secure, 11 no debug) |
| bit 4 | `JTAG_SCC` |
| bit 3 | `JTAG_HEO` |

The i.MX31 does not have the i.MX6-style `SEC_CONFIG` HAB close fuse. Do not
expect one.

Treat JTAG as unavailable until both the physical pads and the fuse state
are confirmed. A direct programmer/clip is the reliable recovery path.

## 10. Address cheat sheet

| Item | File offset | VA | SDRAM PA | XIP PA |
| :--- | ---: | ---: | ---: | ---: |
| Reset branch | `0x00000` | `0x88040000` | `0x80040000` | `0xA0000000` |
| ROM header (`ECEC`) | `0x00040` | `0x88040040` | `0x80040040` | `0xA0000040` |
| Signature block 1 | `0x01000` | `0x88041000` | `0x80041000` | `0xA0001000` |
| Signature block 2 (`cat_sig`) | `0x3F000` | `0x8807F000` | `0x8007F000` | `0xA003F000` |
| `FUN_88064584` verify | `0x24584` | `0x88064584` | `0x80064584` | `0xA0024584` |
| Boot check branch | `0x249DC` | `0x880649DC` | `0x800649DC` | `0xA00249DC` |
| Update check branch | `0x25264` | `0x88065264` | `0x80065264` | `0xA0025264` |
| `FUN_8806505C` download | `0x2505C` | `0x8806505C` | `0x8006505C` | `0xA002505C` |
| `FUN_88064E84` flash | `0x24E84` | `0x88064E84` | `0x80064E84` | `0xA0024E84` |
| CFI probe | `0x1CCE8` | `0x8805CCE8` | `0x8005CCE8` | `0xA001CCE8` |
| AMD erase | `0x1C778` | `0x8805C778` | `0x8005C778` | `0xA001C778` |
| AMD program | `0x1CAC8` | `0x8805CAC8` | `0x8005CAC8` | `0xA001CAC8` |
| Region table | `0x2747C` | `0x8806747C` | `0x8006747C` | `0xA002747C` |

## 11. Analysis provenance and references

* REA (`npx rea-agents@6.10.1`) + Ghidra 12.2, headerless raw ARM import.
* Full decompile at linked base `0x88040000`.
* Target SHA-256:
  `dc92d013187e5e4108b7a1a10fa579069e8709f454fdba15bfab4c1297eecac8`.
* `EBoot-flat.bin` is an update-package payload, not a live NOR dump.
* NXP AN4581 / AN4547: HAB secure boot is not supported on i.MX27/i.MX31.
* NXP white paper, *Security Features in the i.MX31 and i.MX31L Multimedia
  Applications Processors*.
* Rockbox `firmware/export/imx31l.h` for IIM/WEIM/CCM definitions.
