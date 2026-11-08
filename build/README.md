# STM32MP257F-DK build outputs

These artifacts target MB1605 Rev.C and OpenSTLinux v6.1.0 (v25.06.11).
Build intermediates are kept in WSL under `~/stm32mp-v6.1`.

## Files and validation

- `kernel/stm32mp257f-fota-mx.dtb` is the previously compiled custom Linux device tree.
- `op-tee/tee-header_v2-*.bin` contains the OP-TEE image header.
- `op-tee/tee-pager_v2-*.bin` contains the resident OP-TEE image.
- `op-tee/tee-pageable_v2-*.bin` is empty for this build because `CFG_WITH_PAGER=n`.
- `op-tee/source/stm32mp257f-dk-ca35tdcid-ostl-rif.dtsi` preserves the edited stock RIF source.
- `tf-a/README.md` records the TF-A artifact status.
- `SHA256SUMS` records the hashes of the exported binaries and RIF source.

The OP-TEE build returned exit code 0. The FDCAN rule grants fixed access to
CID 1, disables semaphore mode, and retains the lock, non-secure access, and
non-privileged access. The OP-TEE build embeds the external stock board DTS
`stm32mp257f-dk-ca35tdcid-ostl.dts`.

The Linux DTB was copied from the existing WSL output without rebuilding it.
It has been booted as FOTA. CAN probing was denied by the existing firmware's
RIF policy. The rebuilt OP-TEE firmware has not yet been packaged into a FIP
or tested on the board. A DTB and successful compilation alone do not validate
CAN communication.

## Prerequisites and source preparation

Use the matching v25.06.11 SDK, SOURCES, and FLASH packages. Install the SDK
inside WSL at `~/stm32mp-sdk-v6.1`.

Install host tools in Ubuntu:

```bash
sudo apt install cpp device-tree-compiler patch xz-utils make
```

Extract `linux-6.6.78.tar.xz` into `~/stm32mp-v6.1`, then apply
`0001-v6.6-stm32mp-r2.patch` with `patch -p1` inside that kernel directory.

Copy the `optee-os-stm32mp-4.0.0-stm32mp-r2-r0` package directory into the same
workspace. Extract its source archive there. Inside the resulting
`optee-os-stm32mp-4.0.0-stm32mp-r2` directory, extract `../fonts.tar.gz`, apply
`../0001-4.0.0-stm32mp-r2.patch` with `patch -p1`, and run
`chmod 755 scripts/bin_to_c.py`.

Extract `external-dt-6.0-r0.tar.xz` into `~/stm32mp-v6.1`.
Apply each ST patch once. See each package's `README.HOW_TO.txt.stm32mp2`
for the complete prerequisites and source preparation procedure.

## Environment

Run these commands in WSL before building:

```bash
source ~/stm32mp-sdk-v6.1/environment-setup-cortexa35-ostl-linux
REPO="/mnt/c/Users/aniru/OneDrive - McGill University/mfe/FOTA"
OUT="$REPO/build"
WORKSPACE="$HOME/stm32mp-v6.1"
OPTEE_PKG="$WORKSPACE/optee-os-stm32mp-4.0.0-stm32mp-r2-r0"
export EXTDT_DIR="$WORKSPACE/external-dt-6.0"
mkdir -p "$OUT/kernel" "$OUT/op-tee"
```

## Rebuild the Linux DTB

Use the project DTS and reserved-memory DTSI under
`CA35/DeviceTree/FOTA/kernel`. The patched kernel supplies the SoC includes
and binding headers.

```bash
cd "$WORKSPACE/linux-6.6.78"
DTS_DIR="$REPO/CA35/DeviceTree/FOTA/kernel"
cpp -nostdinc -undef -D__DTS__ -x assembler-with-cpp \
  -I include -I arch/arm64/boot/dts/st -I "$DTS_DIR" \
  "$DTS_DIR/stm32mp257f-fota-mx.dts" \
  -o "$WORKSPACE/stm32mp257f-fota-mx.preprocessed.dts" &&
dtc -I dts -O dtb \
  -o "$OUT/kernel/stm32mp257f-fota-mx.dtb" \
  "$WORKSPACE/stm32mp257f-fota-mx.preprocessed.dts"
```

## Rebuild OP-TEE

Restore the saved RIF source before building:

```bash
cp "$OUT/op-tee/source/stm32mp257f-dk-ca35tdcid-ostl-rif.dtsi" \
  "$EXTDT_DIR/stm32mp2/a35-td/optee/"
cd "$OPTEE_PKG/optee-os-stm32mp-4.0.0-stm32mp-r2"
make -f "$OPTEE_PKG/Makefile.sdk.stm32mp2" \
  OPTEE_CONFIG=optee \
  CFG_EMBED_DTB_SOURCE_FILE=stm32mp257f-dk-ca35tdcid-ostl \
  DEPLOYDIR="$OUT/op-tee" optee
```

## Package the FIP after a successful OP-TEE build

This step has not yet been executed. It combines the rebuilt OP-TEE with
matching stock TF-A and U-Boot artifacts. It writes the result into `build/fip`.

With the SDK environment loaded, run from the OP-TEE source directory:

```bash
FLASH="/mnt/c/Users/aniru/Downloads/FLASH-stm32mp2-openstlinux-6.6-yocto-scarthgap-mpu-v25.06.11/stm32mp2-openstlinux-6.6-yocto-scarthgap-mpu-v25.06.11/images/stm32mp2"
mkdir -p "$OUT/fip"
FIP_DEPLOYDIR_ROOT="$FLASH" \
FIP_DEPLOYDIR_OPTEE="$OUT/op-tee" \
FIP_DEPLOYDIR_FIP="$OUT/fip" \
make -f "$OPTEE_PKG/Makefile.sdk.stm32mp2" \
  OPTEE_CONFIG=optee FIP_CONFIG=optee-sdcard \
  CFG_EMBED_DTB_SOURCE_FILE=stm32mp257f-dk-ca35tdcid-ostl \
  DEPLOYDIR="$OUT/op-tee" fip
```

Verify the SD-card firmware partition layout before deploying a FIP.
Copying OP-TEE component binaries into `/boot` does not install the firmware.

## Refresh and verify hashes

After rebuilding or packaging:

```bash
cd "$OUT"
find kernel op-tee tf-a -type f ! -path '*/debug/*' -print0 \
  | sort -z | xargs -0 sha256sum > SHA256SUMS
# Add FIP hashes when packaging has completed.
# sha256sum fip/*.bin >> SHA256SUMS
sha256sum -c SHA256SUMS
```
