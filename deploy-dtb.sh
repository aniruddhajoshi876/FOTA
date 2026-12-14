#!/usr/bin/env bash
# Run under WSL after regenerating the FOTA Linux device tree in CubeMX.
set -euo pipefail
BOARD_IP=${BOARD_IP:-10.0.0.189}
REPO=${REPO:-"/mnt/c/Users/aniru/OneDrive - McGill University/mfe/FOTA"}
KERNEL=${KERNEL:-"$HOME/stm32mp-v6.1/linux-6.6.78"}
DTS_DIR="$REPO/CA35/DeviceTree/FOTA/kernel"
OUT="$REPO/build"
name=stm32mp257f-fota-mx
reboot=0
build=1
deploy=1
for arg in "$@"; do
    case "$arg" in
        --reboot) reboot=1 ;;
        --build-only) deploy=0 ;;
        --deploy-only) build=0 ;;
        --help|-h) echo "Usage: bash deploy-dtb.sh [--build-only | --deploy-only] [--reboot]"; exit 0 ;;
        *) echo "Unknown option $arg" >&2; exit 2 ;;
    esac
done
(( deploy || (build && !reboot) )) || { echo 'Conflicting options' >&2; exit 2; }
mkdir -p "$OUT/kernel"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
dtb="$OUT/kernel/$name.dtb"
if (( build )); then
    echo "Building $name.dtb"
    (cd "$KERNEL"
     cpp -nostdinc -undef -D__DTS__ -x assembler-with-cpp \
         -I include -I arch/arm64/boot/dts/st -I "$DTS_DIR" \
         "$DTS_DIR/$name.dts" -o "$tmp/board.dts")
    dtc -I dts -O dtb -o "$tmp/board.dtb" "$tmp/board.dts"
else
    cp "$dtb" "$tmp/board.dtb"
fi
dtc -q -I dtb -O dts -o "$tmp/check.dts" "$tmp/board.dtb"
# Follow the active serial node's default pinctrl phandles in dtc output.
python3 - "$tmp/check.dts" <<'PY'
import re,sys
nodes=[]
stack=[]
for line in open(sys.argv[1]):
    line=line.strip()
    if line.endswith('{'):
        node=dict(name=line[:-1].strip(),children=[])
        if stack: stack[-1]['children'].append(node)
        nodes.append(node)
        stack.append(node)
    elif line=='};': stack.pop()
    elif stack and line.endswith(';'):
        k,_,v=line[:-1].partition(' = ')
        stack[-1][k]=v
def cells(s):
    return [int(x,0) for x in re.findall(r'0x[\da-fA-F]+|\d+',s)]
def descendants(n):
    yield n
    for child in n['children']: yield from descendants(child)
uart=next((n for n in nodes if n['name'].endswith('@46030000') and
           n.get('status','"okay"') in ('"okay"','"ok"')),None)
if not uart: sys.exit('No enabled UART at 46030000 in this DTB.')
refs=cells(uart.get('pinctrl-0',''))
pins=[p for n in nodes if n.get('phandle') and cells(n['phandle'])[0] in refs
      for p in descendants(n) if 0x19107 in cells(p.get('pinmux',''))]
if len(pins)!=1 or 'bias-pull-up' not in pins[0] or any(
    k in pins[0] for k in ('bias-disable','bias-pull-down')):
    sys.exit('Stopped. Expected PZ1 AF6 with bias-pull-up in LPUART1 pinctrl-0. Check CubeMX.')
print('Verified LPUART1 PZ1 AF6 pull-up in compiled DTB.')
PY
if (( build )); then
    cp "$tmp/board.dtb" "$dtb"
    if [[ -d "$OUT/fip" ]]; then
        (cd "$OUT"; find fip kernel -type f -print0 | sort -z | xargs -0 sha256sum) > "$tmp/SHA256SUMS"
        cp "$tmp/SHA256SUMS" "$OUT/SHA256SUMS"
    fi
fi
sha=$(sha256sum "$tmp/board.dtb" | cut -d' ' -f1)
echo "$sha  $dtb"
(( deploy )) || exit 0
echo "Deploying to $BOARD_IP"
# SSH carries the binary on stdin. Remote shell runs the script supplied as its command.
remote=$(cat <<'REMOTE'
set -eu
fail() { echo "$*" >&2; exit 1; }
target=/boot/stm32mp257f-fota-mx.dtb
conf=/boot/mmc0_extlinux/extlinux.conf
findmnt -n -M /boot -o SOURCE | grep -Eq '^/dev/mmcblk[0-9]+p[0-9]+$' || fail 'Check /boot mount. Expected an MMC partition.'
cat "$conf"
awk '
  toupper($1)=="DEFAULT" {def=$2}
  toupper($1)=="LABEL" {active=($2=="FOTA")}
  active && toupper($1)=="FDT" {path=$2}
  END {exit !(def=="FOTA" && path=="/stm32mp257f-fota-mx.dtb")}
' "$conf" || fail 'Unexpected default boot entry or FOTA DTB path.'
stage=$(mktemp "$target.new.XXXXXX")
trap 'rm -f "$stage"' EXIT
cat > "$stage"
verify() {
    sum=$(sha256sum "$1")
    [ "${sum%% *}" = "$expected" ] || fail "Checksum failed for $1"
}
verify "$stage"
if [ -f "$target" ]; then
    backup="$target.bak.$(date +%Y%m%d-%H%M%S).$$"
    cp "$target" "$backup"
    echo "Backup: $backup"
fi
sync
mv -f "$stage" "$target"
sync
verify "$target"
echo "Installed and verified $target"
if [ "$restart" = 1 ]; then
    echo "Requesting reboot"
    reboot
else
    echo "Reboot when ready to activate the new DTB."
fi
REMOTE
)
ssh -T "root@$BOARD_IP" "expected=$sha; restart=$reboot
$remote" < "$tmp/board.dtb"
