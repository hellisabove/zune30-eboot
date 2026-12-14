# Source tree

| Path | Contents |
| :--- | :--- |
| `drivers/nor_flash/` | Freestanding CFI NOR driver, Makefile, LICENSE and evidence |
| `helper/` | Windows CE helper: dump/flash app, WiFi exfil, CeGCC entry |
| `platform/zune30/` | OEM map/CCM/IOMUXC/GPIO CSVs and Rockbox Tier-0 target |
| `tools/` | Python analysis/patch tools and Linux build scripts |

## Build order

1. [Prepare the helper](../docs/device-testing.md)
2. [Build Linux-only](../docs/linux-build.md) or VS2008
3. Deploy with XNA or `zune-deploy`

## Read-only first

- `DUMP_ONLY=1`
- `ALLOW_FLASH=0`
- keep `BOOT_CFG` at NOR `0x40000` intact
- keep a full NOR dump and recovery path

See [documentation](../docs/README.md).
