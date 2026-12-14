# Zune 30 Windows CE helper

Source for the CE native helper launched by the `zuneslayer` exploit.

```text
src/helper/
├── zune30_nor_tool.cpp   main helper: dump EBoot/IIM/registers, optional flash
├── wifi_exfil.c/.h       optional TCP exfiltration via ws2.dll
└── cegcc_entry.c         main() wrapper for CeGCC builds
```

Read-only defaults:

```c
DUMP_ONLY      1
ALLOW_FLASH    0
DUMP_FULL_NOR  0
USE_MESSAGEBOX 0
USE_WIFI_EXFIL 0
```

## Install into zuneslayer

```sh
python3 src/tools/prepare_zuneslayer_nativeapp.py
```

This copies the helper and driver into:

```text
vendor/zuneslayer/ZuneSD/zuneslayer_kernel/zune30/template/nativeapp/
```

## Build

### Linux / CeGCC

```sh
DOCKER='sudo docker' src/tools/build_zune30_linux.sh \
    --zune-deploy /path/to/zune-deploy
```

### Windows / VS2008

Open:

```text
vendor/zuneslayer/ZuneSD/zuneslayer_kernel/zune30/template/apptemplate.sln
```

Build `nativeapp` in `Release|STANDARDSDK_500 (ARMV4I)`.

## Read-only first

- `eboot-dump.bin`
- optional `nor-dump.bin`
- `iim-dump.bin`
- `regs-*.bin`
- `nor-tool.log`

Flash only after live dump verification and recovery confirmation.

See [device testing](../../docs/device-testing.md),
[NOR layout](../../docs/nor-layout.md), and
[boot security](../../docs/boot-security.md).
