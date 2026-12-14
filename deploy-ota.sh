#!/usr/bin/env bash
# From WSL: bash deploy-ota.sh [--build-only]
set -eo pipefail
if (( $# > 1 )) || [[ $# == 1 && $1 != --build-only ]]; then
    echo "Usage: bash deploy-ota.sh [--build-only]" >&2
    exit 2
fi

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
board="root@${BOARD_IP:-10.0.0.189}"
tmp=$(mktemp -d)
trap 'rm -f "$tmp/ota-debug"; rmdir "$tmp"' EXIT
(
    source "$HOME/stm32mp-sdk-v6.1/environment-setup-cortexa35-ostl-linux"
    # The OpenSTLinux SDK exports CC and flags as space-separated words.
    $CC $CPPFLAGS $CFLAGS -Og -g3 -Wall "$repo/CA35/Core/Src/OTA.c" \
        $LDFLAGS -lsocketcan -o "$tmp/ota-debug"
)
file "$tmp/ota-debug"
[[ ${1:-} == --build-only ]] && exit 0

digest=$(sha256sum "$tmp/ota-debug" | cut -d ' ' -f1)
echo "Installing on $board"
# Stream the binary over SSH. Only rename after verifying the full upload.
ssh -T "$board" "expected=$digest;"'
    set -e
    cd /root/FOTA
    test ! -d ota-debug
    stage=$(mktemp .ota-debug.XXXXXX)
    trap '\''rm -f "$stage"'\'' EXIT
    cat > "$stage"
    actual=$(sha256sum "$stage")
    if [ "${actual%% *}" != "$expected" ]; then
        echo "Upload checksum mismatch" >&2
        exit 1
    fi
    chmod 755 "$stage"
    mv -f "$stage" ota-debug
    echo "Installed /root/FOTA/ota-debug"
' < "$tmp/ota-debug"
