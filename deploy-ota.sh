#!/usr/bin/env bash
# From WSL: bash deploy-ota.sh [--build-only]

set -eo pipefail

if (( $# > 1 )) || [[ $# == 1 && $1 != --build-only ]]; then
    echo "Usage: bash deploy-ota.sh [--build-only]" >&2
    exit 2
fi

# Project configuration
repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
board="root@${BOARD_IP:-10.0.0.189}"
build_dir="$repo/build"
executable="$build_dir/ota-debug"
source_file="$repo/CA35/Core/Src/OTA.c"

mkdir -p "$build_dir"

echo "===== BUILDING OTA DEBUG ====="

(
    source "$HOME/stm32mp-sdk-v6.1/environment-setup-cortexa35-ostl-linux"

    $CC $CPPFLAGS $CFLAGS \
        -O0 \
        -g3 \
        -Wall \
        -fno-omit-frame-pointer \
        "$source_file" \
        $LDFLAGS \
        -lsocketcan \
        -lcrypto \
        -o "$executable"
)

echo "===== BUILD SUCCESSFUL ====="

file "$executable"
ls -lh "$executable"

# Calculate local checksum
digest=$(sha256sum "$executable" | cut -d ' ' -f1)

echo "Local SHA256: $digest"

# Exit here if only compiling
if [[ ${1:-} == --build-only ]]; then
    echo "Build-only mode. Skipping deployment."
    exit 0
fi

echo "===== DEPLOYING TO $board ====="

# Upload, verify checksum and atomically replace executable
ssh -T "$board" "expected=$digest;"'
    set -e

    cd /root/FOTA
    test ! -d ota-debug

    stage=$(mktemp .ota-debug.XXXXXX)

    trap '\''rm -f "$stage"'\'' EXIT

    cat > "$stage"

    actual=$(sha256sum "$stage")
    actual=${actual%% *}

    echo "Remote SHA256: $actual"

    if [ "$actual" != "$expected" ]; then
        echo "ERROR: Upload checksum mismatch" >&2
        exit 1
    fi

    echo "Checksum verified successfully"

    chmod 755 "$stage"
    mv -f "$stage" ota-debug

    sync

    echo "Installed /root/FOTA/ota-debug"
' < "$executable"

echo "===== DEPLOYMENT SUCCESSFUL ====="
echo "Local ELF:  $executable"
echo "Remote ELF: /root/FOTA/ota-debug"
echo ""
echo "Run on MPU:"
echo "gdbserver :2345 /root/FOTA/ota-debug"