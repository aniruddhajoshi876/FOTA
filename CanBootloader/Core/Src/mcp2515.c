/**
 ******************************************************************************
 * @file    mcp2515.c
 * @brief   Driver for the Microchip MCP2515 stand-alone CAN controller (SPI).
 *          Reference: Microchip DS20001801J.
 ******************************************************************************
 */
#include "mcp2515.h"
#include <string.h>

/* ---------------------------------------------------------------------------
 * SPI helpers
 * ------------------------------------------------------------------------- */
static inline void cs_low(MCP2515_Handle *h)
{
  HAL_GPIO_WritePin(h->csPort, h->csPin, GPIO_PIN_RESET);
}

static inline void cs_high(MCP2515_Handle *h)
{
  HAL_GPIO_WritePin(h->csPort, h->csPin, GPIO_PIN_SET);
}

static bool spi_tx(MCP2515_Handle *h, const uint8_t *buf, uint16_t len)
{
  return HAL_SPI_Transmit(h->hspi, (uint8_t *)buf, len, MCP2515_TIMEOUT_MS) == HAL_OK;
}

static bool spi_rx(MCP2515_Handle *h, uint8_t *buf, uint16_t len)
{
  return HAL_SPI_Receive(h->hspi, buf, len, MCP2515_TIMEOUT_MS) == HAL_OK;
}

/* Send a command header, then optionally write or read a payload, in one CS frame. */
static MCP2515_Status spi_xfer(MCP2515_Handle *h,
                               const uint8_t *hdr, uint16_t hdrLen,
                               const uint8_t *txData, uint8_t *rxData, uint16_t dataLen)
{
  bool ok;

  cs_low(h);
  ok = spi_tx(h, hdr, hdrLen);
  if (ok && dataLen != 0U)
  {
    ok = (txData != NULL) ? spi_tx(h, txData, dataLen) : spi_rx(h, rxData, dataLen);
  }
  cs_high(h);

  return ok ? MCP2515_OK : MCP2515_ERROR;
}

/* ---------------------------------------------------------------------------
 * ID packing (SIDH, SIDL, EID8, EID0)
 * ------------------------------------------------------------------------- */
static void id_to_regs(uint32_t id, bool extended, uint8_t regs[4])
{
  if (extended)
  {
    id &= MCP2515_EXT_ID_MAX;
    regs[0] = (uint8_t)(id >> 21);
    regs[1] = (uint8_t)((((id >> 18) & 0x07U) << 5) | MCP2515_SIDL_EXIDE | ((id >> 16) & 0x03U));
    regs[2] = (uint8_t)(id >> 8);
    regs[3] = (uint8_t)id;
  }
  else
  {
    id &= MCP2515_STD_ID_MAX;
    regs[0] = (uint8_t)(id >> 3);
    regs[1] = (uint8_t)((id & 0x07U) << 5);
    regs[2] = 0U;
    regs[3] = 0U;
  }
}

static uint32_t regs_to_id(const uint8_t regs[4], bool *extended)
{
  uint32_t id = ((uint32_t)regs[0] << 3) | ((uint32_t)regs[1] >> 5);

  *extended = (regs[1] & MCP2515_SIDL_EXIDE) != 0U;
  if (*extended)
  {
    id = (id << 18) | ((uint32_t)(regs[1] & 0x03U) << 16) |
         ((uint32_t)regs[2] << 8) | (uint32_t)regs[3];
  }
  return id;
}

/* ---------------------------------------------------------------------------
 * Low-level register access
 * ------------------------------------------------------------------------- */
MCP2515_Status MCP2515_ReadRegisters(MCP2515_Handle *h, uint8_t addr, uint8_t *buf, uint8_t len)
{
  const uint8_t hdr[2] = { MCP2515_CMD_READ, addr };
  return spi_xfer(h, hdr, sizeof(hdr), NULL, buf, len);
}

MCP2515_Status MCP2515_ReadRegister(MCP2515_Handle *h, uint8_t addr, uint8_t *value)
{
  return MCP2515_ReadRegisters(h, addr, value, 1U);
}

MCP2515_Status MCP2515_WriteRegisters(MCP2515_Handle *h, uint8_t addr, const uint8_t *buf, uint8_t len)
{
  const uint8_t hdr[2] = { MCP2515_CMD_WRITE, addr };
  return spi_xfer(h, hdr, sizeof(hdr), buf, NULL, len);
}

MCP2515_Status MCP2515_WriteRegister(MCP2515_Handle *h, uint8_t addr, uint8_t value)
{
  return MCP2515_WriteRegisters(h, addr, &value, 1U);
}

MCP2515_Status MCP2515_BitModify(MCP2515_Handle *h, uint8_t addr, uint8_t mask, uint8_t value)
{
  const uint8_t hdr[4] = { MCP2515_CMD_BIT_MODIFY, addr, mask, value };
  return spi_xfer(h, hdr, sizeof(hdr), NULL, NULL, 0U);
}

MCP2515_Status MCP2515_ReadStatus(MCP2515_Handle *h, uint8_t *status)
{
  const uint8_t cmd = MCP2515_CMD_READ_STATUS;
  return spi_xfer(h, &cmd, 1U, NULL, status, 1U);
}

MCP2515_Status MCP2515_RxStatus(MCP2515_Handle *h, uint8_t *status)
{
  const uint8_t cmd = MCP2515_CMD_RX_STATUS;
  return spi_xfer(h, &cmd, 1U, NULL, status, 1U);
}

/* ---------------------------------------------------------------------------
 * Modes / reset
 * ------------------------------------------------------------------------- */
MCP2515_Status MCP2515_Reset(MCP2515_Handle *h)
{
  const uint8_t cmd = MCP2515_CMD_RESET;
  uint8_t canstat;

  if (spi_xfer(h, &cmd, 1U, NULL, NULL, 0U) != MCP2515_OK)
  {
    return MCP2515_ERROR;
  }

  /* Oscillator start-up timer is 128 Tosc; give the crystal time to settle. */
  HAL_Delay(2U);

  /* After reset the device must report configuration mode. */
  if (MCP2515_ReadRegister(h, MCP2515_CANSTAT, &canstat) != MCP2515_OK)
  {
    return MCP2515_ERROR;
  }
  return ((canstat & MCP2515_CANSTAT_OPMOD_MASK) == MCP2515_MODE_CONFIG) ? MCP2515_OK : MCP2515_ERROR;
}

bool MCP2515_Detect(MCP2515_Handle *h)
{
  static const uint8_t pattern[2] = { 0xA5U, 0x5AU };
  const uint8_t addr = MCP2515_TXB0CTRL + 6U;   /* TXB0D0, plain R/W register */
  uint8_t i, readBack;

  for (i = 0U; i < 2U; i++)
  {
    if (MCP2515_WriteRegister(h, addr, pattern[i]) != MCP2515_OK ||
        MCP2515_ReadRegister(h, addr, &readBack) != MCP2515_OK ||
        readBack != pattern[i])
    {
      return false;
    }
  }
  return true;
}

MCP2515_Status MCP2515_GetMode(MCP2515_Handle *h, MCP2515_Mode *mode)
{
  uint8_t canstat;

  if (MCP2515_ReadRegister(h, MCP2515_CANSTAT, &canstat) != MCP2515_OK)
  {
    return MCP2515_ERROR;
  }
  *mode = (MCP2515_Mode)(canstat & MCP2515_CANSTAT_OPMOD_MASK);
  return MCP2515_OK;
}

MCP2515_Status MCP2515_SetMode(MCP2515_Handle *h, MCP2515_Mode mode)
{
  uint32_t start;
  MCP2515_Mode current;

  if (MCP2515_BitModify(h, MCP2515_CANCTRL, MCP2515_CANCTRL_REQOP_MASK, (uint8_t)mode) != MCP2515_OK)
  {
    return MCP2515_ERROR;
  }

  /* The mode switch waits for bus idle / pending TX to finish, so poll. */
  start = HAL_GetTick();
  do
  {
    if (MCP2515_GetMode(h, &current) != MCP2515_OK)
    {
      return MCP2515_ERROR;
    }
    if (current == mode)
    {
      return MCP2515_OK;
    }
  } while ((HAL_GetTick() - start) < MCP2515_TIMEOUT_MS);

  return MCP2515_TIMEOUT;
}

/* ---------------------------------------------------------------------------
 * Bit timing (Section 5)
 *
 * TQ = 2 * (BRP + 1) / Fosc, bit = SyncSeg(1) + PropSeg + PS1 + PS2.
 * Constraints: PropSeg, PS1 in 1..8; PS2 in 2..8; PropSeg + PS1 >= PS2;
 * PS2 > SJW. SJW is fixed at 1 TQ (enough for crystal oscillators).
 * ------------------------------------------------------------------------- */
MCP2515_Status MCP2515_SetBitrate(MCP2515_Handle *h, uint32_t bitrate)
{
  uint32_t brp;

  if (bitrate == 0U || h->oscHz == 0U)
  {
    return MCP2515_BAD_BITRATE;
  }

  /* Smallest BRP first = most time quanta per bit = finest sample point. */
  for (brp = 0U; brp < 64U; brp++)
  {
    uint32_t div = 2U * (brp + 1U) * bitrate;
    uint32_t ntq, spTq, tseg1, ps1, prop, ps2;
    uint8_t cnf[3];

    if (h->oscHz % div != 0U)
    {
      continue;
    }
    ntq = h->oscHz / div;
    if (ntq > 25U)
    {
      continue;
    }
    if (ntq < 8U)
    {
      break;  /* Larger BRP only gives fewer TQs. */
    }

    /* TQs up to and including the sample point (SyncSeg + PropSeg + PS1). */
    spTq = (ntq * MCP2515_SAMPLE_POINT_PERMILLE + 500U) / 1000U;
    ps2 = ntq - spTq;
    if (ps2 < 2U)
    {
      ps2 = 2U;
    }
    tseg1 = ntq - 1U - ps2;

    ps1 = (tseg1 + 1U) / 2U;
    prop = tseg1 - ps1;
    if (prop > 8U)
    {
      prop = 8U;
      ps1 = tseg1 - prop;
    }
    if (ps1 > 8U || ps1 < 1U || prop < 1U || ps2 > 8U || tseg1 < ps2)
    {
      continue;
    }

    /* CNF3, CNF2, CNF1 are consecutive (0x28..0x2A). */
    cnf[0] = (uint8_t)(ps2 - 1U);                                   /* CNF3: SOF=0, WAKFIL=0 */
    cnf[1] = (uint8_t)(0x80U | ((ps1 - 1U) << 3) | (prop - 1U));    /* CNF2: BTLMODE=1, SAM=0 */
    cnf[2] = (uint8_t)(((1U - 1U) << 6) | brp);                     /* CNF1: SJW=1 TQ */
    return MCP2515_WriteRegisters(h, MCP2515_CNF3, cnf, sizeof(cnf));
  }

  return MCP2515_BAD_BITRATE;
}

/* ---------------------------------------------------------------------------
 * Filters
 * ------------------------------------------------------------------------- */
MCP2515_Status MCP2515_SetMask(MCP2515_Handle *h, uint8_t maskNum, uint32_t mask, bool extended)
{
  uint8_t regs[4];

  if (maskNum > 1U)
  {
    return MCP2515_ERROR;
  }
  id_to_regs(mask, extended, regs);
  regs[1] &= (uint8_t)~MCP2515_SIDL_EXIDE;  /* Masks have no EXIDE bit. */
  return MCP2515_WriteRegisters(h, (maskNum == 0U) ? MCP2515_RXM0SIDH : MCP2515_RXM1SIDH, regs, 4U);
}

MCP2515_Status MCP2515_SetFilter(MCP2515_Handle *h, uint8_t filterNum, uint32_t id, bool extended)
{
  static const uint8_t addr[6] = {
    MCP2515_RXF0SIDH, MCP2515_RXF1SIDH, MCP2515_RXF2SIDH,
    MCP2515_RXF3SIDH, MCP2515_RXF4SIDH, MCP2515_RXF5SIDH
  };
  uint8_t regs[4];

  if (filterNum > 5U)
  {
    return MCP2515_ERROR;
  }
  /* EXIDE set: filter matches extended frames only; clear: standard only. */
  id_to_regs(id, extended, regs);
  return MCP2515_WriteRegisters(h, addr[filterNum], regs, 4U);
}

/* ---------------------------------------------------------------------------
 * Init
 * ------------------------------------------------------------------------- */
MCP2515_Status MCP2515_Init(MCP2515_Handle *h, uint32_t bitrate, MCP2515_Mode mode)
{
  MCP2515_Status st;
  uint8_t i;

  if (h == NULL || h->hspi == NULL || h->csPort == NULL)
  {
    return MCP2515_ERROR;
  }
  /* MCP2515 needs 8-bit frames and SPI mode 0,0 or 1,1. */
  if (h->hspi->Init.DataSize != SPI_DATASIZE_8BIT ||
      (h->hspi->Init.CLKPolarity == SPI_POLARITY_LOW) != (h->hspi->Init.CLKPhase == SPI_PHASE_1EDGE))
  {
    return MCP2515_ERROR;
  }

  cs_high(h);

  if ((st = MCP2515_Reset(h)) != MCP2515_OK)
  {
    return st;
  }
  if ((st = MCP2515_SetBitrate(h, bitrate)) != MCP2515_OK)
  {
    return st;
  }

  /* Masks = 0 -> every frame passes the filters on both buffers. */
  for (i = 0U; i < 2U; i++)
  {
    if ((st = MCP2515_SetMask(h, i, 0U, false)) != MCP2515_OK)
    {
      return st;
    }
  }
  for (i = 0U; i < 6U; i++)
  {
    if ((st = MCP2515_SetFilter(h, i, 0U, false)) != MCP2515_OK)
    {
      return st;
    }
  }

  if ((st = MCP2515_WriteRegister(h, MCP2515_RXB0CTRL, MCP2515_RXB_RXM_FILTER | MCP2515_RXB0_BUKT)) != MCP2515_OK ||
      (st = MCP2515_WriteRegister(h, MCP2515_RXB1CTRL, MCP2515_RXB_RXM_FILTER)) != MCP2515_OK ||
      (st = MCP2515_WriteRegister(h, MCP2515_CANINTF, 0x00U)) != MCP2515_OK ||
      (st = MCP2515_WriteRegister(h, MCP2515_CANINTE, MCP2515_INT_RX0 | MCP2515_INT_RX1)) != MCP2515_OK)
  {
    return st;
  }

  return MCP2515_SetMode(h, mode);
}

/* ---------------------------------------------------------------------------
 * TX / RX
 * ------------------------------------------------------------------------- */
MCP2515_Status MCP2515_Transmit(MCP2515_Handle *h, const MCP2515_Frame *frame)
{
  static const uint8_t reqBit[3]  = { MCP2515_STAT_TX0REQ, MCP2515_STAT_TX1REQ, MCP2515_STAT_TX2REQ };
  static const uint8_t loadCmd[3] = { MCP2515_CMD_LOAD_TXB0_SIDH, MCP2515_CMD_LOAD_TXB1_SIDH, MCP2515_CMD_LOAD_TXB2_SIDH };
  static const uint8_t rtsCmd[3]  = { MCP2515_CMD_RTS_TXB0, MCP2515_CMD_RTS_TXB1, MCP2515_CMD_RTS_TXB2 };
  uint8_t status;
  uint8_t buf[13];   /* SIDH, SIDL, EID8, EID0, DLC, D0..D7 */
  uint8_t dlc;
  uint8_t n;

  if (frame == NULL || frame->dlc > 8U)
  {
    return MCP2515_ERROR;
  }
  if (MCP2515_ReadStatus(h, &status) != MCP2515_OK)
  {
    return MCP2515_ERROR;
  }
  for (n = 0U; n < 3U; n++)
  {
    if ((status & reqBit[n]) == 0U)
    {
      break;
    }
  }
  if (n == 3U)
  {
    return MCP2515_TX_BUSY;
  }

  dlc = frame->dlc;
  id_to_regs(frame->id, frame->extended, buf);
  buf[4] = (uint8_t)(dlc | (frame->rtr ? MCP2515_DLC_RTR : 0U));
  memcpy(&buf[5], frame->data, dlc);

  if (spi_xfer(h, &loadCmd[n], 1U, buf, NULL, (uint16_t)(5U + dlc)) != MCP2515_OK)
  {
    return MCP2515_ERROR;
  }
  return spi_xfer(h, &rtsCmd[n], 1U, NULL, NULL, 0U);
}

MCP2515_Status MCP2515_Receive(MCP2515_Handle *h, MCP2515_Frame *frame)
{
  uint8_t status;
  uint8_t cmd;
  uint8_t buf[13];

  if (frame == NULL)
  {
    return MCP2515_ERROR;
  }
  if (MCP2515_ReadStatus(h, &status) != MCP2515_OK)
  {
    return MCP2515_ERROR;
  }

  if (status & MCP2515_STAT_RX0IF)
  {
    cmd = MCP2515_CMD_READ_RXB0_SIDH;
  }
  else if (status & MCP2515_STAT_RX1IF)
  {
    cmd = MCP2515_CMD_READ_RXB1_SIDH;
  }
  else
  {
    return MCP2515_NO_MSG;
  }

  /* READ RX BUFFER clears the matching RXnIF when CS goes high. */
  if (spi_xfer(h, &cmd, 1U, NULL, buf, sizeof(buf)) != MCP2515_OK)
  {
    return MCP2515_ERROR;
  }

  frame->id = regs_to_id(buf, &frame->extended);
  frame->rtr = frame->extended ? ((buf[4] & MCP2515_DLC_RTR) != 0U)
                               : ((buf[1] & MCP2515_SIDL_SRR) != 0U);
  frame->dlc = buf[4] & 0x0FU;
  if (frame->dlc > 8U)
  {
    frame->dlc = 8U;
  }
  memset(frame->data, 0, sizeof(frame->data));
  if (!frame->rtr)
  {
    memcpy(frame->data, &buf[5], frame->dlc);
  }
  return MCP2515_OK;
}

bool MCP2515_MessagePending(MCP2515_Handle *h)
{
  uint8_t status;

  if (MCP2515_ReadStatus(h, &status) != MCP2515_OK)
  {
    return false;
  }
  return (status & (MCP2515_STAT_RX0IF | MCP2515_STAT_RX1IF)) != 0U;
}

MCP2515_Status MCP2515_AbortAll(MCP2515_Handle *h)
{
  /* ABAT aborts all pending TX; it must be cleared again to allow new requests. */
  if (MCP2515_BitModify(h, MCP2515_CANCTRL, MCP2515_CANCTRL_ABAT, MCP2515_CANCTRL_ABAT) != MCP2515_OK)
  {
    return MCP2515_ERROR;
  }
  return MCP2515_BitModify(h, MCP2515_CANCTRL, MCP2515_CANCTRL_ABAT, 0U);
}

/* ---------------------------------------------------------------------------
 * Interrupts / errors
 * ------------------------------------------------------------------------- */
MCP2515_Status MCP2515_GetInterrupts(MCP2515_Handle *h, uint8_t *flags)
{
  return MCP2515_ReadRegister(h, MCP2515_CANINTF, flags);
}

MCP2515_Status MCP2515_ClearInterrupts(MCP2515_Handle *h, uint8_t flags)
{
  return MCP2515_BitModify(h, MCP2515_CANINTF, flags, 0U);
}

MCP2515_Status MCP2515_SetInterruptEnable(MCP2515_Handle *h, uint8_t mask)
{
  return MCP2515_WriteRegister(h, MCP2515_CANINTE, mask);
}

MCP2515_Status MCP2515_GetErrorFlags(MCP2515_Handle *h, uint8_t *eflg)
{
  return MCP2515_ReadRegister(h, MCP2515_EFLG, eflg);
}

MCP2515_Status MCP2515_ClearOverflow(MCP2515_Handle *h)
{
  return MCP2515_BitModify(h, MCP2515_EFLG, MCP2515_EFLG_RX0OVR | MCP2515_EFLG_RX1OVR, 0U);
}

MCP2515_Status MCP2515_GetErrorCounters(MCP2515_Handle *h, uint8_t *tec, uint8_t *rec)
{
  uint8_t buf[2];

  /* TEC (0x1C) and REC (0x1D) are consecutive. */
  if (MCP2515_ReadRegisters(h, MCP2515_TEC, buf, 2U) != MCP2515_OK)
  {
    return MCP2515_ERROR;
  }
  *tec = buf[0];
  *rec = buf[1];
  return MCP2515_OK;
}
