# Linux-only build and deploy

Build and deploy the Zune 30 helper from Linux without VS2008.

> **Status:** build verified on Linux; device deployment not hardware-verified.
>
> **Read with:** [device testing](device-testing.md),
> [NOR layout](nor-layout.md).

## 1. Why not Windows 7 in Docker?

- Docker on Linux cannot run a Windows 7 desktop.
- Windows containers require a Windows host.
- Windows 7 base images are not available for modern Windows containers.
- GUI apps such as VS2008 are not supported in Windows containers.

Use a VM only if you need the XNA debugger or the VS2008 GUI.

## 2. Components

| Part | Tool |
| :--- | :--- |
| C# `exploiter.exe` | .NET SDK `csc` + ZuneSD runtime assemblies |
| C++ `nativeapp.exe` | ENLYZE CeGCC Docker image |
| Deploy Kit | `src/tools/make_zune_deploy_kit.py` |
| Deployment | `zune-deploy` (`zcli`) |

### C# runtime assemblies

From a `zune-deploy` checkout:

```text
src/ZuneDeploy.CLI/Assets/DeployableRuntimes/ZuneSD/
    mscorlib.dll
    system.dll
    system.core.dll
```

`exploiter.exe` uses no XNA types, so it compiles with `csc` and
`-nostdlib+` against those assemblies.

### CeGCC image

```text
ghcr.io/enlyze/windows-ce-build-environment-arm:latest
```

The image name needs the `-arm` suffix. It is CeGCC 9.3.0 for C/C++, not XNA.

## 3. Build

```sh
DOCKER='sudo docker' src/tools/build_zune30_linux.sh \
    --zune-deploy /path/to/zune-deploy
```

Output:

```text
build/zune30/exploiter.exe
build/zune30/nativeapp.exe
build/zune30/deploykit/
```

The native link uses:

```text
-Wl,--subsystem,wince -lcoredll
```

and `src/helper/cegcc_entry.c`, because CeGCC does not
provide `wWinMainCRTStartup`.

## 4. Deploy

```sh
cp zune-deploy/docs/.mtpz-data ~/.mtpz-data
zcli deploy --launch --info build/zune30/deploykit
```

The Deploy Kit GUID starts with `584E07D1` by default. The exploit also
searches `\gametitle\*\Content\nativeapp.exe` at runtime.

## 5. Caveats

- C# assembly is plain .NET CF, not an XNA Game Studio package. It uses no
  XNA types, but the Zune runtime may still expect XNA metadata.
- CeGCC nativehelper uses a different CRT from MSVC.
- `zune-deploy` is experimental, no releases; build from source.
- Submodule URL is SSH. Use:

  ```sh
  git -c url."https://github.com/".insteadOf=git@github.com: \
      clone --recurse-submodules https://github.com/magicisinthehole/zune-deploy.git
  ```

- `.mtpz-data` comes from `zune-deploy/docs/`.
- Keep Zune software closed while `zcli` talks to the device.
- Not hardware-verified.

## 6. Windows fallback

If Linux build or deploy fails, use the VS2008 path in
[device testing](device-testing.md).
