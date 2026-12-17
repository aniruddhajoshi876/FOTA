/*
 * boot_diag.c
 *
 * See boot_diag.h. SystemView is only used from the transfer/stack paths;
 * the fault path (BootDiag_FaultCapture) uses neither SystemView nor printf.
 */

#include "boot_diag.h"
#include "main.h"
#include "bootloader.h"
#include "SEGGER_SYSVIEW.h"

#include <stddef.h>

/*---------------------------------------------------------------------------
 * Linker symbols (STM32G491RETX_FLASH.ld). _Min_Stack_Size / _Min_Heap_Size
 * are absolute symbols: their *address* is the configured size.
 *-------------------------------------------------------------------------*/
extern uint32_t _estack;
extern uint32_t _Min_Stack_Size;
extern uint32_t _Min_Heap_Size;
extern uint32_t _end;
extern void *_sbrk(ptrdiff_t incr);

#define LD_ESTACK          ((uint32_t)&_estack)
#define LD_STACK_SIZE      ((uint32_t)&_Min_Stack_Size)
#define LD_HEAP_SIZE       ((uint32_t)&_Min_Heap_Size)
#define LD_STACK_BOTTOM    (LD_ESTACK - LD_STACK_SIZE)
#define LD_HEAP_RESV_END   ((uint32_t)&_end + LD_HEAP_SIZE)
#define RAM_START          (0x20000000u)

#define STACK_POLL_MS      100u
#define STACK_FILL_MARGIN  32u      /* bytes left untouched below live SP   */

volatile BootDiagStatus    gBootDiag;
volatile BootFaultSnapshot gBootFault;

/* Fault-handler stack, referenced by name from BOOT_DIAG_FAULT_ENTRY. */
__attribute__((aligned(8), used))
uint8_t gBootDiagFaultStack[BOOT_DIAG_FAULT_STACK_BYTES];

/*---------------------------------------------------------------------------
 * SystemView modules. Each description must fit SEGGER_SYSVIEW_MAX_STRING_LEN.
 *
 * SystemView V4.10b decodes module events from %APPDATA%\SEGGER\SYSVIEW_<M>.txt
 * (one per "M=" name below), not from these strings. Without the file it keeps
 * re-requesting the module and the recording becomes very slow. After changing
 * a string, update tools/sysview_desc/SYSVIEW_<M>.txt and copy it there.
 *-------------------------------------------------------------------------*/
#define DESC_END   "M=BootEnd, 0 XferDone Try=%u Bytes=%u, 1 XferAbort Try=%u Why=%u Idx=%u, 2 HandshakeReset Why=%u State=%u"
#define DESC_ERR   "M=BootErr, 0 ChunkBounds I=%u L=%u C=%u, 1 RxArmFail H=%u S=%u I=%u, 2 UartError E=%x S=%u I=%u, 3 DmaError E=%x S=%u I=%u"
#define DESC_MEM   "M=BootMem, 0 StackLow Left=%u Limit=%u, 1 MpuGuard Status=%u Base=%x Size=%u, 2 StackInfo Bottom=%x Size=%u"
#define DESC_CHUNK "M=BootChunk, 0 ChunkDone Idx=%u, 1 ChunkArmed Idx=%u"
#define DESC_STATE "M=BootState, 0 StateChange From=%u To=%u Idx=%u"

_Static_assert(sizeof(DESC_END)   <= SEGGER_SYSVIEW_MAX_STRING_LEN, "DESC_END too long");
_Static_assert(sizeof(DESC_ERR)   <= SEGGER_SYSVIEW_MAX_STRING_LEN, "DESC_ERR too long");
_Static_assert(sizeof(DESC_MEM)   <= SEGGER_SYSVIEW_MAX_STRING_LEN, "DESC_MEM too long");
_Static_assert(sizeof(DESC_CHUNK) <= SEGGER_SYSVIEW_MAX_STRING_LEN, "DESC_CHUNK too long");
_Static_assert(sizeof(DESC_STATE) <= SEGGER_SYSVIEW_MAX_STRING_LEN, "DESC_STATE too long");
_Static_assert(BOOT_DIAG_MPU_GUARD_SIZE == 256u, "update MPU_REGION_SIZE_xxx below");

static SEGGER_SYSVIEW_MODULE sModEnd   = { DESC_END,   3, 0, NULL, NULL };
static SEGGER_SYSVIEW_MODULE sModErr   = { DESC_ERR,   4, 0, NULL, NULL };
static SEGGER_SYSVIEW_MODULE sModMem   = { DESC_MEM,   3, 0, NULL, NULL };
static SEGGER_SYSVIEW_MODULE sModChunk = { DESC_CHUNK, 2, 0, NULL, NULL };
static SEGGER_SYSVIEW_MODULE sModState = { DESC_STATE, 1, 0, NULL, NULL };

#define EVT(mod, n)  ((mod).EventOffset + (n))

/* SystemView Data Plot channel IDs */
#define DATA_ID_BYTES_LEFT  0u
#define DATA_ID_BOOT_STATE  1u

/* printf mirror (BootDiag_ConsoleWrite): one line collected, then sent. */
static volatile bool     sSysviewReady;
static char              sConsoleLine[SEGGER_SYSVIEW_MAX_STRING_LEN];
static uint32_t          sConsoleLen;

static volatile uint32_t sXferStartCycles;
static volatile uint32_t sXferStartTick;
static uint32_t          sLastStackPoll;
static uint32_t          sLastHeartbeat;

/*---------------------------------------------------------------------------
 * Small helpers
 *-------------------------------------------------------------------------*/
static inline uint32_t irq_save(void)
{
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  return primask;
}

static inline void irq_restore(uint32_t primask)
{
  __set_PRIMASK(primask);
}

/*---------------------------------------------------------------------------
 * Stack fill / low-water
 *-------------------------------------------------------------------------*/
__attribute__((noinline))
void BootDiag_StackFill(void)
{
  /* Fill [stack bottom, live SP - margin). Everything at or above SP,
   * including this function's own frame and main()'s frame, is preserved. */
  volatile uint32_t *p   = (volatile uint32_t *)LD_STACK_BOTTOM;
  const uint32_t     lim = __get_MSP() - STACK_FILL_MARGIN;

  while ((uint32_t)p < lim)
  {
    *p++ = BOOT_DIAG_STACK_FILL;
  }
}

static void StackCheck(void)
{
  const uint32_t bottom = gBootDiag.stack_bottom;
  const uint32_t size   = gBootDiag.stack_size;
  const volatile uint32_t *p = (const volatile uint32_t *)bottom;

  while (((uint32_t)p < gBootDiag.stack_top) && (*p == BOOT_DIAG_STACK_FILL))
  {
    p++;
  }

  const uint32_t remaining = (uint32_t)p - bottom;
  if (remaining < gBootDiag.stack_min_remaining)
  {
    gBootDiag.stack_min_remaining = remaining;
  }

  /* Thresholds at 1/2, 1/4, 1/8 of the reserved stack: one warning each. */
  uint32_t level = 0u;
  if (remaining < size / 2u) { level = 1u; }
  if (remaining < size / 4u) { level = 2u; }
  if (remaining < size / 8u) { level = 3u; }

  while (gBootDiag.stack_warn_level < level)
  {
    gBootDiag.stack_warn_level++;
    const uint32_t limit = size >> gBootDiag.stack_warn_level;
    SEGGER_SYSVIEW_RecordU32x2(EVT(sModMem, 0), remaining, limit);
    SEGGER_SYSVIEW_WarnfHost("Stack low: %u bytes left (< %u)", remaining, limit);
  }
}

/* Replay reset evidence after a trace overflow or host reconnect. */
static void ReportHandshakeResets(void)
{
  const uint32_t count = gBootDiag.abort_count;
  if (count == 0u)
  {
    return;
  }
  SEGGER_SYSVIEW_PrintfHost("FirstReset Why=%u State=%u Idx=%u",
                            gBootDiag.first_abort_reason, gBootDiag.first_abort_state,
                            gBootDiag.first_abort_idx);
  SEGGER_SYSVIEW_PrintfHost("LastReset Count=%u Why=%u State=%u Idx=%u", count,
                            gBootDiag.last_abort_reason, gBootDiag.last_abort_state,
                            gBootDiag.last_abort_idx);
}

void BootDiag_Poll(void)
{
  /* SystemView only reads host commands (start, module descriptions...)
   * while it records an event. A bare-metal loop that is idle records
   * nothing, so poll the down-buffer here (one RTT index compare when empty). */
  (void)SEGGER_SYSVIEW_IsStarted();

  const uint32_t now = HAL_GetTick();

#if BOOT_DIAG_HEARTBEAT_MS
  if ((now - sLastHeartbeat) >= BOOT_DIAG_HEARTBEAT_MS)
  {
    sLastHeartbeat = now;
    SEGGER_SYSVIEW_RecordSystime();
    ReportHandshakeResets();
  }
#endif

  if ((now - sLastStackPoll) >= STACK_POLL_MS)
  {
    sLastStackPoll = now;
    StackCheck();
  }
}

/*---------------------------------------------------------------------------
 * MPU stack guard
 *-------------------------------------------------------------------------*/
static BootMpuStatus MpuGuardSetup(uint32_t *base_out)
{
  const uint32_t guard_size = BOOT_DIAG_MPU_GUARD_SIZE;
  const uint32_t bottom     = LD_STACK_BOTTOM;
  const uint32_t guard_base = bottom - guard_size;
  *base_out = guard_base;

  if (((MPU->TYPE & MPU_TYPE_DREGION_Msk) >> MPU_TYPE_DREGION_Pos) == 0u)
  {
    return BOOT_MPU_ERR_NO_MPU;
  }
  if ((MPU->CTRL & MPU_CTRL_ENABLE_Msk) != 0u)
  {
    return BOOT_MPU_ERR_ALREADY_ENABLED;
  }
  if ((bottom & (guard_size - 1u)) != 0u)
  {
    return BOOT_MPU_ERR_MISALIGNED;
  }
  /* Guard must not overlap the linker's heap reservation or the heap
   * already handed out by _sbrk (newlib's stdout buffer lives there). */
  if ((guard_base < LD_HEAP_RESV_END) || ((uint32_t)_sbrk(0) > guard_base))
  {
    return BOOT_MPU_ERR_OVERLAPS_HEAP;
  }

  MPU_Region_InitTypeDef r = {0};
  r.Enable           = MPU_REGION_ENABLE;
  r.Number           = MPU_REGION_NUMBER7;
  r.BaseAddress      = guard_base;
  r.Size             = MPU_REGION_SIZE_256B;
  r.SubRegionDisable = 0x00;
  r.TypeExtField     = MPU_TEX_LEVEL0;
  r.AccessPermission = MPU_REGION_NO_ACCESS;
  r.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;
  r.IsShareable      = MPU_ACCESS_SHAREABLE;
  r.IsCacheable      = MPU_ACCESS_CACHEABLE;
  r.IsBufferable     = MPU_ACCESS_NOT_BUFFERABLE;

  HAL_MPU_Disable();
  HAL_MPU_ConfigRegion(&r);
  /* PRIVDEFENA: default map everywhere else. HFNMIENA=0: MPU off in HardFault. */
  HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
  return BOOT_MPU_GUARD_ENABLED;
}

void BootDiag_MpuDisable(void)
{
  HAL_MPU_Disable();
}

/*---------------------------------------------------------------------------
 * Init
 *-------------------------------------------------------------------------*/
void BootDiag_Init(void)
{
  gBootDiag.image_capacity      = sizeof(gBootloaderData.ImageBuffer);
  gBootDiag.stack_top           = LD_ESTACK;
  gBootDiag.stack_size          = LD_STACK_SIZE;
  gBootDiag.stack_bottom        = LD_STACK_BOTTOM;
  gBootDiag.stack_min_remaining = LD_STACK_SIZE;
  gBootDiag.mpu_guard_size      = BOOT_DIAG_MPU_GUARD_SIZE;

  /* Timestamps come from DWT->CYCCNT. Make sure trace is enabled even if
   * the probe did not set TRCENA; SEGGER_SYSVIEW_Conf() then enables CYCCNT. */
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;

  SEGGER_SYSVIEW_Conf();                 /* SEGGER_SYSVIEW_Config_NoOS.c */
  SEGGER_SYSVIEW_RegisterModule(&sModEnd);
  SEGGER_SYSVIEW_RegisterModule(&sModErr);
  SEGGER_SYSVIEW_RegisterModule(&sModMem);
  SEGGER_SYSVIEW_RegisterModule(&sModChunk);
  SEGGER_SYSVIEW_RegisterModule(&sModState);
  SEGGER_SYSVIEW_Start();
  sSysviewReady = true;                  /* printf may now be mirrored */

  uint32_t guard_base = 0u;
  const BootMpuStatus mpu = MpuGuardSetup(&guard_base);
  gBootDiag.mpu_status     = (uint32_t)mpu;
  gBootDiag.mpu_guard_base = guard_base;

  /* Route MemManage and BusFault to their own handlers (not HardFault). */
  SCB->SHCSR |= SCB_SHCSR_MEMFAULTENA_Msk | SCB_SHCSR_BUSFAULTENA_Msk;
  __DSB();
  __ISB();

  SEGGER_SYSVIEW_RecordU32x2(EVT(sModMem, 2), gBootDiag.stack_bottom, gBootDiag.stack_size);
  SEGGER_SYSVIEW_RecordU32x3(EVT(sModMem, 1), (uint32_t)mpu, guard_base, BOOT_DIAG_MPU_GUARD_SIZE);
  if (mpu != BOOT_MPU_GUARD_ENABLED)
  {
    SEGGER_SYSVIEW_WarnfHost("MPU stack guard not enabled (status %u)", (uint32_t)mpu);
  }

  SEGGER_SYSVIEW_NameMarker(BOOT_MARKER_IMAGE_RX_ABORT, "ImageRx ABORTED");
  sLastStackPoll = HAL_GetTick();
  StackCheck();
}

/*---------------------------------------------------------------------------
 * printf mirror. Called from _write() with the same bytes that go to RTT
 * channel 0. Complete lines (CR/LF stripped) become SystemView "Print"
 * messages in the Events list and Terminal. Lines longer than the SystemView
 * string limit are sent in pieces. Output before BootDiag_Init() is RTT only.
 *-------------------------------------------------------------------------*/
static void ConsoleFlush(void)
{
  if (sConsoleLen != 0u)
  {
    sConsoleLine[sConsoleLen] = '\0';
    SEGGER_SYSVIEW_Print(sConsoleLine);
    sConsoleLen = 0u;
  }
}

void BootDiag_ConsoleWrite(const char *ptr, int len)
{
  if (!sSysviewReady || (ptr == NULL) || (len <= 0))
  {
    return;
  }

  const uint32_t pm = irq_save();         /* line buffer is shared state */
  for (int i = 0; i < len; i++)
  {
    const char c = ptr[i];
    if (c == '\n')
    {
      ConsoleFlush();
    }
    else if (c != '\r')
    {
      sConsoleLine[sConsoleLen++] = c;
      if (sConsoleLen >= (sizeof(sConsoleLine) - 1u))
      {
        ConsoleFlush();
      }
    }
  }
  irq_restore(pm);
}

/*---------------------------------------------------------------------------
 * Handshake / transfer events
 *-------------------------------------------------------------------------*/
void BootDiag_SizeAdvertised(uint32_t size, uint32_t capacity)
{
  gBootDiag.advertised_size = size;
  SEGGER_SYSVIEW_PrintfHost("SizeAdvertised Size=%u Cap=%u", size, capacity);
}

void BootDiag_SizeRejected(uint32_t size, uint32_t capacity)
{
  gBootDiag.size_rejects++;
  SEGGER_SYSVIEW_ErrorfHost("Image size %u rejected (buffer %u)", size, capacity);
}

static void ReportBootState(uint32_t state)
{
  static const char *const labels[] = {
    [ACK] = "State: ACK",
    [SIZE] = "State: SIZE",
    [EXPECTED_CRC] = "State: EXPECTED_CRC",
    [IMAGE] = "State: IMAGE",
    [CONFIRM_CRC] = "State: CONFIRM_CRC",
    [BOOTLOADER] = "State: BOOTLOADER"
  };
  float value = (float)state;
  SEGGER_SYSVIEW_DATA_SAMPLE sample = { .ID = DATA_ID_BOOT_STATE, .pValue.pFloat = &value };
  SEGGER_SYSVIEW_SampleData(&sample);
  SEGGER_SYSVIEW_Print(state < sizeof(labels) / sizeof(labels[0]) ? labels[state] : "State: UNKNOWN");
}

/* Called from _cbSendSystemDesc(), so the plot is re-registered on every
 * host connect. */
void BootDiag_SendSysDesc(void)
{
#if BOOT_DIAG_TRACE_RX_CALLBACK
  SEGGER_SYSVIEW_NameMarker(BOOT_MARKER_UART_RX_CPLT, "HAL_UART_RxCpltCallback");
#endif

  SEGGER_SYSVIEW_DATA_REGISTER state = {
    .ID = DATA_ID_BOOT_STATE,
    .DataType = SEGGER_SYSVIEW_TYPE_FLOAT,
    .RangeMin = ACK,
    .RangeMax = BOOTLOADER,
    .ScalingFactor = 1.0f,
    .sName = "BootState",
    .sUnit = ""
  };
  SEGGER_SYSVIEW_RegisterData(&state);
  ReportBootState(gBootloaderStates);
  ReportHandshakeResets();
#if BOOT_DIAG_TRACE_BYTES_LEFT
  SEGGER_SYSVIEW_DATA_REGISTER r = {0};
  r.ID            = DATA_ID_BYTES_LEFT;
  r.DataType      = SEGGER_SYSVIEW_TYPE_FLOAT;  /* SampleData() always sends a float */
  r.RangeMin      = 0;
  r.RangeMax      = (I32)sizeof(gBootloaderData.ImageBuffer);
  r.ScalingFactor = 1.0f;
  r.sName         = "BytesLeft";
  r.sUnit         = "B";
  SEGGER_SYSVIEW_RegisterData(&r);
#endif
}

/* Bytes still to arrive. Main context at transfer start, ISR per chunk. */
void BootDiag_BytesLeft(uint32_t remaining)
{
  gBootDiag.bytes_remaining = remaining;
#if BOOT_DIAG_TRACE_BYTES_LEFT
  float value = (float)remaining;               /* exact below 2^24 */
  SEGGER_SYSVIEW_DATA_SAMPLE s;
  s.ID            = DATA_ID_BYTES_LEFT;
  s.pValue.pFloat = &value;
  SEGGER_SYSVIEW_SampleData(&s);
#endif
}

void BootDiag_TransferStart(uint32_t size)
{
  const uint32_t attempt = gBootDiag.xfer_attempt + 1u;
  const uint32_t marker  = BOOT_MARKER_IMAGE_RX_BASE + attempt;

  gBootDiag.xfer_attempt = attempt;
  SEGGER_SYSVIEW_PrintfHost("XferStart Try=%u Size=%u", attempt, size);
  SEGGER_SYSVIEW_NameMarker(marker, "ImageRx");
  BootDiag_BytesLeft(size);               /* plot starts at the full size */

  sXferStartTick    = HAL_GetTick();
  gBootDiag.xfer_active = 1u;
  sXferStartCycles  = DWT->CYCCNT;
  SEGGER_SYSVIEW_MarkStart(marker);       /* last thing before arming */
}

/* ISR context (HAL_UART_RxCpltCallback). */
void BootDiag_TransferDone(uint32_t bytes)
{
  const uint32_t cycles = DWT->CYCCNT;
  const uint32_t pm     = irq_save();
  const bool     active = (gBootDiag.xfer_active != 0u);
  gBootDiag.xfer_active = 0u;
  irq_restore(pm);

  if (!active)
  {
    return;
  }

  const uint32_t attempt = gBootDiag.xfer_attempt;
  SEGGER_SYSVIEW_MarkStop(BOOT_MARKER_IMAGE_RX_BASE + attempt);
  SEGGER_SYSVIEW_RecordU32x2(EVT(sModEnd, 0), attempt, bytes);

  gBootDiag.xfer_last_cycles = cycles - sXferStartCycles;
  gBootDiag.xfer_last_ms     = HAL_GetTick() - sXferStartTick;
  gBootDiag.xfer_last_bytes  = bytes;
  gBootDiag.xfer_ok_count++;
}

void BootDiag_TransferAbort(BootAbortReason reason, uint32_t state, uint32_t idx)
{
  const uint32_t pm     = irq_save();
  const bool     active = (gBootDiag.xfer_active != 0u);
  gBootDiag.xfer_active = 0u;
  irq_restore(pm);

  if (!active)
  {
    return;
  }

  /* Deliberately NO MarkStop on the attempt's marker: the interval stays
   * open and its ID is never reused, so it cannot read as a timing result. */
  const uint32_t attempt = gBootDiag.xfer_attempt;
  SEGGER_SYSVIEW_NameMarker(BOOT_MARKER_IMAGE_RX_ABORT, "ImageRx ABORTED");
  SEGGER_SYSVIEW_Mark(BOOT_MARKER_IMAGE_RX_ABORT);
  SEGGER_SYSVIEW_RecordU32x3(EVT(sModEnd, 1), attempt, (uint32_t)reason, idx);
  SEGGER_SYSVIEW_ErrorfHost("Image transfer %u ABORTED: reason %u, state %u, idx %u",
                            attempt, (uint32_t)reason, state, idx);
}

void BootDiag_HandshakeReset(BootAbortReason reason, uint32_t state)
{
  const uint32_t idx = gBootloaderData.ImageIdx;
  if (gBootDiag.abort_count == 0u)
  {
    gBootDiag.first_abort_reason = (uint32_t)reason;
    gBootDiag.first_abort_state  = state;
    gBootDiag.first_abort_idx    = idx;
  }
  gBootDiag.last_abort_reason = (uint32_t)reason;
  gBootDiag.last_abort_state  = state;
  gBootDiag.last_abort_idx    = idx;
  gBootDiag.abort_count++;
  SEGGER_SYSVIEW_PrintfHost("Reset Count=%u Why=%u State=%u Idx=%u", gBootDiag.abort_count,
                            (uint32_t)reason, state, idx);
  SEGGER_SYSVIEW_RecordU32x2(EVT(sModEnd, 2), (uint32_t)reason, state);
}

void BootDiag_ChunkBounds(uint32_t idx, uint32_t len, uint32_t capacity)
{
  gBootDiag.bounds_idx = idx;
  gBootDiag.bounds_len = len;
  gBootDiag.bounds_cap = capacity;
  SEGGER_SYSVIEW_RecordU32x3(EVT(sModErr, 0), idx, len, capacity);
  SEGGER_SYSVIEW_ErrorfHost("Chunk bounds: idx %u len %u cap %u", idx, len, capacity);
}

void BootDiag_RxArmFailed(uint32_t hal_status, uint32_t state, uint32_t idx)
{
  gBootDiag.rx_arm_fail_count++;
  gBootDiag.rx_arm_last_status = hal_status;
  gBootDiag.rx_arm_last_state  = state;
  gBootDiag.rx_arm_last_idx    = idx;
  SEGGER_SYSVIEW_RecordU32x3(EVT(sModErr, 1), hal_status, state, idx);
  SEGGER_SYSVIEW_ErrorfHost("HAL_UART_Receive_DMA failed: status %u state %u idx %u",
                            hal_status, state, idx);
}

/* ISR context (HAL_UART_ErrorCallback). */
void BootDiag_UartError(uint32_t error_flags, uint32_t state, uint32_t idx, bool rx_aborted)
{
  gBootDiag.uart_error_count++;
  gBootDiag.uart_last_error      = error_flags;
  gBootDiag.uart_last_state      = state;
  gBootDiag.uart_last_idx        = idx;
  gBootDiag.uart_last_rx_aborted = rx_aborted ? 1u : 0u;
  SEGGER_SYSVIEW_RecordU32x3(EVT(sModErr, 2), error_flags, state, idx);
  if ((error_flags & HAL_UART_ERROR_ORE) != 0u)
  {
    SEGGER_SYSVIEW_Error("!!! USART1 RX OVERRUN (ORE) !!!");
  }
}

void BootDiag_DmaError(uint32_t error_flags, uint32_t state, uint32_t idx)
{
  gBootDiag.dma_error_count++;
  gBootDiag.dma_last_error = error_flags;
  gBootDiag.dma_last_state = state;
  gBootDiag.dma_last_idx   = idx;
  SEGGER_SYSVIEW_RecordU32x3(EVT(sModErr, 3), error_flags, state, idx);
}

void BootDiag_StateChange(uint32_t from, uint32_t to, uint32_t idx)
{
  gBootDiag.state_changes++;
  ReportBootState(to);
  SEGGER_SYSVIEW_RecordU32x3(EVT(sModState, 0), from, to, idx);
}

void BootDiag_ChunkDoneEvt(uint32_t idx)
{
  gBootDiag.last_progress_tick = HAL_GetTick();
  SEGGER_SYSVIEW_RecordU32(EVT(sModChunk, 0), idx);
}

void BootDiag_ChunkArmedEvt(uint32_t idx)
{
  SEGGER_SYSVIEW_RecordU32(EVT(sModChunk, 1), idx);
}

enum {
  BOOT_MARKER_FLASH_ERASE = 0x0FFDu,
  BOOT_MARKER_FLASH_WRITE = 0x0FFEu
};

void BootDiag_EraseStart(const FLASH_EraseInitTypeDef *erase)
{
  /* Name both markers here so a recording started after boot can show them. */
  SEGGER_SYSVIEW_NameMarker(BOOT_MARKER_FLASH_ERASE, "Flash erase");
  SEGGER_SYSVIEW_NameMarker(BOOT_MARKER_FLASH_WRITE, "Flash write");
  SEGGER_SYSVIEW_PrintfHost("Erase addr=0x%x bank=1 page=%u pages=%u",
                            (unsigned)APP_START_ADDRESS, erase->Page, erase->NbPages);
  SEGGER_SYSVIEW_MarkStart(BOOT_MARKER_FLASH_ERASE);
}

void BootDiag_EraseStop(HAL_StatusTypeDef status, uint32_t pageError)
{
  SEGGER_SYSVIEW_MarkStop(BOOT_MARKER_FLASH_ERASE);
  if (status != HAL_OK || pageError != UINT32_MAX)
  {
    SEGGER_SYSVIEW_ErrorfHost("Erase failed status=%u page=0x%x",
                              (unsigned)status, pageError);
  }
}

void BootDiag_WriteStart(uint32_t address, uint32_t bytes)
{
  SEGGER_SYSVIEW_PrintfHost("Write addr=0x%x bytes=%u", address, bytes);
  SEGGER_SYSVIEW_MarkStart(BOOT_MARKER_FLASH_WRITE);
}

void BootDiag_WriteStop(HAL_StatusTypeDef status, uint32_t nextAddress)
{
  /* Stop timing before printing the error. */
  SEGGER_SYSVIEW_MarkStop(BOOT_MARKER_FLASH_WRITE);
  if (status != HAL_OK)
  {
    SEGGER_SYSVIEW_ErrorfHost("Write failed addr=0x%x status=%u",
                              nextAddress, (unsigned)status);
  }
}

/*---------------------------------------------------------------------------
 * Bootloader receive helpers (moved from main.c)
 *-------------------------------------------------------------------------*/
#define BOOT_RECOVERY_RETRY_MS (100u)

/* Shared with usart.c callbacks. */
extern UART_HandleTypeDef huart1;
extern volatile bool     RxReady;
extern volatile uint16_t gRxArmedLen;     /* length of the armed image chunk  */
extern volatile bool     gRxErrorAbort;   /* HAL aborted the receive (ORE...) */

uint8_t                  gBootAck = 0x0;  /* 1-byte handshake receive buffer  */
static bool              sRecoveryPending = false;
static BootAbortReason   sRecoveryReason  = BOOT_ABORT_NONE;
static uint32_t          sRecoveryTick    = 0;

/* Every state transition goes through here so SystemView sees all of them. */
void Boot_SetState(BootloaderState next)
{
  const BootloaderState prev = gBootloaderStates;
  gBootloaderStates = next;
  BootDiag_StateChange((uint32_t)prev, (uint32_t)next, gBootloaderData.ImageIdx);
}

/* Arm a receive and check the result. On failure the receive never started,
 * so no callback will come: schedule a recovery instead of waiting. */
bool Boot_ArmRx(uint8_t *buf, uint16_t len)
{
  HAL_StatusTypeDef st=0;
  if (gBootloaderStates != IMAGE)
  {
	st = HAL_UART_Receive_IT(&huart1, buf, len);
  }
  else
  {
	st = HAL_UARTEx_ReceiveToIdle_DMA(&huart1, buf, len);
	__HAL_DMA_DISABLE_IT(huart1.hdmarx, DMA_IT_HT);
  }


  if (st != HAL_OK)
  {
    BootDiag_RxArmFailed((uint32_t)st, (uint32_t)gBootloaderStates, gBootloaderData.ImageIdx);
    if (!sRecoveryPending)
    {
      sRecoveryPending = true;
      sRecoveryReason  = BOOT_ABORT_RX_ARM_FAILED;
      sRecoveryTick    = HAL_GetTick();
    }
    return false;
  }
  return true;
}

/* Fresh-handshake state: any receive is cancelled, all handshake fields and
 * the index are cleared, state is ACK and a 1-byte receive waits for 0xFF.
 * Bytes other than 0xFF are discarded in ACK, so the host can simply restart
 * the handshake. If re-arming fails, recovery is retried from the main loop. */
void Boot_ResetToHandshake(BootAbortReason reason)
{
  const uint32_t state = (uint32_t)gBootloaderStates;

  BootDiag_TransferAbort(reason, state, gBootloaderData.ImageIdx); /* no-op unless a transfer was running */
  BootDiag_HandshakeReset(reason, state);

  (void)HAL_UART_AbortReceive(&huart1);   /* RxState -> READY, no callback */
  RxReady       = false;
  gRxErrorAbort = false;
  gRxArmedLen   = 0u;

  for (uint32_t i = 0; i < sizeof(gBootloaderData.ImageSize); i++)   { gBootloaderData.ImageSize[i] = 0u; }
  for (uint32_t i = 0; i < sizeof(gBootloaderData.ExpectedCRC); i++) { gBootloaderData.ExpectedCRC[i] = 0u; }
  ImageSize = 0u;
  gBootloaderData.ImageIdx = 0u;
  Boot_SetState(ACK);
  printf("Reset to ACK state\r\n");

  gBootAck = 0x0;
  sRecoveryPending = false;
  (void)Boot_ArmRx(&gBootAck, sizeof(gBootAck));  /* sets sRecoveryPending again on failure */
}

/* Bounds-check, then arm the next image chunk. */

void Boot_ArmNextChunk(void)
{
  const uint32_t cap       = BOOT_IMAGE_CAPACITY;
  const uint32_t idx       = gBootloaderData.ImageIdx;
  const uint32_t size      = ImageSize;
  const uint32_t remaining = (size > idx) ? (size - idx) : 0u;
  const uint32_t len       = (remaining < BOOT_CHUNK_SIZE) ? remaining : BOOT_CHUNK_SIZE;

  /* Checked before the destination pointer is formed. len == 0 would make
   * HAL reject the call anyway, so treat it as the same violation. */
  if ((idx > cap) || (len > cap - idx) || (len == 0u))
  {
    BootDiag_ChunkBounds(idx, len, cap);
    Boot_ResetToHandshake(BOOT_ABORT_CHUNK_BOUNDS);
    return;
  }

  gRxArmedLen = (uint16_t)len;
  if (idx == 0u)
  {
    BootDiag_TransferStart(size);         /* immediately before the first arm */
  }

  if (gBootloaderStates == IMAGE)
  {
    if (Boot_ArmRx(gBootloaderData.DmaBuffer, (uint16_t)sizeof(gBootloaderData.DmaBuffer)))
    {
      BOOT_DIAG_CHUNK_ARMED(idx);
    }
    return;
  }

  if (Boot_ArmRx(&gBootloaderData.ImageBuffer[idx], (uint16_t)len))
  {
    BOOT_DIAG_CHUNK_ARMED(idx);
  }
}

/* Main loop: start over after a receive HAL aborted (no RxCplt will come)
 * or retry a fresh handshake periodically after a failed arm. */
void Boot_PollRecovery(void)
{
	if ((huart1.ErrorCode & HAL_UART_ERROR_ORE)) //hardware buffer has overrun
	{
	    gRxErrorAbort = true;
	    printf("UART Overrun Error\r\n");
	}

  if (sRecoveryPending && ((HAL_GetTick() - sRecoveryTick) >= BOOT_RECOVERY_RETRY_MS))
  {
    sRecoveryTick = HAL_GetTick();
    Boot_ResetToHandshake(sRecoveryReason);
	printf("Recovery Reason: %u", sRecoveryReason);
  }
}

/*---------------------------------------------------------------------------
 * Fault capture. Runs on gBootDiagFaultStack, entered from
 * BOOT_DIAG_FAULT_ENTRY with r0=MSP, r1=PSP, r2=EXC_RETURN, r3=type.
 * No SystemView, no printf, no HAL.
 *-------------------------------------------------------------------------*/
__attribute__((noreturn, used))
void BootDiag_FaultCapture(uint32_t msp, uint32_t psp, uint32_t exc_return, uint32_t type)
{
  volatile BootFaultSnapshot *f = &gBootFault;

  if (f->entries++ != 0u)
  {
    /* Fault inside the capture itself: keep the first snapshot. */
    f->nested_type = type;
    for (;;) { }
  }

  const uint32_t cfsr = SCB->CFSR;
  uint32_t flags = 0u;

  f->type       = type;
  f->cfsr       = cfsr;
  f->hfsr       = SCB->HFSR;
  f->exc_return = exc_return;
  f->msp        = msp;
  f->psp        = psp;

  if ((cfsr & SCB_CFSR_MMARVALID_Msk) != 0u)
  {
    f->mmfar = SCB->MMFAR;
    flags |= BOOT_FAULT_F_MMFAR_VALID;
  }
  if ((cfsr & SCB_CFSR_BFARVALID_Msk) != 0u)
  {
    f->bfar = SCB->BFAR;
    flags |= BOOT_FAULT_F_BFAR_VALID;
  }

  /* Exception frame: which stack, how big, and is it safe to read? */
  const bool     use_psp    = ((exc_return & 0x4u) != 0u);
  const uint32_t sp         = use_psp ? psp : msp;
  const uint32_t frame_size = ((exc_return & 0x10u) == 0u) ? 0x68u : 0x20u; /* FP ext. frame */
  const bool     stack_err  = ((cfsr & (SCB_CFSR_MSTKERR_Msk | SCB_CFSR_STKERR_Msk)) != 0u);
  const bool     aligned    = ((sp & 0x3u) == 0u);
  const bool     in_ram     = (sp >= RAM_START) && (sp <= LD_ESTACK - frame_size);
  bool           in_guard   = false;

  if (use_psp)                                  { flags |= BOOT_FAULT_F_USED_PSP; }
  if (stack_err)                                { flags |= BOOT_FAULT_F_STACKING_ERR; }
  if (!use_psp && (sp < LD_STACK_BOTTOM))       { flags |= BOOT_FAULT_F_SP_BELOW_STACK; }

  if (gBootDiag.mpu_status == (uint32_t)BOOT_MPU_GUARD_ENABLED)
  {
    const uint32_t g0 = gBootDiag.mpu_guard_base;
    const uint32_t g1 = g0 + gBootDiag.mpu_guard_size;
    in_guard = (sp < g1) && ((sp + frame_size) > g0);
  }

  if (!stack_err && aligned && in_ram && !in_guard)
  {
    const volatile uint32_t *frame = (const volatile uint32_t *)sp;
    f->stacked_lr   = frame[5];
    f->stacked_pc   = frame[6];
    f->stacked_xpsr = frame[7];
    flags |= BOOT_FAULT_F_FRAME_READ;
  }

  f->boot_state = (uint32_t)gBootloaderStates;
  f->image_idx  = gBootloaderData.ImageIdx;
  f->flags      = flags;
  __DSB();
  f->magic      = BOOT_FAULT_MAGIC;
  __DSB();

  for (;;) { }
}
