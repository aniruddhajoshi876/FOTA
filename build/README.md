# STM32MP257F-DK build instructions

Use these instructions for MB1605 Rev.C and OpenSTLinux v6.1.0 (v25.06.11).
Run the build commands in WSL on the laptop, at the `aniru@Aniruddha` prompt.
Keep the same terminal open so the path variables remain available.

## Current status

The custom kernel DTB boots as FOTA. The rebuilt OP-TEE/FIP grants CID 1 access
to FDCAN, PF13, and PF14. It was installed in SD-card FIP-A and verified by
readback. Linux registered `can0` without the earlier controller or pinctrl
permission errors. An internal loopback test at 1 Mbit/s passed using
`cansend can0 123#112233` and `candump can0`.

Physical CAN communication through an external transceiver still needs testing.

## Folder contents

| Folder | Contents |
| --- | --- |
| `kernel/` | Custom Linux DTB |
| `op-tee/` | Compiled OP-TEE component binaries |
| `op-tee/source/` | Saved copy of the edited stock RIF source |
| `fip/` | Packaged boot firmware after exporting a successful build |
| `tf-a/` | Notes about the matching stock TF-A components used in packaging |

The empty `tee-pageable_v2` binary is expected because `CFG_WITH_PAGER=n`.

## Prepare a fresh workspace

Complete these steps once for a new workspace. For the existing prepared
workspace, continue at Rebuild OP-TEE and the FIP below.

1. Install the host tools in WSL.

   ```bash
   sudo apt update
   sudo apt install cpp device-tree-compiler patch xz-utils make
   ```

2. Set the matching SDK and source package paths.

   ```bash
   SDK_DIR="/mnt/c/Users/aniru/Downloads/SDK-x86_64-stm32mp2-openstlinux-6.6-yocto-scarthgap-mpu-v25.06.11/stm32mp2-openstlinux-6.6-yocto-scarthgap-mpu-v25.06.11/sdk"
   SOURCES="/mnt/c/Users/aniru/Downloads/SOURCES-stm32mp-openstlinux-6.6-yocto-scarthgap-mpu-v25.06.11/stm32mp-openstlinux-6.6-yocto-scarthgap-mpu-v25.06.11/sources/ostl-linux"
   ```

3. Install the SDK into WSL.

   ```bash
   bash "$SDK_DIR/st-image-weston-openstlinux-weston-stm32mp2.rootfs-x86_64-toolchain-5.0.8-openstlinux-6.6-yocto-scarthgap-mpu-v25.06.11.sh" \
     -d "$HOME/stm32mp-sdk-v6.1"
   ```

4. Extract and patch the kernel sources. Apply the patch once.

   ```bash
   mkdir -p ~/stm32mp-v6.1
   KERNEL_PKG="$SOURCES/linux-stm32mp-6.6.78-stm32mp-r2-r0"
   tar -xf "$KERNEL_PKG/linux-6.6.78.tar.xz" -C ~/stm32mp-v6.1
   cd ~/stm32mp-v6.1/linux-6.6.78
   patch -p1 < "$KERNEL_PKG/0001-v6.6-stm32mp-r2.patch"
   ```

5. Copy, extract, and patch the OP-TEE sources. Apply the patch once.

   ```bash
   cp -a "$SOURCES/optee-os-stm32mp-4.0.0-stm32mp-r2-r0" \
     "$HOME/stm32mp-v6.1/"
   cd ~/stm32mp-v6.1/optee-os-stm32mp-4.0.0-stm32mp-r2-r0
   tar -xf optee-os-stm32mp-4.0.0-stm32mp-r2-r0.tar.xz
   cd optee-os-stm32mp-4.0.0-stm32mp-r2
   tar -xf ../fonts.tar.gz
   patch -p1 < ../0001-4.0.0-stm32mp-r2.patch
   chmod 755 scripts/bin_to_c.py
   ```

6. Extract the external device trees.

   ```bash
   cd ~/stm32mp-v6.1
   tar -xf "$SOURCES/external-dt-6.0-r0/external-dt-6.0-r0.tar.xz"
   ```

7. On this fresh workspace, restore the saved RIF configuration from the
   repository. Check that this snapshot includes your intended CAN and pin
   permissions before using it. Preserve newer edits in an existing workspace.

   ```bash
   REPO="/mnt/c/Users/aniru/OneDrive - McGill University/mfe/FOTA"
   cp "$REPO/build/op-tee/source/stm32mp257f-dk-ca35tdcid-ostl-rif.dtsi" \
     "$HOME/stm32mp-v6.1/external-dt-6.0/stm32mp2/a35-td/optee/"
   ```

Use the package's `README.HOW_TO.txt.stm32mp2` for additional prerequisites
if source preparation or compilation reports a missing dependency.

## Rebuild OP-TEE and the FIP

The `fip` target rebuilds OP-TEE and packages it with matching stock TF-A and
U-Boot components. Use the WSL staging paths below because ST's Makefile has
unquoted output paths that fail when a directory name contains spaces.

1. Load the SDK and set the paths in WSL.

   ```bash
   source ~/stm32mp-sdk-v6.1/environment-setup-cortexa35-ostl-linux

   WORK="$HOME/stm32mp-v6.1"
   OPTEE_PKG="$WORK/optee-os-stm32mp-4.0.0-stm32mp-r2-r0"
   STAGE="$WORK/fip-artifacts"
   export EXTDT_DIR="$WORK/external-dt-6.0"

   REPO="/mnt/c/Users/aniru/OneDrive - McGill University/mfe/FOTA"
   OUT="$REPO/build"
   FLASH="/mnt/c/Users/aniru/Downloads/FLASH-stm32mp2-openstlinux-6.6-yocto-scarthgap-mpu-v25.06.11/stm32mp2-openstlinux-6.6-yocto-scarthgap-mpu-v25.06.11/images/stm32mp2"
   RIF_FILE="$EXTDT_DIR/stm32mp2/a35-td/optee/stm32mp257f-dk-ca35tdcid-ostl-rif.dtsi"
   ```

2. Check the working source before building.

   ```bash
   grep -n -A 2 'RIFPROT(STM32MP25_RIFSC_FDCAN_ID,' "$RIF_FILE"
   sed -n '/&gpiof[[:space:]]*{/,/};/p' "$RIF_FILE" \
     | grep -A 1 -E 'RIF_IOPORT_PIN\((13|14)\)'
   ```

   The FDCAN entry should grant `RIF_CID1` with `RIF_SEM_DIS` and `RIF_CFEN`.
   PF13 and PF14 inside `&gpiof` should also have `RIF_CID1`.
   Read wrapped entries through their closing parenthesis.

3. Rebuild OP-TEE and package the FIP.

   ```bash
   mkdir -p "$STAGE/optee" "$STAGE/fip"
   cd "$OPTEE_PKG/optee-os-stm32mp-4.0.0-stm32mp-r2"

   FIP_DEPLOYDIR_ROOT="$FLASH" \
   FIP_DEPLOYDIR_OPTEE="$STAGE/optee" \
   FIP_DEPLOYDIR_FIP="$STAGE/fip" \
   make -f "$OPTEE_PKG/Makefile.sdk.stm32mp2" \
     OPTEE_CONFIG=optee \
     FIP_CONFIG=optee-sdcard \
     CFG_EMBED_DTB_SOURCE_FILE=stm32mp257f-dk-ca35tdcid-ostl \
     DEPLOYDIR="$STAGE/optee" \
     fip > "$WORK/fip-build.log" 2>&1
   ```

4. Immediately check the exit code, then read the end of the log.

   ```bash
   echo "Build exit code: $?"
   tail -30 "$WORK/fip-build.log"
   ```

   Continue when the exit code is `0`. If it is nonzero, investigate the first
   error in the log before exporting the artifacts. Run the exit-code check
   immediately after the build, since another command replaces `$?`.

5. Copy the successful binaries and the edited source into FOTA.

   ```bash
   mkdir -p "$OUT/op-tee/source" "$OUT/fip"
   cp "$STAGE/optee/"*.bin "$OUT/op-tee/"
   cp "$STAGE/fip/"*.bin "$OUT/fip/"
   cp "$RIF_FILE" "$OUT/op-tee/source/"
   ```

6. Inspect the main FIP and check the output files.

   ```bash
   fiptool info "$OUT/fip/fip-stm32mp257f-dk-ca35tdcid-ostl-optee-sdcard.bin"
   ls -lh "$OUT/op-tee/"*.bin "$OUT/fip/"*.bin
   ```

   The main package contains BL31, OP-TEE, U-Boot, and their configurations.
   Its filename is `fip-stm32mp257f-dk-ca35tdcid-ostl-optee-sdcard.bin`.
   The separate file containing `-ddr-` is the DDR-only package.

7. Refresh and verify the artifact checksums.

   ```bash
   cd "$OUT"
   find kernel op-tee tf-a fip -type f ! -name '*.md' ! -path '*/debug/*' -print0 \
     | sort -z | xargs -0 sha256sum > SHA256SUMS
   sha256sum -c SHA256SUMS
   ```

8. Find the board's current Wi-Fi IP. Run this on the board through the COM
   terminal, at the `root@stm32mp2...` prompt.

   ```bash
   ip -4 addr show wlan0
   ```

   Use the address after `inet`, excluding `/24`. The last observed address
   was `192.168.0.143`. DHCP can change it after a reboot.

9. Transfer the main FIP from WSL on the laptop, at the `aniru@Aniruddha`
   prompt. Set `BOARD_IP` to the address checked in step 8.

   ```bash
   BOARD_IP="192.168.0.143"
   FIP_NAME="fip-stm32mp257f-dk-ca35tdcid-ostl-optee-sdcard.bin"
   sha256sum "$OUT/fip/$FIP_NAME"
   scp "$OUT/fip/$FIP_NAME" "root@$BOARD_IP:/tmp/"
   ```

10. Connect to the board and check the transferred file.

    ```bash
    ssh "root@$BOARD_IP"
    ```

    At the board's `root@stm32mp2...` prompt, run:

    ```bash
    ls -lh /tmp/fip-stm32mp257f-dk-ca35tdcid-ostl-optee-sdcard.bin
    sha256sum /tmp/fip-stm32mp257f-dk-ca35tdcid-ostl-optee-sdcard.bin
    lsblk -o NAME,SIZE,PARTLABEL,MOUNTPOINTS
    ls -l /dev/disk/by-partlabel/
    ```

    Compare the board's SHA-256 value with the laptop's value from step 9.
    SCP places the file in `/tmp` for the subsequent firmware installation.
    The running OP-TEE changes after writing the firmware partition and rebooting.

11. Inspect the partition layout before writing firmware. The observed SD card
    was `mmcblk1`, with FIP-A on `mmcblk1p5`. Duplicate labels on `mmcblk0`
    made the by-partlabel links ambiguous. Verify device identity and active-bank
    metadata, create a backup, and verify the written bytes before rebooting.

## Rebuild the kernel DTB

Run these steps when the project's kernel DTS or DTSI changes. The GPIO RIF
edit above is incorporated through the OP-TEE/FIP rebuild.

1. Set the WSL paths.

   ```bash
   WORK="$HOME/stm32mp-v6.1"
   REPO="/mnt/c/Users/aniru/OneDrive - McGill University/mfe/FOTA"
   OUT="$REPO/build"
   DTS_DIR="$REPO/CA35/DeviceTree/FOTA/kernel"
   mkdir -p "$OUT/kernel"
   cd "$WORK/linux-6.6.78"
   ```

2. Preprocess the DTS using the matching patched kernel's includes.

   ```bash
   cpp -nostdinc -undef -D__DTS__ \
     -x assembler-with-cpp \
     -I include \
     -I arch/arm64/boot/dts/st \
     -I "$DTS_DIR" \
     "$DTS_DIR/stm32mp257f-fota-mx.dts" \
     -o "$WORK/stm32mp257f-fota-mx.preprocessed.dts"
   ```

3. If preprocessing succeeds, compile the DTB.

   ```bash
   dtc -I dts -O dtb \
     -o "$OUT/kernel/stm32mp257f-fota-mx.dtb" \
     "$WORK/stm32mp257f-fota-mx.preprocessed.dts"
   ```

4. Confirm the output exists.

   ```bash
   ls -lh "$OUT/kernel/stm32mp257f-fota-mx.dtb"
   ```

5. From the board's Linux shell, confirm that `/boot` is the mounted SD card
   boot partition and inspect the FOTA entry.

   ```bash
   lsblk -o NAME,SIZE,PARTLABEL,MOUNTPOINTS
   findmnt -T /boot
   cat /boot/mmc0_extlinux/extlinux.conf /boot/mmc1_extlinux/extlinux.conf
   ```

   The commands below assume the SD boot partition is mounted directly at
   `/boot`. If it is mounted elsewhere, substitute that mount point. Use the
   filename from the FOTA entry's `FDT` line if it differs from the one below.
   Keep the stock boot entry and its DTB available for recovery.

6. From WSL, set `BOARD_IP` to the board's current IP address, then copy the
   compiled DTB to a temporary filename on the SD boot partition. Compare the
   two SHA-256 values before continuing.

   ```bash
   DTB=stm32mp257f-fota-mx.dtb
   scp "$OUT/kernel/$DTB" "root@$BOARD_IP:/boot/$DTB.new"
   sha256sum "$OUT/kernel/$DTB"
   ssh "root@$BOARD_IP" "sha256sum '/boot/$DTB.new'"
   ```

7. From the board's Linux shell, back up the old FOTA DTB, if present, and
   replace it with the verified copy.

   ```bash
   DTB=/boot/stm32mp257f-fota-mx.dtb
   if [ -f "$DTB" ]; then
       cp "$DTB" "$DTB.bak.$(date +%Y%m%d-%H%M%S)" && mv "$DTB.new" "$DTB"
   else
       mv "$DTB.new" "$DTB"
   fi
   sync
   ```

8. From the board's Linux shell, inspect the bootloader configuration.

   ```bash
   cat /boot/mmc0_extlinux/extlinux.conf
   ```

   Confirm that the default boot entry is FOTA:

   ```text
   DEFAULT FOTA
   ```

   Confirm that the FOTA entry points to the installed DTB:

   ```text
   LABEL FOTA
           KERNEL /Image.gz
           FDT /stm32mp257f-fota-mx.dtb
           INITRD /st-image-resize-initrd
   ```

   If the FOTA entry already contains the correct FDT path, no changes
   are required. Otherwise, edit the configuration:

   ```bash
   vi /boot/mmc0_extlinux/extlinux.conf
   ```

   Replace the FDTDIR line in the FOTA entry with the explicit FDT path
   shown above. This path starts at the root of the SD boot partition.
   Keep the original OpenSTLinux entry available for recovery.

9. Reboot the MPU.

   ```bash
   sync
   reboot
   ```

10. After reconnecting over SSH, verify that the FOTA boot entry was loaded.

    ```bash
    cat /proc/cmdline
    ```

    Confirm that `clk_ignore_unused` appears in the output. On the current
    configuration, this parameter is unique to the FOTA boot entry.

11. Refresh `SHA256SUMS` in the build output using the checksum step above
    when the `fip/` folder is present.

## Verify CAN after installing the updated firmware

1. Reboot and select FOTA from the serial boot menu.
2. Run these commands on the board, one at a time.

   ```bash
   modprobe m_can_platform
   ip -details link show type can
   dmesg | grep -iE 'm_can|fdcan|rifsc'
   dmesg | grep -B 10 -A 5 'Error applying setting'
   ```

3. Check that `can0` registers and that controller and PF13/PF14 permission
   errors are resolved. Configure the bitrate and test the physical CAN bus
   as the next separate validation step.
