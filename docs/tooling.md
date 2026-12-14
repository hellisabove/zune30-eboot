# Tooling reference

Scripts and helpers in this repository.

## 1. Firmware analysis

| Script | Purpose |
| :--- | :--- |
| `src/tools/extract_nk.py` | `B000FF nk.bin` -> flat image, 128 modules, 26 ROM files, manifest |
| `src/tools/parse_nk_platform.py` | `nk.exe` -> OEMAddressTable, startup writes, IOMUXC, GPIO CSVs |
| `src/tools/convert_wince.py` | generic `B000FF` <-> flat converter |
| `src/tools/dump_compressed_sections.py` | inspect CE compressed sections |
| `src/tools/wincedecompr.py` | pure-Python WinCE LZX/XPR decompressor |
| `src/tools/extract_wince_romfs.py` | older ROMFS extractor for a specific image |

## 2. EBoot analysis and patching

| Script | Purpose |
| :--- | :--- |
| `src/tools/check_hab.py` | IVT/CSF detector, patch-state verifier, `--compare` |
| `src/tools/check_iim.py` | IIM dump decode, best-effort SJC/JTAG decode |
| `src/tools/find_patch_sites.py` | locate MinCrypt branch sites by pattern |
| `src/tools/patch_eboot.py` | apply `0x249DC` / `0x25264` patches |
| `src/tools/verify_live_dump.py` | compare live NOR dump with `EBoot-flat.bin` |
| `src/tools/flat2bin.py` | **stock updater only** B000FF packer |

Direct helper flashing uses the **flat** image. Do not feed B000FF to the
helper.

## 3. Build / deploy

| Script | Purpose |
| :--- | :--- |
| `src/tools/prepare_zuneslayer_nativeapp.py` | install helper into zuneslayer nativeapp, fix `IS_ZUNE_80`, recreate Content project |
| `src/tools/make_zune_deploy_kit.py` | create `application.cfg` + `data/` for `zune-deploy` |
| `src/tools/build_exploiter_linux.sh` | compile C# exploiter with `csc` + ZuneSD runtime |
| `src/tools/build_nativeapp_cegcc.sh` | compile CE native helper with CeGCC Docker |
| `src/tools/build_zune30_linux.sh` | full Linux build + Deploy Kit |

See [Linux build](linux-build.md).

## 4. Device data

| Script | Purpose |
| :--- | :--- |
| `src/tools/wifi_receive.py` | receive helper dumps/logs over TCP |
| `src/tools/check_hab.py <dump> --compare <ref>` | live-vs-reference check |
| `src/tools/check_iim.py <dump>` | IIM/SJC decode |

## 5. Driver build

From `src/drivers/nor_flash/`:

```sh
make          # host syntax/type check
make arm      # arm-none-eabi
make check    # -fsyntax-only
```

## 6. External tools

| Tool | Purpose |
| :--- | :--- |
| [zune-eboot.pages.dev](https://zune-eboot.pages.dev/) | source-level EBOOT reconstruction, 9 builds |
| [zune-deploy](https://github.com/magicisinthehole/zune-deploy) | Linux XNA deploy, ZuneSD runtime |
| [OpenZDK quick start kit](https://github.com/ZuneRedux/openZDK-quick-start-kit) | `edt.exe`, ZuneSD SDK |
| `npx rea-agents@6.10.1` | REA/Ghidra analysis |

## 7. Canonical docs

- [Status](status.md)
- [Hardware](hardware.md)
- [Boot security](boot-security.md)
- [NOR layout](nor-layout.md)
- [Tier 0](platform-tier0.md)
- [NK/OS](nk-os.md)
- [Driver plan](rockbox-driver-plan.md)
- [Device testing](device-testing.md)
- [Linux build](linux-build.md)
