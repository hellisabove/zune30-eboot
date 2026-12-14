#!/usr/bin/env python3
"""
make_zune_deploy_kit.py - turn a built Zune 30 XNA output folder into a
Deploy Kit folder for zune-deploy (https://github.com/magicisinthehole/zune-deploy).

The Zune 30 exploit expects the native helper at:

    \\gametitle\\584E07D1\\Content\\nativeapp.exe

so the default container GUID starts with 584E07D1.  Change it only if you
also change SourceDirectory / CONTENT_DIR in the exploit and native helper.

Usage:
    python3 src/tools/make_zune_deploy_kit.py \
        --build-dir /path/to/bin/Zune/Release \
        --out /path/to/zune30-deploy

Then, from the zune-deploy checkout:

    cp docs/.mtpz-data ~/.mtpz-data
    ./build/zcli.AppImage deploy --launch --info /path/to/zune30-deploy

Building the XNA app and nativeapp still requires VS2008 + CE 5.0 SDK.
"""

from __future__ import annotations

import argparse
import shutil
from pathlib import Path

DEFAULT_GUID = "584E07D1-0000-0000-0000-000000000001"
DEFAULT_NAME = "ZuneSlayer"


def find_exec(build_dir: Path, requested: str | None) -> Path:
    if requested:
        p = build_dir / requested
        if not p.exists():
            raise SystemExit(f"requested entry point not found: {p}")
        return p

    candidates = sorted(build_dir.glob("*.exe"))
    if not candidates:
        raise SystemExit(f"no .exe found in {build_dir}")
    if len(candidates) > 1:
        names = ", ".join(p.name for p in candidates)
        raise SystemExit(
            f"multiple .exe files found ({names}); pass --exec"
        )
    return candidates[0]


def copy_tree(src: Path, dst: Path) -> None:
    ignore = shutil.ignore_patterns(
        "*.pdb", "*.vshost.*", "*.cache", "*.obj", "*.tlog", "*.log"
    )
    shutil.copytree(src, dst, ignore=ignore)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-dir", type=Path, required=True,
                    help="XNA app output folder (bin\\Zune\\Release)")
    ap.add_argument("--out", type=Path, required=True,
                    help="Deploy Kit output folder")
    ap.add_argument("--guid", default=DEFAULT_GUID,
                    help=f"app container GUID (default {DEFAULT_GUID})")
    ap.add_argument("--name", default=DEFAULT_NAME,
                    help=f"app display name (default {DEFAULT_NAME})")
    ap.add_argument("--exec", default=None,
                    help="entry point .exe relative to --build-dir")
    args = ap.parse_args()

    build_dir = args.build_dir.resolve()
    out = args.out.resolve()

    if not build_dir.is_dir():
        raise SystemExit(f"build dir not found: {build_dir}")
    if out.exists():
        raise SystemExit(f"output already exists; remove it first: {out}")

    exec_path = find_exec(build_dir, args.exec)
    exec_name = exec_path.name

    data = out / "data"
    copy_tree(build_dir, data)

    # The exploit hard-codes \gametitle\584E07D1\Content\nativeapp.exe.
    content = data / "Content"
    native_in_content = content / "nativeapp.exe"
    native_at_root = data / "nativeapp.exe"
    if not native_in_content.exists():
        content.mkdir(parents=True, exist_ok=True)
        if native_at_root.exists():
            shutil.copy2(native_at_root, native_in_content)
            print(f"[+] copied nativeapp.exe into {content}")
        else:
            print("[!] nativeapp.exe not found in the build output")
            print("    expected either Content\\nativeapp.exe or nativeapp.exe")
            print("    the exploit will not be able to launch the native helper")

    cfg = out / "application.cfg"
    cfg.write_text(
        "# Zune 30 Deploy Kit for zune-deploy\n"
        f"name: {args.name}\n"
        f"guid: {{{args.guid}}}\n"
        "src: data\n"
        f"exec: {exec_name}\n"
        "compatibility: sd\n"
        "description: Zune 30 NOR helper / dumper\n",
        encoding="utf-8",
    )

    print(f"[+] wrote {cfg}")
    print(f"[+] app files: {data}")
    print()
    print("Next, in the zune-deploy checkout:")
    print("  cp docs/.mtpz-data ~/.mtpz-data")
    print(f"  zcli deploy --launch --info {out}")
    print()
    print("The GUID starts with 584E07D1 so the app path is normally")
    print(r"  \gametitle\584E07D1\Content\nativeapp.exe")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
