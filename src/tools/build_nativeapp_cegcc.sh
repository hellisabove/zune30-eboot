#!/usr/bin/env bash
#
# build_nativeapp_cegcc.sh - build the Zune 30 CE native helper with CeGCC.
#
# Uses the public ENLYZE CeGCC image:
#   ghcr.io/enlyze/windows-ce-build-environment-arm:latest
#
# The source must be the prepared nativeapp folder (main.cpp, nor_flash.c/h,
# wifi_exfil.c/h).  Run src/tools/prepare_zuneslayer_nativeapp.py first.
#
# Usage:
#   src/tools/build_nativeapp_cegcc.sh \
#       --out build/zune30/nativeapp.exe
#
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SRC_DIR="${ROOT}/vendor/zuneslayer/ZuneSD/zuneslayer_kernel/zune30/template/nativeapp"
ENTRY="${ROOT}/src/helper/cegcc_entry.c"
OUT="${ROOT}/build/zune30/nativeapp.exe"
IMAGE="ghcr.io/enlyze/windows-ce-build-environment-arm:latest"
DOCKER="${DOCKER:-docker}"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --source) SRC_DIR="$2"; shift 2 ;;
        --out) OUT="$2"; shift 2 ;;
        --image) IMAGE="$2"; shift 2 ;;
        -h|--help) sed -n '2,20p' "$0"; exit 0 ;;
        *) echo "unknown arg: $1" >&2; exit 2 ;;
    esac
done

for f in main.cpp nor_flash.c nor_flash.h wifi_exfil.c wifi_exfil.h; do
    if [[ ! -f "$SRC_DIR/$f" ]]; then
        echo "[-] missing $SRC_DIR/$f" >&2
        echo "    run src/tools/prepare_zuneslayer_nativeapp.py first" >&2
        exit 1
    fi
done
if [[ ! -f "$ENTRY" ]]; then
    echo "[-] missing entry wrapper: $ENTRY" >&2
    exit 1
fi

mkdir -p "$(dirname "$OUT")"

SRC_REL="${SRC_DIR#"$ROOT"/}"
ENTRY_REL="${ENTRY#"$ROOT"/}"
OUT_REL="${OUT#"$ROOT"/}"

if ! $DOCKER info >/dev/null 2>&1; then
    echo "[-] Docker is not accessible as '$DOCKER'." >&2
    echo "    Try: DOCKER='sudo docker' $0 $*" >&2
    exit 1
fi

$DOCKER run --rm \
    --user "$(id -u):$(id -g)" \
    -e HOME=/tmp \
    -v "$ROOT:/work" \
    -w "/work/$SRC_REL" \
    "$IMAGE" \
    bash -lc '
set -e
export PATH=/opt/cegcc-arm/bin:$PATH
CFLAGS="-O2 -D_UNICODE -DUNICODE -D_WIN32_WCE=0x500 -DWINCE"
arm-mingw32ce-gcc $CFLAGS -c /work/'"$ENTRY_REL"' -o /tmp/cegcc_entry.o
arm-mingw32ce-gcc $CFLAGS -c nor_flash.c -o /tmp/nor_flash.o
arm-mingw32ce-gcc $CFLAGS -c wifi_exfil.c -o /tmp/wifi_exfil.o
arm-mingw32ce-g++ $CFLAGS -fno-exceptions -fno-rtti -c main.cpp -o /tmp/main.o
arm-mingw32ce-g++ -o /tmp/nativeapp.exe \
    /tmp/cegcc_entry.o /tmp/main.o /tmp/nor_flash.o /tmp/wifi_exfil.o \
    -lcoredll -Wl,--subsystem,wince
cp /tmp/nativeapp.exe /work/'"$OUT_REL"'
'

echo "[+] wrote $OUT"
