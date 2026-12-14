# Zune 30 NOR layout and container formats

Canonical reference for what lives in the 2 MiB NOR and what the update
containers are.

> **Status:** layout from EBoot + source-level reconstruction. Live NOR dump
> still pending.
>
> **Read with:** [boot security](boot-security.md),
> [NOR driver](../src/drivers/nor_flash/README.md).

## 1. EBoot image

| Item | Value |
| :--- | :--- |
| Size | 256 KiB (`0x40000`) |
| Linked VA | `0x88040000` |
| SDRAM PA | `0x80040000` |
| XIP PA | `0xA0000000` |
| First word | `0xEA0007FE` (`b +0x2000`) |
| Code end | `0x2FB04` |
| Content end | `0x30FD0` |
| ROM header | `0x2FBC4` (`pTOC = 0x8806FBC4`) |
| Signature block 1 | `0x1000`, 1,264 bytes |
| Signature block 2 (`cat_sig`) | `0x3F000`, 3,341 bytes |

EBoot is a **flat XIP image**. It is not a B000FF container.

EBoot never checks its own two signature blocks. Block 2 is used when this
image arrives as an incoming `eboot.bin` update; block 1 is not read by this
image.

## 2. NOR map

| Offset | Size | Purpose |
| ---: | ---: | :--- |
| `0x000000` | 256 KiB | EBoot |
| `0x040000` | 64 KiB | **`BOOT_CFG`** (352 bytes used) |
| `0x050000` | 64 KiB | unnamed / DRM area |
| `0x060000` | 64 KiB | unnamed / DRM area |
| `0x070000` | 64 KiB | unnamed / DRM area |
| `0x080000` | 1.5 MiB | recovery image / NK image |

## 3. `BOOT_CFG` at `0x40000`

| Item | Value |
| :--- | :--- |
| Flash offset | `0x40000` |
| PA | `0xA0040000` |
| Size | 352 bytes (`0x160`) |
| Erase block | 64 KiB |
| Authenticated? | **No** |

It selects:

- boot source: `0` Ethernet, `1` hard disk, other recovery
- debug UART physical address
- KITL settings
- `checkSignature` word

`BOOT_CFG` is protected only by a signature word and a 32-bit sum, not by
MinCrypt. `WriteBootConfig` erases and rewrites the whole 64 KiB block.
Preserve this block in Rockbox unless you intend to change boot behaviour.

### `checkSignature` is build-specific

- Retail pyxis 2.3 / firmware 3.30: the only test is
  `!MinCryptInit() && !checkSignature`; `MinCryptInit` always TRUE. The
  word has no effect.
- TEST builds (pyxis 1.0 build 186 TEST, pyxis 2.1 build 4 TEST):
  `MinCryptInit` always FALSE, so `checkSignature = 0` skips the check.

TEST bypass raises the SCC software alarm. Retail bypass is dead; patch the
EBoot branches instead.

## 4. Containers: flat vs B000FF

| Thing | Format | Notes |
| :--- | :--- | :--- |
| EBoot in NOR | raw flat XIP | first word `0xEA0007FE` |
| Stock EBoot update file | `B000FF\n` | parsed by stock EBoot |
| `nk.bin` | `B000FF\n` | kernel/ROM filesystem |
| Direct helper payload | raw flat | no repack |

B000FF record:

```text
"B000FF\n" | image_start u32 | image_length u32
(repeated) address u32 | length u32 | checksum u32 | data
terminator: 0 u32 | entry_point u32 | 0 u32
```

Do not write B000FF at NOR offset 0. CPU executes ASCII garbage.

## 5. Update and HALT behaviour

- `OEMPreDownload` looks for `eboot.bin`, `recovery.bin`, `nk.bin`.
- A file is accepted only if its header names its place.
- Timestamp at `image_offset + 0xF00` is compared with flash.
- A failed load/signature on a **hard-disk boot** can call `HALT`.
- `HALT` formats the system partition, flushes the HDD and restarts.
- It does not merely spin.
- A failed update can therefore wipe user data.

## 6. `OEMIsFlashImageSupported`

For a flash image whose B000FF start is `0x80000000`:

- reads bit 18 of the word at image `0x1000`
- if set: accepted
- if clear: accepted only when:
  - length >= `0x1800`
  - first word != `0xEA0003FE`
  - at least one non-zero byte in `0x1008..0x17FF`
- otherwise: `ERROR: flash image unsupported on this device.` + HALT

Stock EBoot starts with `0xEA0007FE`, so the stock updater is not a reliable
way to reflash EBoot itself.

## 7. Recovery / NK

- Recovery image: 1.5 MiB at NOR `0x80000` (`0xA0080000`).
- 36 modules.
- Kernel `nk.exe`, `coredll.dll`, filesys/device manager, board drivers,
  USB function/MTP, `zrecover.exe`.
- No `gwes.exe`.
- EBoot checks the recovery image with MinCrypt before starting it.

## 8. Related

- [Boot security](boot-security.md)
- [NOR driver](../src/drivers/nor_flash/README.md)
- [Device testing](device-testing.md)
- Source-level reconstruction: <https://zune-eboot.pages.dev/>
