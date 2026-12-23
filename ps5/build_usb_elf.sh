#!/usr/bin/env bash
# Builds the companion PS5 Payload Manager ELF configured to auto-detect and run
# directly from an external USB/SSD drive (/mnt/usb0..7/pldmgr) instead of
# internal /data/pldmgr — with zero edits to the upstream/ submodule.

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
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

echo "=== 3. Compiling PS5 USB ELF (auto-detects /mnt/usb0..7/pldmgr) ==="
docker run --rm --network=none \
    -w /upstream \
    -e OUT_NAME="$(basename "$OUT_ELF")" \
    -v "$REPO_ROOT/upstream:/upstream:ro" \
    -v "$REPO_ROOT/host:/host:ro" \
    -v "$REPO_ROOT/ps5:/ps5:ro" \
    -v "$ASSETS_DIR:/assets:ro" \
    -v "$(dirname "$OUT_ELF"):/out" \
    "$SDK_IMAGE" bash -euo pipefail -c '
        SDK=/opt/ps5-payload-sdk
        TARGET=$SDK/target
        CC=$SDK/bin/prospero-clang
        STRIP=$SDK/bin/prospero-strip

        # Replace the 4 compile-time string-literal concatenations on
        # PAYLOADS_STORAGE_DIR in ephemeral copies so /upstream stays untouched
        # and pldmgr-usb.elf can resolve /mnt/usb0..7/pldmgr dynamically at startup.
        mkdir -p /tmp/usb_src
        cp /upstream/src/repository.c /tmp/usb_src/repository.c
        cp /upstream/src/slot.c /tmp/usb_src/slot.c

        sed -i \
            -e "s|PAYLOADS_STORAGE_DIR \"/pldmgr\"|pldmgr_usb_self_update_dir|g" \
            /tmp/usb_src/repository.c
        sed -i \
            -e "s|PAYLOADS_STORAGE_DIR \"/\"|pldmgr_usb_payloads_slash|g" \
            -e "s|PAYLOADS_STORAGE_DIR \"/.layout\"|pldmgr_usb_layout_marker|g" \
            -e "s|PAYLOADS_STORAGE_DIR \"/.legacy_paths.json\"|pldmgr_usb_legacy_map|g" \
            /tmp/usb_src/slot.c

        grep -q "pldmgr_usb_self_update_dir" /tmp/usb_src/repository.c
        grep -q "pldmgr_usb_payloads_slash" /tmp/usb_src/slot.c
        grep -q "pldmgr_usb_layout_marker" /tmp/usb_src/slot.c
        grep -q "pldmgr_usb_legacy_map" /tmp/usb_src/slot.c

        SRCS=$(find /upstream/src -maxdepth 1 -name "*.c" ! -name "repository.c" ! -name "slot.c" | sort)
        $CC -Os -Wall -ffunction-sections -fdata-sections \
            -I/host/include -I/assets -I/upstream/include -I$TARGET/include \
            -DPLDMGR_USB_DYNAMIC_ROOT=1 \
            -Wl,--gc-sections -Wl,--wrap=getaddrinfo \
            -o "/out/${OUT_NAME}" \
            $SRCS \
            /tmp/usb_src/repository.c \
            /tmp/usb_src/slot.c \
            /ps5/usb_storage.c \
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
