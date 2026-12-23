#!/usr/bin/env bash
# Builds the companion PS5 Payload Manager ELF configured to store and run
# everything directly from an external USB/SSD drive (/mnt/usb0/pldmgr) instead
# of internal /data/pldmgr — with zero edits to the upstream/ submodule.

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
USB_DATA_DIR="${USB_DATA_DIR:-/mnt/usb0/pldmgr}"
OUT_ELF="${OUT_ELF:-$REPO_ROOT/dist/pldmgr-usb.elf}"
SDK_IMAGE="${SDK_IMAGE:-ps5-payload-sdk-pldmgr}"
ASSETS_DIR="$REPO_ROOT/build/ps5_usb_assets"

mkdir -p "$(dirname "$OUT_ELF")" "$ASSETS_DIR"

echo "=== 1. Generating embedded frontend & CA headers ==="
python3 "$REPO_ROOT/tools/build_assets.py" \
    --upstream "$REPO_ROOT/upstream" \
    --out-dir "$ASSETS_DIR" \
    --variant "USB"

echo "=== 2. Ensuring PS5 SDK Docker image ($SDK_IMAGE) exists ==="
if ! docker image inspect "$SDK_IMAGE" >/dev/null 2>&1; then
    docker build -t "$SDK_IMAGE" -f "$REPO_ROOT/upstream/Dockerfile.sdk" "$REPO_ROOT/upstream"
fi

echo "=== 3. Compiling PS5 USB ELF (BASE_DATA_DIR=$USB_DATA_DIR) ==="
docker run --rm --network=none \
    -w /upstream \
    -e USB_DATA_DIR="$USB_DATA_DIR" \
    -e OUT_NAME="$(basename "$OUT_ELF")" \
    -v "$REPO_ROOT/upstream:/upstream:ro" \
    -v "$REPO_ROOT/host:/host:ro" \
    -v "$ASSETS_DIR:/assets:ro" \
    -v "$(dirname "$OUT_ELF"):/out" \
    "$SDK_IMAGE" bash -euo pipefail -c '
        SDK=/opt/ps5-payload-sdk
        TARGET=$SDK/target
        CC=$SDK/bin/prospero-clang
        STRIP=$SDK/bin/prospero-strip

        # Compile every upstream source file untouched, with /host/include shadowing pldmgr.h
        SRCS=$(find /upstream/src -maxdepth 1 -name "*.c" | sort)
        $CC -Os -Wall -ffunction-sections -fdata-sections \
            -I/host/include -I/assets -I/upstream/include -I$TARGET/include \
            -DPLDMGR_DATA_DIR_STR="\"${USB_DATA_DIR}\"" \
            -Wl,--gc-sections -Wl,--wrap=getaddrinfo \
            -o "/out/${OUT_NAME}" \
            $SRCS \
            $TARGET/lib/libcurl.a \
            $TARGET/lib/libmbedtls.a \
            $TARGET/lib/libmbedx509.a \
            $TARGET/lib/libmbedcrypto.a \
            $TARGET/lib/libmicrohttpd.a \
            -L$TARGET/lib -lpthread \
            -lSceNetCtl -lSceUserService -lSceSystemService \
            -lSceAppInstUtil -lSceHttp2 -lSceSsl -lSceNet

        $STRIP "/out/${OUT_NAME}"
    '

echo "Built PS5 USB ELF: $OUT_ELF"
