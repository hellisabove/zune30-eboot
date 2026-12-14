#!/usr/bin/env bash
#
# build_zune30_linux.sh - build the Zune 30 exploiter + native helper on
# Linux and assemble a Deploy Kit for zune-deploy.
#
# Requirements:
#   - .NET SDK (for csc)
#   - Docker with access to ghcr.io/enlyze/windows-ce-build-environment-arm
#   - a zune-deploy checkout (for the ZuneSD runtime assemblies)
#
# Usage:
#   src/tools/build_zune30_linux.sh --zune-deploy ../zune-deploy
#
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
ZUNE_DEPLOY="${ZUNE_DEPLOY:-$ROOT/../zune-deploy}"
OUT_DIR="${ROOT}/build/zune30"
DOCKER="${DOCKER:-docker}"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --zune-deploy) ZUNE_DEPLOY="$2"; shift 2 ;;
        --out) OUT_DIR="$2"; shift 2 ;;
        -h|--help) sed -n '2,18p' "$0"; exit 0 ;;
        *) echo "unknown arg: $1" >&2; exit 2 ;;
    esac
done

mkdir -p "$OUT_DIR"

echo "[*] preparing nativeapp project"
python3 "$ROOT/src/tools/prepare_zuneslayer_nativeapp.py"

echo "[*] building C# exploiter"
ZUNE_DEPLOY="$ZUNE_DEPLOY" "$ROOT/src/tools/build_exploiter_linux.sh" \
    --zune-deploy "$ZUNE_DEPLOY" \
    --out "$OUT_DIR/exploiter.exe"

echo "[*] building CE nativeapp with CeGCC"
DOCKER="$DOCKER" "$ROOT/src/tools/build_nativeapp_cegcc.sh" \
    --out "$OUT_DIR/nativeapp.exe"

STAGE="$OUT_DIR/stage"
rm -rf "$STAGE"
mkdir -p "$STAGE/Content"
cp "$OUT_DIR/exploiter.exe" "$STAGE/exploiter.exe"
cp "$OUT_DIR/nativeapp.exe" "$STAGE/Content/nativeapp.exe"

KIT="$OUT_DIR/deploykit"
rm -rf "$KIT"
python3 "$ROOT/src/tools/make_zune_deploy_kit.py" \
    --build-dir "$STAGE" \
    --out "$KIT"

echo
echo "[+] Deploy Kit: $KIT"
echo "    Deploy with:"
echo "      zcli deploy --launch --info $KIT"
