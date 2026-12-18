# STM32 FOTA | Embedded Linux to bare-metal Flash

![Linux](https://img.shields.io/badge/OpenSTLinux-Cortex--A35-164e63) ![STM32](https://img.shields.io/badge/STM32G491-Cortex--M4-164e63) ![C](https://img.shields.io/badge/C-GNU_Arm-374151) ![UART](https://img.shields.io/badge/UART-115200_baud-374151) ![SEGGER](https://img.shields.io/badge/SEGGER-SystemView-375d46)

A C application on an STM32MP257F sends a firmware image over UART to a bare-metal STM32G491 bootloader that checks the image in SRAM before erasing application Flash. The project connects Linux device-tree configuration and POSIX serial I/O to circular DMA, hardware CRC, Flash programming and a Cortex-M4 vector-table handoff.

**Bench status** · The implemented path starts with a local binary on Linux. [Transfer testing](https://github.com/aniruddhajoshi876/FOTA/commit/2087838) reported a HardFault during application handoff. Automated GitHub Releases retrieval and CAN delivery remain future work.

[Architecture](#system-architecture) · [Protocol](#update-sequence) · [DMA](#dma-reception) · [Memory](#bootloader-and-memory) · [Performance](#performance) · [Getting started](#getting-started)

## Engineering highlights

- **32× larger payload writes.** Moving from 8 to 256 bytes cuts the number of paced Linux writes by **96.875%** for a 256-byte block. Circular DMA removes the corresponding need to restart reception after each block.
- **100 KiB of image staging in 110 KiB of usable SRAM.** The MCU compares a peripheral-generated CRC with a software CRC from Linux before starting a single-slot update.
- **Separate timing for receive, erase and program.** SystemView markers and Cortex-M cycle counts expose where time goes across the update.
- **Explicit ownership of memory.** A GNU linker script reserves the first 60 KiB of Flash for the bootloader and isolates RTT data from ordinary SRAM initialization.
- **Linux board bring-up.** Kernel pin configuration and OP-TEE access controls enabled [documented 1 Mbit/s CAN internal loopback](build/README.md) on the STM32MP257F-DK.

## System architecture

```mermaid
flowchart LR
    GH["GitHub Releases"] -.->|Planned network fetch| BIN
    subgraph MPU["STM32MP257F · Cortex-A35 · OpenSTLinux"]
        BIN["Staged firmware.bin"] --> TX["OTA.c · size and CRC"]
        TX --> PORT["ttySTM3 · LPUART1"]
    end
    PORT <-->|Wired UART · 115200 8N1| RX
    subgraph MCU["STM32G491 · Cortex-M4 · bare metal"]
        RX["USART1"] --> DMA["DMA1 · SRAM"]
        DMA --> CRC{"CRC match?"}
        CRC -->|Yes| FLASH["Application Flash"]
        CRC -->|No| WAIT["Restart handshake"]
        FLASH --> APP["Attempt reset handler"]
    end
```

The wired link carries the binary and all protocol replies. The network boundary ends at the Linux filesystem. Today an operator supplies the file. The MPU's separate [Cortex-M33 project](CM33/) is outside this data path.

## Update sequence

[Linux sender](CA35/Core/Src/OTA.c) · [MCU state machine](CanBootloader/Core/Src/bootloader.c) · [Boot selection](CanBootloader/Core/Src/main.c)

```mermaid
sequenceDiagram
    participant L as Linux sender
    participant B as G491 bootloader
    participant F as Application Flash
    participant A as Application
    L->>B: 0xFF
    B-->>L: Echo 0xFF
    L->>B: Length in bytes (uint32 LE)
    B-->>L: Echo accepted length
    L->>B: Expected CRC (uint32 LE)
    B-->>L: Echo accepted CRC
    loop Until advertised length sent
        L->>B: Up to 256 payload bytes
    end
    B-->>L: Image Complete
    B->>B: Hardware CRC over staged bytes
    alt CRC matches
        B-->>L: Correct CRC
        B->>F: Erase pages and program doublewords
        B->>F: Read initial MSP and reset vector
        B->>A: Attempt branch
    else CRC mismatch
        B-->>L: Incorrect CRC
        B->>B: Return to ACK
    end
```

**What success means.** The three text replies end in CRLF. Linux exits successfully on `Correct CRC`, before the first page erase. There is no per-block ACK, Flash readback response or application health message.

| MCU state | Transition and recovery |
| --- | --- |
| `ACK` → `SIZE` | Echo the sync byte. Reject zero length or more than 102,400 bytes and restart. |
| `EXPECTED_CRC` → `IMAGE` | Reject an all-zero CRC field. Echo an accepted field and arm payload DMA. |
| `IMAGE` → `CONFIRM_CRC` | Require `ImageIdx == ImageSize`, acknowledge reception and abort RX. A mismatch in the subsequent CRC comparison returns to `ACK`. |
| `BOOTLOADER` | Attempt to program Flash and enter the new application. |

Linux retries each metadata exchange until its echo matches. The MCU can independently restart after an aborted receive or a failed arm. There is no coordinated retry limit or resynchronization protocol, so the peers can wait in different states.

## DMA reception

[DMA setup and callbacks](CanBootloader/Core/Src/usart.c) · [Receive arming and recovery](CanBootloader/Core/Src/boot_diag.c) · [Interrupt handlers](CanBootloader/Core/Src/stm32g4xx_it.c)

Short control fields use interrupt-driven UART reads. For the payload, the bootloader arms **one 256-byte circular buffer** with receive-to-IDLE and disables half-transfer interrupts. DMA1 Channel 1 reads a fixed USART1 data register and increments the SRAM destination by one byte per request. The CPU copies blocks into the aligned image buffer in interrupt context.

```mermaid
flowchart TD
    U["USART1 RX FIFO"] -->|DMA request| R["DmaBuffer · 256 bytes"]
    R -->|TC · automatic wrap| R
    R -->|DMA1 Channel 1 IRQ · full buffer| C["HAL receive event callback"]
    U -->|USART1 IRQ · IDLE| C
    C -->|Copy prefix of reported size| I["ImageBuffer · 100 KiB"]
    I --> X["Advance ImageIdx and set RxReady"]
    X --> M{"Main loop · exact size?"}
    M -->|Yes| V["Stop RX and check CRC"]
    M -->|No| W["Wait for more data"]
```

**Continuous traffic.** Transfer complete (TC) reports a full buffer even when the line never goes idle. DMA wraps to offset zero immediately. At 115,200 baud, 256 bytes occupy about **22.22 ms** on the wire. Once DMA wraps, the CPU must keep ahead of incoming writes to the same memory.

**Partial traffic.** IDLE can expose the final short tail without waiting for 256 bytes. For a 600-byte image, an ideal sequence of TC, TC, IDLE reports 256, 256 and 88. The image length determines completion. A pause alone never ends the update.

<details>
<summary>Why event ordering matters for correctness</summary>

The [bundled HAL](CanBootloader/Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_uart.c) reports a position within the DMA buffer. The callback currently treats each position as a fresh byte count.

```c
memcpy(&gBootloaderData.ImageBuffer[gBootloaderData.ImageIdx], gBootloaderData.DmaBuffer, iSize);
IncrementIndex(iSize);
RxReady=true;
```

For example, IDLE at 64 followed by TC at 256 can append 320 bytes for 256 received. The HAL can also report IDLE at a full-buffer boundary after TC. The [data structure](CanBootloader/Core/Inc/bootloader.h) declares `readIdx` and `wrapCount`, but the callback does not use them to consume only the new span.

The initial size check does not bound each callback copy. Duplicate data can overshoot the equality check or exceed the staging buffer. UART overrun and DMA error diagnostics expose hardware failures, while repeated positions require separate accounting. Lossless operation across arbitrary gaps remains unverified.

</details>

## Bootloader and memory

The [active Flash linker script](CanBootloader/STM32G491RETX_FLASH.ld) constrains the bootloader. The [alternate RAM script](CanBootloader/STM32G491RETX_RAM.ld) describes the full device span. The [bootloader constants](CanBootloader/Core/Inc/bootloader.h) place the application immediately after the boot region.

| Region | Start | Last byte | Size | Purpose |
| --- | --- | --- | ---: | --- |
| Boot Flash | `0x08000000` | `0x0800EFFF` | 60 KiB | Boot vectors, code and constants |
| Application Flash | `0x0800F000` | `0x0807FFFF` | 452 KiB | Remaining physical space, derived from 512 KiB total |
| Reserved SRAM | `0x20000000` | `0x200007FF` | 2 KiB | `.rtt` control block followed by buffers, `NOLOAD` |
| Bootloader SRAM | `0x20000800` | `0x2001BFFF` | 110 KiB | Image, DMA buffer, globals, heap and stack |

**The update limit is 100 KiB.** SRAM staging sets this limit even though Flash has more space. The repository does not include a matching G491 application linker project. A separately built application must place its vector table at `0x0800F000` and reserve the same RTT area if it needs to preserve the trace.

### From CRC to Flash

Linux computes a non-reflected CRC-32 with polynomial `0x04C11DB7`, initial value `0xFFFFFFFF` and no final XOR. The [G491 CRC peripheral](CanBootloader/Core/Src/crc.c) consumes the same bytes without inversion. The comparison detects corruption in transit. It cannot establish who produced the image.

[Flash programming](CanBootloader/Core/Src/bootloader.c) masks interrupts, unlocks bank 1 and starts at page **30**. The [2 KiB page size](CanBootloader/Drivers/STM32G4xx_HAL_Driver/Inc/stm32g4xx_hal_flash.h) puts the first erase exactly on the application boundary. The erase count rounds up to cover the image. Programming advances in aligned 64-bit doublewords.

For a partial final doubleword, the staging word can retain bytes from the preceding write. Use an 8-byte-aligned test binary for predictable trailing contents. Flash errors can return from the writer without preventing the subsequent jump. There is no post-write comparison or fallback slot.

### Cortex-M4 handoff

1. On entry, the bootloader reads `TAMP->BKP0R`. Zero selects the existing application. A nonzero value selects the update path and is cleared before the handshake.
2. After programming, the bootloader disables its MPU stack guard, stops the [TIM1 LED interrupt](CanBootloader/Core/Src/tim.c), clears the update flag and disables and clears the pending TIM1 NVIC line.
3. It points `SCB->VTOR` at `0x0800F000`. A naked assembly routine loads MSP from vector word 0 using `msr msp, r0` and branches with `bx r1` to the reset handler from `0x0800F004`.

The existing-application path calls the reset vector without loading the application's MSP. Neither path explicitly shuts down SysTick or clears all NVIC sources. The normal post-write path enters with interrupts masked. These differences from hardware reset matter when debugging startup. The reported HardFault has no confirmed root cause in this checkout.

## Embedded Linux

The [kernel device tree](CA35/DeviceTree/FOTA/kernel/stm32mp257f-fota-mx.dts) enables LPUART1 and assigns it alias `serial3`. The [sender](CA35/Core/Src/OTA.c) opens `/dev/ttySTM3` with `O_RDWR | O_NOCTTY` and configures raw 115,200 baud 8N1 through `termios`. Hardware and software flow control are disabled.

The sender sizes `/root/FOTA/firmware.bin` with `fseek` and `ftell`, allocates a buffer and reads the file before the handshake. `VMIN=0` and `VTIME=10` allow a read to return after one second without data, or earlier with a partial reply. The current code assumes complete writes on positive returns and does not consistently assemble short reads. Check the input file before launch because the entry point ignores the file loader's return status.

The same source contains SocketCAN helpers. The active sender uses UART. The [board build notes](build/README.md) cover the separate kernel, OP-TEE and firmware image package work behind `can0`.

## Performance

**32 writes become one per 256 bytes.** The [earlier implementation](https://github.com/aniruddhajoshi876/FOTA/tree/f966a56) requested a 2 ms sleep after every 8-byte write and rearmed normal DMA in software. Eight bytes take only 0.69 ms to serialize. The new sender requests the same sleep after 256 bytes, allowing the UART to drain queued data while Linux sleeps.

| Metric | Earlier normal DMA | Current circular DMA |
| --- | ---: | ---: |
| Baud rate, 8N1 | 115,200 | 115,200 |
| Maximum bytes per write | 8 | 256 |
| Requested sleeps per full KiB | 128 | 4 |
| Requested sleep budget per KiB | 256 ms | 8 ms |
| Benchmark image size | Unrecorded | Unrecorded |
| Payload receive time | 77 s, developer-reported | Unrecorded |
| Measured payload throughput | Unknown | Unknown |
| Elapsed-time reduction / speedup | Baseline | Unverified |
| Erase / program / total update time | Unrecorded | Unrecorded |

The sleep budget is calculated from source. Sleep and transmission can overlap. **11,520 bytes/s** is the theoretical UART ceiling at ten wire bits per byte. The reported baseline lacks a trace and timing boundaries, so it cannot establish a measured speedup.

<details>
<summary>Reproducing the timing comparison</summary>

Use identical binaries, baud rates and trace settings for both revisions. Record image byte count and checksum. Run at least five trials each and report the median, range and failed attempts.

| Interval | Measurement |
| --- | --- |
| Payload RX | [SystemView](CanBootloader/Core/Src/boot_diag.c) `ImageRx` starts before the first DMA arm and stops when the callback reaches the advertised count. Cross-check `gBootDiag.xfer_last_cycles`, `xfer_last_ms` and `xfer_last_bytes`. Count only CRC-valid runs for throughput. |
| Flash | Capture `Flash erase` and `Flash write` separately. The latter spans the programming loop. |
| End to end | Measure first sync byte to a known application GPIO edge on a common timebase. Record failed starts separately. |

Throughput = image bytes / RX seconds. Speedup = baseline time / new time. Reduction = 100 × (1 − new time / baseline time). Use the same interval for both runs.

</details>

## Engineering challenges

| Challenge | Cause | Implementation and evidence |
| --- | --- | --- |
| Sender pacing | A fixed delay dominated small writes | Larger batches reduce sleep calls by 96.875% for full blocks. |
| Receive gaps | Normal DMA stopped after each chunk | Circular DMA wraps in hardware. IDLE exposes tails. Callback overlap remains an open test case. |
| UART aborts | HAL can terminate reception without a completion event | The error callback records UART and DMA status. Main-loop recovery rearms the handshake. |
| Diagnosing startup faults | A branch into a second vector table preserves processor state | [Fault handlers](CanBootloader/Core/Src/stm32g4xx_it.c) and diagnostics capture fault status and valid fault addresses for inspection over RTT. |
| CAN controller access | Resource isolation blocked Linux access to FDCAN and PF13/PF14 | [OP-TEE RIF changes](build/op-tee/source/stm32mp257f-dk-ca35tdcid-ostl-rif.dtsi) enabled controller registration and internal loopback. Physical bus validation is pending. |

## Hardware and software

| Layer | Stack |
| --- | --- |
| Linux host processor | STM32MP257F-DK, MB1605 Rev.C, Arm Cortex-A35, AArch64, OpenSTLinux v6.1.0 |
| Firmware target | STM32G491RE, Arm Cortex-M4, bare-metal C, Thumb assembly, STM32 HAL and CMSIS |
| Interfaces | LPUART1 ↔ USART1, DMA1 Channel 1, CRC peripheral, SWD |
| Build | OpenSTLinux SDK, Bash, STM32CubeIDE, GNU Arm toolchain, GNU ld |
| Debug | J-Link, SEGGER RTT, [SystemView event descriptions](CanBootloader/tools/sysview_desc/), DWT cycle counter, Linux gdbserver |

## Getting started

Use a recoverable bench target with SWD access. Programming overwrites the existing application. Keep a known-good image and a debugger attached.

### 1. Prepare the boards

- Follow the [OpenSTLinux build and boot guide](build/README.md) for the matching v25.06.11 SDK and FOTA device tree. Substitute local SDK and source directories. Confirm `/dev/ttySTM3` exists and is free. CAN setup is independent of this UART test.
- Verify compatible logic levels and header routing for the board revisions. Connect a common ground and cross the data lines.

| STM32MP257F-DK | Direction | STM32G491RE |
| --- | :---: | --- |
| PZ0 · LPUART1 TX | → | PA10 · USART1 RX |
| PZ1 · LPUART1 RX | ← | PA9 · USART1 TX |
| GND | ↔ | GND |

### 2. Build and arm the bootloader

Import [CanBootloader](CanBootloader/.project) as an existing STM32CubeIDE project. Select **Debug**, build with the [checked-in configuration](CanBootloader/.cproject) and inspect the map against the memory table. Program the bootloader ELF over SWD.

Supply a raw G491 binary linked at `0x0800F000`, between 1 and 102,400 bytes, with a valid initial stack pointer and Thumb reset vector. Check the image's startup code preserves the application vector base. The MCU requires a nonzero CRC.

Halt before the `BKP0R` test in [main.c](CanBootloader/Core/Src/main.c). Arrange a nonzero backup register through a cooperating application or debugger with backup-domain write access. Verify the value at the test and resume into `ACK`. A blank target with zero in the register will attempt to enter an empty application.

### 3. Build and deploy the sender

Use Bash in WSL from the repository root. The [deployment script](deploy-ota.sh) expects the Cortex-A35 SDK environment under `$HOME/stm32mp-sdk-v6.1/` and `libsocketcan` headers and library in the target sysroot. Install SSH, SCP, `file` and SHA-256 utilities. Prepare `/root/FOTA` on the board and enable authorized SSH access.

```bash
bash deploy-ota.sh --build-only
```

`bash` runs the script. `--build-only` skips SSH and produces `build/ota-debug`. Check the printed ELF architecture and SHA-256 digest.

```bash
export BOARD_IP="your-board-hostname"
bash deploy-ota.sh
scp firmware.bin "root@$BOARD_IP:/root/FOTA/firmware.bin"
```

Replace the hostname before running. `export` passes the board address to the script. Omitting the build-only flag rebuilds and replaces the remote executable after comparing hashes. `scp` copies your local image from the repository root to the fixed input path. The quoted destination expands `$BOARD_IP` and selects the remote file after the colon.

### 4. Run on the MPU

```bash
/root/FOTA/ota-debug
```

The executable takes no arguments. Watch for `Received ACK`, `Received Size`, `Expected CRC received`, `Binary transmitted` and `Correct Crc`. Independently verify Flash contents over SWD and check the application reset handler with a breakpoint. A successful sender exit covers reception and CRC only.

## Repository structure

```text
CA35/
  Core/Src/OTA.c                 Linux image loader, CRC and UART sender
  DeviceTree/FOTA/               Kernel, OP-TEE, TF-A and U-Boot sources
CanBootloader/
  Core/Inc/bootloader.h          Memory constants, states and image buffers
  Core/Src/
    main.c                       Boot selection and polling loop
    bootloader.c                 Protocol, Flash writer and handoff
    usart.c                      Circular DMA and UART callbacks
    boot_diag.c                  RX recovery, timing and fault capture
    stm32g4xx_it.c               IRQ and fault entry points
  STM32G491RETX_FLASH.ld         Boot Flash and RTT layout
  tools/sysview_desc/            Custom trace event descriptors
build/README.md                  Board bring-up and CAN validation
deploy-dtb.sh                    Linux device-tree deployment
deploy-ota.sh                    Cross-build and sender deployment
```

## Future development

- **Receive correctness** · Track the consumed DMA position across wraps, bound each copy and test IDLE immediately before and after TC. Handle partial POSIX reads and writes.
- **Boot validation** · Verify programmed bytes and vectors, propagate Flash failures and confirm application entry across both boot paths.
- **Network delivery** · Retrieve versioned GitHub Releases assets automatically and verify signed firmware against a trusted key before installation.
- **Recovery** · Add version checks against rollback and a recoverable update layout that survives power loss during erase or programming.
- **CAN distribution** · Validate a physical transceiver link, then add segmentation, ECU addressing and per-target acknowledgements for multi-ECU updates.
