#!/usr/bin/env python3
"""
prepare_zuneslayer_nativeapp.py - install the Zune 30 NOR test app into the
cloned zuneslayer Zune 30 nativeapp project.

It:
  * backs up the existing main.cpp and nativeapp.vcproj
  * copies src/helper/zune30_nor_tool.cpp -> main.cpp
  * copies nor_flash.c / nor_flash.h next to it
  * copies wifi_exfil.c / wifi_exfil.h next to it
  * adds those files to nativeapp.vcproj
  * forces IS_ZUNE_80 = false for the Zune 30 exploit offsets
  * recreates the gitignored exploiter/Content/Content.contentproj

Usage:
    python3 src/tools/prepare_zuneslayer_nativeapp.py
    python3 src/tools/prepare_zuneslayer_nativeapp.py --nativeapp path/to/nativeapp
"""

from __future__ import annotations

import argparse
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
DEFAULT_NATIVEAPP = (
    ROOT / "vendor" / "zuneslayer" / "ZuneSD" / "zuneslayer_kernel" / "zune30"
    / "template" / "nativeapp"
)


def patch_vcproj(path: Path) -> None:
    text = path.read_text(encoding="latin-1")
    if "nor_flash.c" not in text:
        # Insert after the main.cpp File element.
        needle = (
            '<File\r\n'
            '\t\t\t\tRelativePath=".\\main.cpp"\r\n'
            '\t\t\t\t>\r\n'
            '\t\t\t</File>'
        )
        if needle not in text:
            # Tolerate LF-only checkout.
            needle = needle.replace("\r\n", "\n")
        if needle not in text:
            raise SystemExit("could not find main.cpp entry in nativeapp.vcproj")
        insert = needle + (
            '\r\n\t\t\t<File\r\n'
            '\t\t\t\tRelativePath=".\\nor_flash.c"\r\n'
            '\t\t\t\t>\r\n'
            '\t\t\t</File>'
        )
        if "\r\n" not in needle:
            insert = insert.replace("\r\n", "\n")
        text = text.replace(needle, insert, 1)

    if "wifi_exfil.c" not in text:
        needle = (
            '\t\t\t<File\r\n'
            '\t\t\t\tRelativePath=".\\nor_flash.c"\r\n'
            '\t\t\t\t>\r\n'
            '\t\t\t</File>'
        )
        if needle not in text:
            needle = needle.replace("\r\n", "\n")
        if needle not in text:
            raise SystemExit("could not find nor_flash.c entry in nativeapp.vcproj")
        insert = needle + (
            '\r\n\t\t\t<File\r\n'
            '\t\t\t\tRelativePath=".\\wifi_exfil.c"\r\n'
            '\t\t\t\t>\r\n'
            '\t\t\t</File>'
        )
        if "\r\n" not in needle:
            insert = insert.replace("\r\n", "\n")
        text = text.replace(needle, insert, 1)

    if "nor_flash.h" not in text:
        marker = (
            '\t\t<Filter\r\n'
            '\t\t\tName="Header Files"\r\n'
            '\t\t\tFilter="h;hpp;hxx;hm;inl;inc;xsd"\r\n'
            '\t\t\tUniqueIdentifier="{93995380-89BD-4b04-88EB-625FBE52EBFB}"\r\n'
            '\t\t\t>\r\n'
        )
        if marker not in text:
            marker = marker.replace("\r\n", "\n")
        if marker not in text:
            raise SystemExit("could not find Header Files filter in nativeapp.vcproj")
        header = (
            '\t\t\t<File\r\n'
            '\t\t\t\tRelativePath=".\\nor_flash.h"\r\n'
            '\t\t\t\t>\r\n'
            '\t\t\t</File>\r\n'
        )
        if "\r\n" not in marker:
            header = header.replace("\r\n", "\n")
        text = text.replace(marker, marker + header, 1)

    if "wifi_exfil.h" not in text:
        needle = (
            '\t\t\t<File\r\n'
            '\t\t\t\tRelativePath=".\\nor_flash.h"\r\n'
            '\t\t\t\t>\r\n'
            '\t\t\t</File>'
        )
        if needle not in text:
            needle = needle.replace("\r\n", "\n")
        if needle not in text:
            raise SystemExit("could not find nor_flash.h entry in nativeapp.vcproj")
        insert = needle + (
            '\r\n\t\t\t<File\r\n'
            '\t\t\t\tRelativePath=".\\wifi_exfil.h"\r\n'
            '\t\t\t\t>\r\n'
            '\t\t\t</File>'
        )
        if "\r\n" not in needle:
            insert = insert.replace("\r\n", "\n")
        text = text.replace(needle, insert, 1)

    # Our app uses only coredll; it does not need OpenZDK's zdksystem.lib
    # or the OpenZDK include/lib paths.  This lets the Zune 30 nativeapp
    # build with just VS2008 + the Windows CE 5.0 Standard SDK.
    text = text.replace("coredll.lib corelibc.lib zdksystem.lib $(NOINHERIT)",
                        "coredll.lib corelibc.lib $(NOINHERIT)")
    text = text.replace(
        'AdditionalIncludeDirectories="&quot;C:\\Program Files (x86)\\Windows CE Tools\\wce600\\OpenZDK\\Include\\Armv4i&quot;"',
        'AdditionalIncludeDirectories=""')
    text = text.replace(
        'AdditionalLibraryDirectories="&quot;C:\\Program Files (x86)\\Windows CE Tools\\wce600\\OpenZDK\\Lib\\ARMV4I&quot;"',
        'AdditionalLibraryDirectories=""')
    path.write_text(text, encoding="latin-1")


CONTENT_PROJ = """<Project DefaultTargets="Build" xmlns="http://schemas.microsoft.com/developer/msbuild/2003" ToolsVersion="3.5">
  <PropertyGroup>
    <ProjectGuid>070a7e77-e5da-4170-9dfc-f45db5d98b4f</ProjectGuid>
    <ProjectTypeGuids>{96E2B04D-8817-42c6-938A-82C39BA4D311};{FAE04EC0-301F-11D3-BF4B-00C04F79EFBC}</ProjectTypeGuids>
    <Configuration Condition=" '$(Configuration)' == '' ">Debug</Configuration>
    <Platform Condition=" '$(Platform)' == '' ">Zune</Platform>
    <OutputType>Library</OutputType>
    <AppDesignerFolder>Properties</AppDesignerFolder>
    <TargetFrameworkVersion>v3.5</TargetFrameworkVersion>
    <XnaFrameworkVersion>v3.1</XnaFrameworkVersion>
    <PlatformTarget>x86</PlatformTarget>
    <OutputPath>bin\\$(Platform)\\$(Configuration)</OutputPath>
  </PropertyGroup>
  <PropertyGroup Condition=" '$(Configuration)|$(Platform)' == 'Debug|Zune' ">
    <XnaPlatform>Zune</XnaPlatform>
  </PropertyGroup>
  <PropertyGroup Condition=" '$(Configuration)|$(Platform)' == 'Release|Zune' ">
    <XnaPlatform>Zune</XnaPlatform>
  </PropertyGroup>
  <ItemGroup>
    <None Include="nativeapp.exe">
      <Name>nativeapp</Name>
      <CopyToOutputDirectory>Always</CopyToOutputDirectory>
    </None>
  </ItemGroup>
  <ItemGroup>
    <Reference Include="Microsoft.Xna.Framework.Content.Pipeline.AudioImporters, Version=3.1.0.0, Culture=neutral, PublicKeyToken=6d5c3888ef60e27d" />
    <Reference Include="Microsoft.Xna.Framework.Content.Pipeline.EffectImporter, Version=3.1.0.0, Culture=neutral, PublicKeyToken=6d5c3888ef60e27d" />
    <Reference Include="Microsoft.Xna.Framework.Content.Pipeline.FBXImporter, Version=3.1.0.0, Culture=neutral, PublicKeyToken=6d5c3888ef60e27d" />
    <Reference Include="Microsoft.Xna.Framework.Content.Pipeline.TextureImporter, Version=3.1.0.0, Culture=neutral, PublicKeyToken=6d5c3888ef60e27d" />
    <Reference Include="Microsoft.Xna.Framework.Content.Pipeline.VideoImporters, Version=3.1.0.0, Culture=neutral, PublicKeyToken=6d5c3888ef60e27d" />
    <Reference Include="Microsoft.Xna.Framework.Content.Pipeline.XImporter, Version=3.1.0.0, Culture=neutral, PublicKeyToken=6d5c3888ef60e27d" />
  </ItemGroup>
  <Import Project="$(MSBuildExtensionsPath)\\Microsoft\\XNA Game Studio\\$(XnaFrameworkVersion)\\Microsoft.Xna.GameStudio.ContentPipeline.targets" />
</Project>
"""


def ensure_content_project(template: Path) -> None:
    """The XNA Content project is gitignored upstream, so recreate it.

    nativeapp.vcproj copies nativeapp.exe into exploiter/Content, and the
    Content project includes that exe as a copied None item.  Without this
    file the exploiter project cannot build/deploy its nested content.
    """
    content = template / "exploiter" / "Content"
    content.mkdir(parents=True, exist_ok=True)
    proj = content / "Content.contentproj"
    if not proj.exists():
        proj.write_text(CONTENT_PROJ, encoding="utf-8-sig")
        print(f"[+] created {proj}")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--nativeapp", type=Path, default=DEFAULT_NATIVEAPP)
    args = ap.parse_args()

    native = args.nativeapp
    if not native.exists():
        print(f"[-] nativeapp project not found: {native}", file=sys.stderr)
        return 1

    ensure_content_project(native.parent)

    app_src = ROOT / "src" / "helper" / "zune30_nor_tool.cpp"
    drv_c = ROOT / "src" / "drivers" / "nor_flash" / "nor_flash.c"
    drv_h = ROOT / "src" / "drivers" / "nor_flash" / "nor_flash.h"
    wifi_c = ROOT / "src" / "helper" / "wifi_exfil.c"
    wifi_h = ROOT / "src" / "helper" / "wifi_exfil.h"
    for p in (app_src, drv_c, drv_h, wifi_c, wifi_h):
        if not p.exists():
            print(f"[-] missing source: {p}", file=sys.stderr)
            return 1

    # Back up user work once.
    main_cpp = native / "main.cpp"
    vcproj = native / "nativeapp.vcproj"
    if main_cpp.exists() and not (native / "main.cpp.orig").exists():
        shutil.copy2(main_cpp, native / "main.cpp.orig")
    if vcproj.exists() and not (native / "nativeapp.vcproj.orig").exists():
        shutil.copy2(vcproj, native / "nativeapp.vcproj.orig")

    shutil.copy2(app_src, main_cpp)
    shutil.copy2(drv_c, native / "nor_flash.c")
    shutil.copy2(drv_h, native / "nor_flash.h")
    shutil.copy2(wifi_c, native / "wifi_exfil.c")
    shutil.copy2(wifi_h, native / "wifi_exfil.h")
    patch_vcproj(vcproj)

    # The stock Zune30 template in this clone defaults IS_ZUNE_80=true,
    # which selects the Zune 80 (draco) exploit offsets.  Force Zune 30.
    prog = native.parent / "exploiter" / "Program.cs"
    if prog.exists():
        if not (prog.parent / "Program.cs.orig").exists():
            shutil.copy2(prog, prog.parent / "Program.cs.orig")
        text = prog.read_text(encoding="utf-8-sig", errors="replace")
        text = text.replace("static bool IS_ZUNE_80 = true;",
                            "static bool IS_ZUNE_80 = false;")
        text = text.replace("static bool IS_ZUNE_80 = false;",
                            "static bool IS_ZUNE_80 = false;")
        prog.write_text(text, encoding="utf-8-sig")
        print(f"[+] forced Zune 30 offsets in {prog}")

    print(f"[+] installed test app into {native}")
    print("[+] main.cpp.orig / nativeapp.vcproj.orig kept as backups")
    print()
    print("Next: build Release|STANDARDSDK_500 (ARMV4I) in Visual Studio 2008,")
    print("      then deploy the XNA exploiter.  The app defaults to")
    print("      DUMP_ONLY=1 / ALLOW_FLASH=0, so the first run is read-only.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
