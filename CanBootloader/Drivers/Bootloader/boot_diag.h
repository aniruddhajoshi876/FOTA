/*
 * boot_diag.h
 *
 * SystemView instrumentation, stack monitoring, MPU stack guard and fault
 * snapshot for the CanBootloader.
 *
 * Everything recorded here is also mirrored into two debugger-visible
 * structures, so a run can be inspected in CubeIDE even without SystemView:
 *   gBootDiag   - transfer / UART / stack / MPU status (updated live)
 *   gBootFault  - fault snapshot (valid when magic == BOOT_FAULT_MAGIC)
 */

#ifndef INC_BOOT_DIAG_H_
#define INC_BOOT_DIAG_H_

#include <stdint.h>
#include <stdbool.h>
#include "bootloader.h"

/*---------------------------------------------------------------------------
 * Build-time options (override with -D in the project settings)
 *-------------------------------------------------------------------------*/

/* Per-chunk ChunkDone / ChunkArmed events (two events per 8-byte chunk). */
#ifndef BOOT_DIAG_TRACE_CHUNK_GAPS
#define BOOT_DIAG_TRACE_CHUNK_GAPS   1
#endif

/* SystemView ISR enter/exit around USART1_IRQHandler. */
#ifndef BOOT_DIAG_TRACE_USART_ISR
#define BOOT_DIAG_TRACE_USART_ISR    1
#endif

#ifndef BOOT_DIAG_TRACE_DMA_ISR
#define BOOT_DIAG_TRACE_DMA_ISR      1
#endif

#ifndef BOOT_DIAG_TRACE_RX_CALLBACK
#define BOOT_DIAG_TRACE_RX_CALLBACK  1
#endif

/* "BytesLeft" SystemView Data Plot: one sample per received chunk, stepping
 * from the advertised size down to 0 (~10 bytes per sample). */
#ifndef BOOT_DIAG_TRACE_BYTES_LEFT
#define BOOT_DIAG_TRACE_BYTES_LEFT   1
#endif

/* Idle heartbeat: one SystemView System Time event every N ms so the
 * timeline keeps advancing while the bootloader waits (bare-metal code
 * records nothing when idle, which looks like a stopped recording).
 * 0 disables it. ~10 bytes per event. */
#ifndef BOOT_DIAG_HEARTBEAT_MS
#define BOOT_DIAG_HEARTBEAT_MS       10000u
#endif

/* No-access MPU region directly below the stack. Power of two, >= 32,
 * and the stack bottom (_estack - _Min_Stack_Size) must be aligned to it. */
#define BOOT_DIAG_MPU_GUARD_SIZE     256u

/* Startup fill pattern for the stack low-water measurement. */
#define BOOT_DIAG_STACK_FILL         0xC5C5C5C5u

/* Private stack the fault handlers switch to (the faulting stack may be
 * the one that overflowed). */
#define BOOT_DIAG_FAULT_STACK_BYTES  512

/* SystemView marker IDs. Each transfer attempt n uses ID
 * BOOT_MARKER_IMAGE_RX_BASE + n for both MarkStart and MarkStop, so an
 * aborted attempt (start without stop) can never pair with a later stop. */
#define BOOT_MARKER_UART_RX_CPLT     0x0FFCu
#define BOOT_MARKER_IMAGE_RX_ABORT   0x0FFFu
#define BOOT_MARKER_IMAGE_RX_BASE    0x1000u

/*---------------------------------------------------------------------------
 * Codes
 *-------------------------------------------------------------------------*/
typedef enum
{
  BOOT_ABORT_NONE          = 0,
  BOOT_ABORT_SIZE_INVALID  = 1,  /* advertised size 0 or > buffer capacity */
  BOOT_ABORT_CRC_INVALID   = 2,  /* expected CRC field all zero            */
  BOOT_ABORT_CHUNK_BOUNDS  = 3,  /* idx/len outside ImageBuffer            */
  BOOT_ABORT_RX_ARM_FAILED = 4,  /* HAL_UART_Receive_DMA() != HAL_OK       */
  BOOT_ABORT_UART_ERROR    = 5,  /* HAL aborted the receive after an error */
  BOOT_ABORT_DMA_OVERFLOW  = 6	 /* DMA Overflow Error */
} BootAbortReason;

typedef enum
{
  BOOT_MPU_NOT_CONFIGURED      = 0,
  BOOT_MPU_GUARD_ENABLED       = 1,
  BOOT_MPU_ERR_NO_MPU          = 2,  /* MPU_TYPE.DREGION == 0              */
  BOOT_MPU_ERR_MISALIGNED      = 3,  /* stack bottom not guard-aligned     */
  BOOT_MPU_ERR_OVERLAPS_HEAP   = 4,  /* guard would overlap the linker heap
                                        reservation or the current heap    */
  BOOT_MPU_ERR_ALREADY_ENABLED = 5   /* someone else owns the MPU          */
} BootMpuStatus;

typedef enum
{
  BOOT_FAULT_HARD      = 1,
  BOOT_FAULT_MEMMANAGE = 2,
  BOOT_FAULT_BUS       = 3
} BootFaultType;

/* gBootFault.flags */
#define BOOT_FAULT_F_MMFAR_VALID    (1u << 0)
#define BOOT_FAULT_F_BFAR_VALID     (1u << 1)
#define BOOT_FAULT_F_FRAME_READ     (1u << 2)  /* stacked_pc/lr/xpsr valid  */
#define BOOT_FAULT_F_STACKING_ERR   (1u << 3)  /* MSTKERR or STKERR set     */
#define BOOT_FAULT_F_SP_BELOW_STACK (1u << 4)  /* frame SP < stack bottom   */
#define BOOT_FAULT_F_USED_PSP       (1u << 5)

#define BOOT_FAULT_MAGIC            0xFA017DA7u

typedef struct
{
  uint32_t magic;          /* BOOT_FAULT_MAGIC once the snapshot is complete */
  uint32_t type;           /* BootFaultType of the first fault               */
  uint32_t cfsr;
  uint32_t hfsr;
  uint32_t mmfar;          /* only if BOOT_FAULT_F_MMFAR_VALID               */
  uint32_t bfar;           /* only if BOOT_FAULT_F_BFAR_VALID                */
  uint32_t stacked_pc;     /* only if BOOT_FAULT_F_FRAME_READ                */
  uint32_t stacked_lr;
  uint32_t stacked_xpsr;
  uint32_t exc_return;
  uint32_t msp;            /* SP values at handler entry (before switching)  */
  uint32_t psp;
  uint32_t boot_state;     /* gBootloaderStates                              */
  uint32_t image_idx;      /* gBootloaderData.ImageIdx                       */
  uint32_t flags;
  uint32_t entries;        /* >1 means a fault occurred inside the capture   */
  uint32_t nested_type;
} BootFaultSnapshot;

typedef struct
{
  /* Q1: did the binary fit? */
  uint32_t image_capacity;     /* sizeof(gBootloaderData.ImageBuffer)        */
  uint32_t advertised_size;    /* last decoded size field                    */
  uint32_t size_rejects;

  /* Q2: how long did the payload take? (valid when xfer_ok_count advanced) */
  uint32_t xfer_attempt;       /* attempt number == marker ID - BASE         */
  uint32_t xfer_active;
  uint32_t xfer_ok_count;
  uint32_t xfer_last_bytes;
  uint32_t xfer_last_cycles;   /* DWT cycles, first arm -> last chunk        */
  uint32_t xfer_last_ms;

  /* Q3: where did it stall / fail? */
  uint32_t abort_count;
  uint32_t first_abort_reason;
  uint32_t first_abort_state;
  uint32_t first_abort_idx;
  uint32_t last_abort_reason;  /* BootAbortReason                            */
  uint32_t last_abort_state;
  uint32_t last_abort_idx;
  uint32_t bounds_idx;
  uint32_t bounds_len;
  uint32_t bounds_cap;
  uint32_t rx_arm_fail_count;
  uint32_t rx_arm_last_status; /* HAL_StatusTypeDef                          */
  uint32_t rx_arm_last_state;
  uint32_t rx_arm_last_idx;
  uint32_t uart_error_count;
  uint32_t uart_last_error;    /* HAL_UART_ERROR_xxx flags                   */
  uint32_t uart_last_state;
  uint32_t uart_last_idx;
  uint32_t uart_last_rx_aborted;
  uint32_t dma_error_count;
  uint32_t dma_last_error;     /* HAL_DMA_ERROR_xxx flags                   */
  uint32_t dma_last_state;
  uint32_t dma_last_idx;
  uint32_t last_progress_tick; /* HAL tick of last completed chunk           */
  uint32_t bytes_remaining;    /* advertised size - bytes received so far    */
  uint32_t state_changes;

  /* Stack / MPU */
  uint32_t stack_bottom;       /* _estack - _Min_Stack_Size                  */
  uint32_t stack_top;          /* _estack                                    */
  uint32_t stack_size;         /* _Min_Stack_Size                            */
  uint32_t stack_min_remaining;
  uint32_t stack_warn_level;   /* thresholds crossed: 1/2, 1/4, 1/8 of size  */
  uint32_t mpu_status;         /* BootMpuStatus                              */
  uint32_t mpu_guard_base;
  uint32_t mpu_guard_size;
} BootDiagStatus;

extern volatile BootDiagStatus    gBootDiag;
extern volatile BootFaultSnapshot gBootFault;

/*---------------------------------------------------------------------------
 * API
 *-------------------------------------------------------------------------*/
void BootDiag_StackFill(void);   /* first statement of main()               */
void BootDiag_Init(void);        /* after clocks + RTT: SystemView, MPU     */
void BootDiag_Poll(void);        /* main loop: stack low-water (100 ms)     */
void BootDiag_MpuDisable(void);  /* before jumping to the application       */
void BootDiag_SendSysDesc(void); /* from SystemView's system-desc callback   */
void BootDiag_ConsoleWrite(const char *ptr, int len); /* _write(): printf -> SystemView */

void BootDiag_SizeAdvertised(uint32_t size, uint32_t capacity);
void BootDiag_SizeRejected(uint32_t size, uint32_t capacity);
void BootDiag_TransferStart(uint32_t size);
void BootDiag_TransferDone(uint32_t bytes);                 /* ISR context */
void BootDiag_BytesLeft(uint32_t remaining);                /* ISR context */
void BootDiag_TransferAbort(BootAbortReason reason, uint32_t state, uint32_t idx);
void BootDiag_HandshakeReset(BootAbortReason reason, uint32_t state);
void BootDiag_ChunkBounds(uint32_t idx, uint32_t len, uint32_t capacity);
void BootDiag_RxArmFailed(uint32_t hal_status, uint32_t state, uint32_t idx);
void BootDiag_UartError(uint32_t error_flags, uint32_t state, uint32_t idx,
                        bool rx_aborted);                   /* ISR context */
void BootDiag_DmaError(uint32_t error_flags, uint32_t state, uint32_t idx);
/* Every gBootloaderStates transition (BootloaderState values:
 * 0 ACK, 1 SIZE, 2 EXPECTED_CRC, 3 IMAGE, 4 CONFIRM_CRC). */
void BootDiag_StateChange(uint32_t from, uint32_t to, uint32_t idx);
void BootDiag_ChunkDoneEvt(uint32_t idx);
void BootDiag_ChunkArmedEvt(uint32_t idx);
void BootDiag_EraseStart(const FLASH_EraseInitTypeDef *erase);
void BootDiag_EraseStop(HAL_StatusTypeDef status, uint32_t pageError);
void BootDiag_WriteStart(uint32_t address, uint32_t bytes);
void BootDiag_WriteStop(HAL_StatusTypeDef status, uint32_t nextAddress);

#if BOOT_DIAG_TRACE_CHUNK_GAPS
  #define BOOT_DIAG_CHUNK_DONE(idx)   BootDiag_ChunkDoneEvt(idx)
  #define BOOT_DIAG_CHUNK_ARMED(idx)  BootDiag_ChunkArmedEvt(idx)
#else
  #define BOOT_DIAG_CHUNK_DONE(idx)   ((void)(idx))
  #define BOOT_DIAG_CHUNK_ARMED(idx)  ((void)(idx))
#endif

#if BOOT_DIAG_TRACE_USART_ISR || BOOT_DIAG_TRACE_DMA_ISR || BOOT_DIAG_TRACE_RX_CALLBACK
  #include "SEGGER_SYSVIEW.h"
#endif

#if BOOT_DIAG_TRACE_DMA_ISR
  #define BOOT_DIAG_DMA_ISR_ENTER()   SEGGER_SYSVIEW_RecordEnterISR()
  #define BOOT_DIAG_DMA_ISR_EXIT()    SEGGER_SYSVIEW_RecordExitISR()
#else
  #define BOOT_DIAG_DMA_ISR_ENTER()   ((void)0)
  #define BOOT_DIAG_DMA_ISR_EXIT()    ((void)0)
#endif

#if BOOT_DIAG_TRACE_RX_CALLBACK
  #define BOOT_DIAG_RX_CB_START()     SEGGER_SYSVIEW_MarkStart(BOOT_MARKER_UART_RX_CPLT)
  #define BOOT_DIAG_RX_CB_STOP()      SEGGER_SYSVIEW_MarkStop(BOOT_MARKER_UART_RX_CPLT)
#else
  #define BOOT_DIAG_RX_CB_START()     ((void)0)
  #define BOOT_DIAG_RX_CB_STOP()      ((void)0)
#endif

#if BOOT_DIAG_TRACE_USART_ISR
  #define BOOT_DIAG_ISR_ENTER()       SEGGER_SYSVIEW_RecordEnterISR()
  #define BOOT_DIAG_ISR_EXIT()        SEGGER_SYSVIEW_RecordExitISR()
#else
  #define BOOT_DIAG_ISR_ENTER()       ((void)0)
  #define BOOT_DIAG_ISR_EXIT()        ((void)0)
#endif

/*---------------------------------------------------------------------------
 * Bootloader receive helpers (boot_diag.c)
 *-------------------------------------------------------------------------*/
/* Receive capacity derived from the actual array, not from MAX_BUFFER_SIZE. */
#define BOOT_IMAGE_CAPACITY sizeof(gBootloaderData.ImageBuffer)
#define BOOT_CHUNK_SIZE       BOOT_IMAGE_CAPACITY

extern uint8_t gBootAck;                 /* 1-byte handshake receive buffer */

void Boot_SetState(BootloaderState next);
bool Boot_ArmRx(uint8_t *buf, uint16_t len);
void Boot_ResetToHandshake(BootAbortReason reason);
void Boot_ArmNextChunk(void);
void Boot_PollRecovery(void);

/*---------------------------------------------------------------------------
 * Fault entry
 *
 * Used as the only statement of a fault handler that is declared
 * __attribute__((naked)). It touches no stack: it passes MSP, PSP,
 * EXC_RETURN and the fault type in r0..r3, moves SP onto a private fault
 * stack and branches to BootDiag_FaultCapture(), which never returns.
 *-------------------------------------------------------------------------*/
#define BOOT_DIAG_STR_(x) #x
#define BOOT_DIAG_STR(x)  BOOT_DIAG_STR_(x)

#define BOOT_DIAG_FAULT_ENTRY(type_num)                                              \
  __asm volatile(                                                                    \
    "mrs   r0, msp                                                       \n\t"     \
    "mrs   r1, psp                                                       \n\t"     \
    "mov   r2, lr                                                        \n\t"     \
    "movs  r3, #" BOOT_DIAG_STR(type_num) "                              \n\t"     \
    "movw  r12, #:lower16:(gBootDiagFaultStack+" BOOT_DIAG_STR(BOOT_DIAG_FAULT_STACK_BYTES) ") \n\t" \
    "movt  r12, #:upper16:(gBootDiagFaultStack+" BOOT_DIAG_STR(BOOT_DIAG_FAULT_STACK_BYTES) ") \n\t" \
    "mov   sp, r12                                                       \n\t"     \
    "b     BootDiag_FaultCapture                                         \n\t")

void BootDiag_FaultCapture(uint32_t msp, uint32_t psp, uint32_t exc_return,
                           uint32_t type) __attribute__((noreturn));

#endif /* INC_BOOT_DIAG_H_ */
