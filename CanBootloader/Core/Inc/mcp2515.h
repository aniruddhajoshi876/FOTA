/**
 ******************************************************************************
 * @file    mcp2515.h
 * @brief   Driver for the Microchip MCP2515 stand-alone CAN controller (SPI).
 *          Reference: Microchip DS20001801J.
 *
 *          SPI requirements: mode 0,0 or 1,1, 8-bit frames, MSB first,
 *          SCK <= 10 MHz, software-controlled CS.
 ******************************************************************************
 */
#ifndef __MCP2515_H__
#define __MCP2515_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include <stdint.h>
#include <stdbool.h>

/* ---------------------------------------------------------------------------
 * SPI instructions (Table 12-1)
 * ------------------------------------------------------------------------- */
#define MCP2515_CMD_RESET           0xC0U
#define MCP2515_CMD_READ            0x03U
#define MCP2515_CMD_READ_RXB0_SIDH  0x90U
#define MCP2515_CMD_READ_RXB0_D0    0x92U
#define MCP2515_CMD_READ_RXB1_SIDH  0x94U
#define MCP2515_CMD_READ_RXB1_D0    0x96U
#define MCP2515_CMD_WRITE           0x02U
#define MCP2515_CMD_LOAD_TXB0_SIDH  0x40U
#define MCP2515_CMD_LOAD_TXB0_D0    0x41U
#define MCP2515_CMD_LOAD_TXB1_SIDH  0x42U
#define MCP2515_CMD_LOAD_TXB1_D0    0x43U
#define MCP2515_CMD_LOAD_TXB2_SIDH  0x44U
#define MCP2515_CMD_LOAD_TXB2_D0    0x45U
#define MCP2515_CMD_RTS_TXB0        0x81U
#define MCP2515_CMD_RTS_TXB1        0x82U
#define MCP2515_CMD_RTS_TXB2        0x84U
#define MCP2515_CMD_READ_STATUS     0xA0U
#define MCP2515_CMD_RX_STATUS       0xB0U
#define MCP2515_CMD_BIT_MODIFY      0x05U

/* ---------------------------------------------------------------------------
 * Register addresses (Table 11-1)
 * ------------------------------------------------------------------------- */
#define MCP2515_RXF0SIDH    0x00U
#define MCP2515_RXF1SIDH    0x04U
#define MCP2515_RXF2SIDH    0x08U
#define MCP2515_BFPCTRL     0x0CU
#define MCP2515_TXRTSCTRL   0x0DU
#define MCP2515_CANSTAT     0x0EU
#define MCP2515_CANCTRL     0x0FU
#define MCP2515_RXF3SIDH    0x10U
#define MCP2515_RXF4SIDH    0x14U
#define MCP2515_RXF5SIDH    0x18U
#define MCP2515_TEC         0x1CU
#define MCP2515_REC         0x1DU
#define MCP2515_RXM0SIDH    0x20U
#define MCP2515_RXM1SIDH    0x24U
#define MCP2515_CNF3        0x28U
#define MCP2515_CNF2        0x29U
#define MCP2515_CNF1        0x2AU
#define MCP2515_CANINTE     0x2BU
#define MCP2515_CANINTF     0x2CU
#define MCP2515_EFLG        0x2DU
#define MCP2515_TXB0CTRL    0x30U
#define MCP2515_TXB1CTRL    0x40U
#define MCP2515_TXB2CTRL    0x50U
#define MCP2515_RXB0CTRL    0x60U
#define MCP2515_RXB1CTRL    0x70U

/* CANCTRL / CANSTAT */
#define MCP2515_CANCTRL_REQOP_MASK  0xE0U
#define MCP2515_CANCTRL_ABAT        0x10U
#define MCP2515_CANCTRL_OSM         0x08U
#define MCP2515_CANCTRL_CLKEN       0x04U
#define MCP2515_CANCTRL_CLKPRE_MASK 0x03U
#define MCP2515_CANSTAT_OPMOD_MASK  0xE0U
#define MCP2515_CANSTAT_ICOD_MASK   0x0EU

/* CANINTE / CANINTF bits */
#define MCP2515_INT_RX0     0x01U
#define MCP2515_INT_RX1     0x02U
#define MCP2515_INT_TX0     0x04U
#define MCP2515_INT_TX1     0x08U
#define MCP2515_INT_TX2     0x10U
#define MCP2515_INT_ERR     0x20U
#define MCP2515_INT_WAK     0x40U
#define MCP2515_INT_MERR    0x80U

/* EFLG bits */
#define MCP2515_EFLG_EWARN  0x01U
#define MCP2515_EFLG_RXWAR  0x02U
#define MCP2515_EFLG_TXWAR  0x04U
#define MCP2515_EFLG_RXEP   0x08U
#define MCP2515_EFLG_TXEP   0x10U
#define MCP2515_EFLG_TXBO   0x20U
#define MCP2515_EFLG_RX0OVR 0x40U
#define MCP2515_EFLG_RX1OVR 0x80U

/* TXBnCTRL bits */
#define MCP2515_TXB_ABTF    0x40U
#define MCP2515_TXB_MLOA    0x20U
#define MCP2515_TXB_TXERR   0x10U
#define MCP2515_TXB_TXREQ   0x08U

/* RXBnCTRL bits */
#define MCP2515_RXB_RXM_MASK    0x60U
#define MCP2515_RXB_RXM_FILTER  0x00U   /* Receive messages matching filters */
#define MCP2515_RXB_RXM_ANY     0x60U   /* Filters/masks off, receive anything */
#define MCP2515_RXB0_BUKT       0x04U   /* Roll RXB0 over into RXB1 when full */

/* SIDL bits */
#define MCP2515_SIDL_EXIDE  0x08U       /* Extended ID (TX, filters) / IDE (RX) */
#define MCP2515_SIDL_SRR    0x10U       /* Standard remote frame (RX only) */
/* DLC register bit */
#define MCP2515_DLC_RTR     0x40U

/* READ STATUS result bits */
#define MCP2515_STAT_RX0IF   0x01U
#define MCP2515_STAT_RX1IF   0x02U
#define MCP2515_STAT_TX0REQ  0x04U
#define MCP2515_STAT_TX0IF   0x08U
#define MCP2515_STAT_TX1REQ  0x10U
#define MCP2515_STAT_TX1IF   0x20U
#define MCP2515_STAT_TX2REQ  0x40U
#define MCP2515_STAT_TX2IF   0x80U

#define MCP2515_STD_ID_MAX   0x7FFUL
#define MCP2515_EXT_ID_MAX   0x1FFFFFFFUL

/* Target sample point used by MCP2515_SetBitrate(), in 1/1000ths. */
#ifndef MCP2515_SAMPLE_POINT_PERMILLE
#define MCP2515_SAMPLE_POINT_PERMILLE 875U
#endif

/* SPI / mode-change timeout in ms */
#ifndef MCP2515_TIMEOUT_MS
#define MCP2515_TIMEOUT_MS  10U
#endif

/* ---------------------------------------------------------------------------
 * Types
 * ------------------------------------------------------------------------- */
typedef enum
{
  MCP2515_OK = 0,
  MCP2515_ERROR,          /* SPI failure or bad argument */
  MCP2515_TIMEOUT,        /* Mode change did not take effect */
  MCP2515_BAD_BITRATE,    /* No valid bit timing for oscHz / bitrate */
  MCP2515_TX_BUSY,        /* All three TX buffers are pending */
  MCP2515_NO_MSG          /* Nothing in either RX buffer */
} MCP2515_Status;

typedef enum
{
  MCP2515_MODE_NORMAL     = 0x00U,
  MCP2515_MODE_SLEEP      = 0x20U,
  MCP2515_MODE_LOOPBACK   = 0x40U,
  MCP2515_MODE_LISTENONLY = 0x60U,
  MCP2515_MODE_CONFIG     = 0x80U
} MCP2515_Mode;

typedef struct
{
  SPI_HandleTypeDef *hspi;    /* 8-bit, mode 0,0 or 1,1, SCK <= 10 MHz */
  GPIO_TypeDef      *csPort;  /* Chip-select GPIO (active low) */
  uint16_t           csPin;
  uint32_t           oscHz;   /* MCP2515 crystal frequency, e.g. 8000000 or 16000000 */
} MCP2515_Handle;

typedef struct
{
  uint32_t id;        /* 11-bit or 29-bit identifier */
  bool     extended;  /* true = 29-bit ID */
  bool     rtr;       /* true = remote frame */
  uint8_t  dlc;       /* 0..8 */
  uint8_t  data[8];
} MCP2515_Frame;

/* ---------------------------------------------------------------------------
 * High-level API
 * ------------------------------------------------------------------------- */

/**
 * Reset the device, program bit timing for @p bitrate, accept all frames on
 * both RX buffers (RXB0 rolls over into RXB1), enable RX0/RX1 interrupts on
 * the INT pin and switch to @p mode.
 */
MCP2515_Status MCP2515_Init(MCP2515_Handle *h, uint32_t bitrate, MCP2515_Mode mode);

/**
 * Check that an MCP2515 is answering on the bus: writes two test patterns to
 * TXB0 data byte 0 and reads them back. A missing chip reads 0x00 or 0xFF.
 * Call when TXB0 has no transmission pending (e.g. right after init).
 */
bool MCP2515_Detect(MCP2515_Handle *h);

MCP2515_Status MCP2515_Reset(MCP2515_Handle *h);
MCP2515_Status MCP2515_SetMode(MCP2515_Handle *h, MCP2515_Mode mode);
MCP2515_Status MCP2515_GetMode(MCP2515_Handle *h, MCP2515_Mode *mode);

/** Compute and write CNF1..3. Device must be in configuration mode. */
MCP2515_Status MCP2515_SetBitrate(MCP2515_Handle *h, uint32_t bitrate);

/**
 * Acceptance mask 0 applies to RXB0 (filters 0,1); mask 1 applies to RXB1
 * (filters 2..5). Device must be in configuration mode. A mask bit of 1 means
 * the matching ID bit must equal the filter bit.
 */
MCP2515_Status MCP2515_SetMask(MCP2515_Handle *h, uint8_t maskNum, uint32_t mask, bool extended);
MCP2515_Status MCP2515_SetFilter(MCP2515_Handle *h, uint8_t filterNum, uint32_t id, bool extended);

/** Queue a frame in the first free TX buffer and request transmission. */
MCP2515_Status MCP2515_Transmit(MCP2515_Handle *h, const MCP2515_Frame *frame);

/** Read one frame (RXB0 first). Returns MCP2515_NO_MSG if both are empty. */
MCP2515_Status MCP2515_Receive(MCP2515_Handle *h, MCP2515_Frame *frame);

/** True if either RX buffer holds a frame. */
bool MCP2515_MessagePending(MCP2515_Handle *h);

/** Abort all pending transmissions. */
MCP2515_Status MCP2515_AbortAll(MCP2515_Handle *h);

MCP2515_Status MCP2515_GetInterrupts(MCP2515_Handle *h, uint8_t *flags);
MCP2515_Status MCP2515_ClearInterrupts(MCP2515_Handle *h, uint8_t flags);
MCP2515_Status MCP2515_SetInterruptEnable(MCP2515_Handle *h, uint8_t mask);

MCP2515_Status MCP2515_GetErrorFlags(MCP2515_Handle *h, uint8_t *eflg);
/** Clear RX0OVR / RX1OVR (the only user-clearable EFLG bits). */
MCP2515_Status MCP2515_ClearOverflow(MCP2515_Handle *h);
MCP2515_Status MCP2515_GetErrorCounters(MCP2515_Handle *h, uint8_t *tec, uint8_t *rec);

/* ---------------------------------------------------------------------------
 * Low-level register access
 * ------------------------------------------------------------------------- */
MCP2515_Status MCP2515_ReadRegister(MCP2515_Handle *h, uint8_t addr, uint8_t *value);
MCP2515_Status MCP2515_ReadRegisters(MCP2515_Handle *h, uint8_t addr, uint8_t *buf, uint8_t len);
MCP2515_Status MCP2515_WriteRegister(MCP2515_Handle *h, uint8_t addr, uint8_t value);
MCP2515_Status MCP2515_WriteRegisters(MCP2515_Handle *h, uint8_t addr, const uint8_t *buf, uint8_t len);
/** Only valid for the registers shaded in Table 11-1 (TXBnCTRL, RXBnCTRL, CNFx, CANINTE, CANINTF, EFLG, CANCTRL, BFPCTRL, TXRTSCTRL). */
MCP2515_Status MCP2515_BitModify(MCP2515_Handle *h, uint8_t addr, uint8_t mask, uint8_t value);
/** READ STATUS instruction: see MCP2515_STAT_* bits. */
MCP2515_Status MCP2515_ReadStatus(MCP2515_Handle *h, uint8_t *status);
/** RX STATUS instruction (Figure 12-9). */
MCP2515_Status MCP2515_RxStatus(MCP2515_Handle *h, uint8_t *status);

#ifdef __cplusplus
}
#endif

#endif /* __MCP2515_H__ */
