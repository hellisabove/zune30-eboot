# Building and running the Zune 30 NOR helper

This is the device-side test plan for the Zune 30 CFI NOR helper. The helper
is a Windows CE 5.0 ARMV4I PE launched by the `zuneslayer` XNA exploit. It
runs read-only by default and can later flash the flat EBoot image.

> **Status:** prepared but not hardware-verified. The upstream Zune 30
> `zuneslayer` template does not launch `nativeapp.exe`; this checkout adds a
> best-effort launcher. The XNA debugger Trace output is the first check.
>
> **Read with:** [boot security](boot-security.md) for the patch
> and flashing rules, and [NOR driver](../src/drivers/nor_flash/README.md) for
> the CFI driver API.

## 1. What you need

### Host

- Windows 7 SP1 VM or physical machine (32-bit is simplest; 64-bit works).
- **Visual Studio 2008 Professional** with C++ and C#. Express C++ does not
  support the CE device platform.
- **Windows CE 5.0 Standard SDK** — provides
  `STANDARDSDK_500 (ARMV4I)`.
- **XNA Game Studio 3.1** — the Zune 30 exploiter is an XNA 3.x `Zune`
  project. Do **not** use XNA 4.0; it dropped Zune support.
- **Zune software 3.x** and a USB-connected Zune 30.
- .NET Framework 3.5 / XNA 3.1 prerequisites as prompted.

**OpenZDK is not required for this path.** The helper only uses
`coredll`/`corelibc`. The prepared project no longer links `zdksystem.lib`
or references OpenZDK include/lib paths.

### Device

- Zune 30 on firmware v3.3 (the exploit offsets are version-specific).
- A full 2 MiB NOR dump once the helper runs.
- A direct TSOP-48 NOR programmer/clip, or JTAG **only if the SJC fuses are
  verified to allow it**. Do not plan on JTAG by default.

## 2. Prepare the project

From the repository root:

```sh
python3 src/tools/prepare_zuneslayer_nativeapp.py
```

This:

- backs up `main.cpp` and `nativeapp.vcproj` as `.orig`
- installs `src/helper/zune30_nor_tool.cpp` as `main.cpp`
- copies `nor_flash.c` and `nor_flash.h`
- adds both files to `nativeapp.vcproj`
- forces `IS_ZUNE_80 = false` in `Program.cs` (Zune 30 offsets)
- recreates the gitignored `exploiter/Content/Content.contentproj`

Target directory:

```text
vendor/zuneslayer/ZuneSD/zuneslayer_kernel/zune30/template/nativeapp/
```

Keep the helper read-only for the first run:

```c
#define DUMP_ONLY      1
#define ALLOW_FLASH    0
#define DUMP_FULL_NOR  0
#define USE_MESSAGEBOX 0
```

`USE_MESSAGEBOX` is not a test signal. `MessageBoxW` may be hidden behind the
full-screen XNA game, may not receive focus, or may block forever. The helper
logs to `nor-tool.log` first and shows at most one optional dialog at the end.

## 3. Build

1. Open:

   ```text
   vendor/zuneslayer/ZuneSD/zuneslayer_kernel/zune30/template/apptemplate.sln
   ```

2. Select `Release|STANDARDSDK_500 (ARMV4I)`.
3. Build `nativeapp`. The post-build event copies `nativeapp.exe` into
   `exploiter/Content/`.
4. Build `exploiter` (the XNA 3.1 Zune game) in Release.
5. Deploy the game to the Zune with the Zune software / XNA deployment,
   or use the Linux `zune-deploy` path below.

### Deploying from Linux with zune-deploy

`zune-deploy` can deploy the app, the ZuneSD XNA runtime and launch it from
Linux over USB-MTPZ:

```text
https://github.com/magicisinthehole/zune-deploy
```

It explicitly supports `Keel` / Zune 30 (`DeviceFamily.Keel`) and ships a
`ZuneSD` runtime container. It is a **deployment** tool, not an XNA compiler;
keep the VS2008 build step.

Build the Deploy Kit from the XNA output folder:

```sh
python3 src/tools/make_zune_deploy_kit.py \
    --build-dir /path/to/exploiter/bin/Zune/Release \
    --out /path/to/zune30-deploy
```

This writes:

```text
zune30-deploy/
├── application.cfg
└── data/
    ├── exploiter.exe
    └── Content/
        └── nativeapp.exe
```

The default GUID starts with `584E07D1`, so the Zune path is normally:

```text
\gametitle\584E07D1\Content\nativeapp.exe
```

Then, in the `zune-deploy` checkout:

```sh
cp docs/.mtpz-data ~/.mtpz-data
zcli deploy --launch --info /path/to/zune30-deploy
```

Notes:

- `zune-deploy` is experimental and has no GitHub releases; build it from
  source (`.NET 10`, CMake, OpenSSL headers).
- Its submodule URL is SSH (`git@github.com:...`). If cloning fails, use:

  ```sh
  git -c url."https://github.com/".insteadOf=git@github.com: \
      clone --recurse-submodules https://github.com/magicisinthehole/zune-deploy.git
  ```

- The deploy kit folder form is supported; `.ccgame` support is still a TODO
  in that project.
- If the app lands under a different `\gametitle\...` path, update
  `SourceDirectory` in `Program.cs` and `CONTENT_DIR` in `main.cpp` to match.
- This path may also deploy the unlocked ZuneSD runtime; test whether it
  removes the need for a separate EDT run.

### Building everything on Linux (experimental)

A Windows 7 Docker image is not practical: Docker on Linux cannot run a
Windows 7 desktop, and Windows containers require a Windows host. You do not
need one for this project anymore.

The C# exploiter builds on Linux against the ZuneSD runtime assemblies, and
the native CE helper builds with the ENLYZE CeGCC image:

```text
ghcr.io/enlyze/windows-ce-build-environment-arm:latest
```

That image is a C/C++ CeGCC toolchain, not XNA. It does not replace the
ZuneSD runtime assemblies for the C# app.

With a `zune-deploy` checkout available:

```sh
DOCKER='sudo docker' src/tools/build_zune30_linux.sh \
    --zune-deploy /path/to/zune-deploy
```

This:

1. runs `prepare_zuneslayer_nativeapp.py`
2. compiles `exploiter.exe` with `csc` against
   `DeployableRuntimes/ZuneSD/{mscorlib,system,system.core}.dll`
3. compiles `nativeapp.exe` with CeGCC
4. writes `build/zune30/deploykit/`

The CeGCC link uses `-Wl,--subsystem,wince` and a small `main()` wrapper in
`src/helper/cegcc_entry.c`, because CeGCC does not provide
`wWinMainCRTStartup`.

Then deploy:

```sh
cp zune-deploy/docs/.mtpz-data ~/.mtpz-data
zcli deploy --launch --info build/zune30/deploykit
```

Caveats:

- This Linux build path is new and **not hardware-verified**.
- The C# assembly is a plain .NET CF executable, not a full XNA package. It
  uses no XNA types, but the Zune runtime may still expect XNA metadata; test.
- The CeGCC native helper uses a different CRT from the MSVC build. If it
  crashes, fall back to the VS2008 build.
- You may still want the Windows VM for XNA debugging and for EDT if the
  ZuneSD runtime deploy does not unlock the device.

### Launcher caveat

Upstream `Program.cs` declares `CreateProcess` and defines the payload path
but never calls it. This checkout adds:

```text
\gametitle\584E07D1\Content\nativeapp.exe
```

via a best-effort `LaunchPayload()` that runs after the WAV1 exploit and
again on the second run. It is **not hardware-verified**. The XNA debugger
Output window should show:

```text
[*] CreateProcess(\gametitle\584E07D1\Content\nativeapp.exe) = 1, LE=...
[*] nativeapp launched, pid=...
```

If those lines do not appear, the native app never ran. A successful XNA
deploy is not proof that the payload ran.

## 4. First run: read-only checks

Run the exploiter under the XNA debugger and watch the Output window first.
The `Trace.WriteLine` lines are independent of MessageBox and tell you
whether the exploit and launch worked.

### Test 1 — exploit, kernel mode and mapping

Expected helper log:

```text
Zune NOR tool starting.
Kernel APIs resolved; SetKMode(TRUE) issued.
NOR mapped at ...
eboot-dump.bin written.
live EBoot first word=0xEA0007FE (raw XIP ARM branch); patch words 0x1A000001 / 0x1A000001
```

If `VirtualCopy failed`, the process is not kernel-privileged. If the first
word is not `0xEA0007FE`, stop: the live image is not the expected flat EBoot
(or the mapping is wrong).

### Test 2 — CFI geometry and NOR ID

The helper does a read-only CFI probe and `nor_flash_read_id()`:

- command set should be AMD/Spansion (`2`)
- total size should be `0x200000` (2 MiB)
- manufacturer/device ID should be plausible for the fitted part
- sector regions should match a 2 MiB boot-sector part

This validates the driver against the real flash without writing.

### Test 3 — register snapshots

The helper writes:

```text
regs-iomuxc.bin
regs-ccm.bin
regs-gpio1.bin
regs-gpio2.bin
regs-gpio3.bin
regs-esdctl.bin
regs-weim.bin
regs-avic.bin
```

Compare them with:

```text
src/platform/zune30/startup-writes.csv
src/platform/zune30/iomuxc.csv
src/platform/zune30/gpio-defaults.csv
```

and the [Tier-0 document](platform-tier0.md). This tells you
whether the live OS uses the same values extracted from `nk.exe`.

### Test 4 — live EBoot identity

Copy `eboot-dump.bin` off the device and run:

```sh
sha256sum eboot-dump.bin firmware/EBoot-flat.bin
python3 src/tools/check_hab.py eboot-dump.bin --compare firmware/EBoot-flat.bin
python3 src/tools/check_iim.py iim-dump.bin
```

Expected:

- 262144 bytes
- first word `0xEA0007FE`
- no HAB IVT/CSF
- stock patch sites at `0x249DC` / `0x25264`
- same SHA-256 as the update-package image if the build matches

If the live dump differs, do **not** flash a patch built for the CAB image.
Use `src/tools/find_patch_sites.py` on the live dump and update the helper's
patch offsets.

## 5. WiFi exfiltration (optional)

The Zune 30 has an 802.11b/g module, and the OS image contains `ws2.dll`,
`afd.dll`, `tcpstk.dll`, `dhcp.dll` and `ndisuio.dll`. The helper can send
the dump files to a host over TCP, which avoids MTP/file-retrieval problems.

This is **opt-in** and **read-only**: it runs after the dumps are written and
does not change NOR.

### Host side

```sh
python3 src/tools/wifi_receive.py --out zune-wifi-dump --port 5555
```

The script accepts one connection, writes each framed file, verifies the
sum32 checksum, and prints the SHA-256 of each file. It can also compare
`eboot-dump.bin` with an expected hash:

```sh
python3 src/tools/wifi_receive.py --out zune-wifi-dump \
    --expect-eboot-sha256 dc92d013187e5e4108b7a1a10fa579069e8709f454fdba15bfab4c1297eecac8
```

### Device side

1. Join the Zune to the same network as the host **before** launching the
   exploit (use the normal Zune Wi-Fi settings).
2. In `main.cpp`, set:

   ```c
   #define USE_WIFI_EXFIL 1
   #define WIFI_EXFIL_HOST "192.168.1.100"  /* the host's LAN IP */
   #define WIFI_EXFIL_PORT 5555
   ```

3. Rebuild and redeploy. The helper sends `eboot-dump.bin`, `iim-dump.bin`,
   the `regs-*.bin` files, an optional `nor-dump.bin`, and finally
   `nor-tool.log`.

The helper keeps the local files too. If the socket fails, it logs
`WiFi exfil: connect failed` and the read-only run still completes.

### Caveats

- The Zune must already be associated and have an IP address. If the Wi-Fi
  module is asleep, `connect` may fail; keep the device awake and associated.
- The XNA game may run with a restricted token. The kernel exploit usually
  clears that, but if `WSAStartup`/`socket` is refused, use the file log or
  the `ndisuio.dll` raw-frame fallback instead.
- The protocol is plain TCP with no encryption. Use a trusted network.
- This path is **not hardware-verified** here.

## 6. Getting the files off the device

The helper writes to its own directory first, then `\Hard Disk2`,
`\My Documents`, `\Temp`, `\`. The stock Zune 30 exposes media through MTP,
not a normal filesystem. Depending on the firmware/shell, the content
directory may or may not be visible through MTP.

Options, in order of convenience:

1. **Zune software / MTP browser** — try to browse the app/content directory
   or `\Hard Disk2`.
2. **UART1** — debug UART at `0x43F90000`; use the test pads or `COM1:` if
   available.
3. **Second-stage transfer app** — push the dump over USB/serial or copy it
   to a host-readable location.
4. **JTAG (only if verified)** — read SDRAM/NOR after the dump is written.
   Do not assume JTAG is enabled.

Do not enable flashing until the dump is retrieved, verified, and a recovery
path is available.

## 7. Flash run

Only after tests 1–4 pass and the recovery path is confirmed.

1. Set:

   ```c
   #define DUMP_ONLY   0
   #define ALLOW_FLASH 1
   ```

2. Put the patched **flat** image in the helper's search path as
   `EBoot-patched-flat.bin`. Do not use a B000FF file.
3. Rebuild and redeploy.
4. The helper validates:
   - payload size `0x40000`
   - first word `0xEA0007FE`
   - `cmp r0,#0` before both branches
   - both patch words `0xEA000001`
   - payload byte-identical to the live EBoot **except** at the two patch
     sites
5. It writes a second backup, erases the whole 256 KiB EBoot region with
   `nor_flash_erase_range()`, programs, and verifies the whole range.
6. Reboot only after the success message. Keep a direct NOR programmer/clip
   available. JTAG is only an option if the SJC fuses have been verified.

The flash path will refuse a payload from a different firmware build. That is
intentional.

## 8. Known issues and troubleshooting

| Symptom | Meaning / next step |
| :--- | :--- |
| No `[*]` Trace lines | XNA game did not run or debugging is not attached. |
| `CreateProcess(...) = 0` | Launcher failed; the native app never ran. Check the payload path and kernel-privileged state. |
| `VirtualCopy failed` | The process is not kernel-privileged or the physical mapping is refused. |
| `live EBoot first word=0x30303042` | The dump starts with `B000FF`; this is a wrapper, not the NOR boot image. Stop. |
| `live EBoot first word=0x????????` (other) | Wrong mapping, wrong address, or unexpected image. Stop. |
| CFI init fails | Wrong mapping, cached mapping, or the NOR is not in AMD command mode. |
| MessageBox does not appear | Expected on the Pyxis shell; use `nor-tool.log` and Trace. |
| Files not visible over MTP | Use WiFi exfiltration, UART1 or a second-stage transfer app. |
| `WiFi exfil: connect failed` | Zune not associated, wrong host IP/port, firewall, or the app lacks network access. |
| Flash refused: payload differs | The patched image is from a different build. Patch the live dump instead. |

## 9. Linux-native build note

The original `nativeapp.vcproj` is MSVC/CE-specific. On Linux you can try
`cegcc` (`arm-mingw32ce-gcc`) or a cegcc container, but that path is not
verified here:

```sh
# example only; verify the cegcc linker options for your version
arm-mingw32ce-gcc -O2 -D_UNICODE -DUNICODE -D_WIN32_WCE=0x500 -DWINCE \
    -mwindows -o nativeapp.exe main.cpp nor_flash.c -lcoredll
```

The safe first build is still VS2008 + CE 5.0 SDK + XNA 3.1 on Windows.

## 10. Target reminder

The Rockbox USB target is **mass storage (UMS)**, not MTP. MTP is only
relevant for retrieving files from the stock Zune OS; it is not part of the
Rockbox design.
