/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    fdcan.c
  * @brief   This file provides code for the configuration
  *          of the FDCAN instances.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "fdcan.h"

/* USER CODE BEGIN 0 */
#include "bootloader.h"

/* USER CODE END 0 */

FDCAN_HandleTypeDef hfdcan1;

/* FDCAN1 init function */
void MX_FDCAN1_Init(void)
{

  /* USER CODE BEGIN FDCAN1_Init 0 */

  /* USER CODE END FDCAN1_Init 0 */

  /* USER CODE BEGIN FDCAN1_Init 1 */

  /* USER CODE END FDCAN1_Init 1 */
  hfdcan1.Instance = FDCAN1;
  hfdcan1.Init.ClockDivider = FDCAN_CLOCK_DIV2;
  hfdcan1.Init.FrameFormat = FDCAN_FRAME_CLASSIC;
  hfdcan1.Init.Mode = FDCAN_MODE_NORMAL;
  hfdcan1.Init.AutoRetransmission = ENABLE;
  hfdcan1.Init.TransmitPause = DISABLE;
  hfdcan1.Init.ProtocolException = DISABLE;
  hfdcan1.Init.NominalPrescaler = 1;
  hfdcan1.Init.NominalSyncJumpWidth = 1;
  hfdcan1.Init.NominalTimeSeg1 = 13;
  hfdcan1.Init.NominalTimeSeg2 = 2;
  hfdcan1.Init.DataPrescaler = 1;
  hfdcan1.Init.DataSyncJumpWidth = 1;
  hfdcan1.Init.DataTimeSeg1 = 1;
  hfdcan1.Init.DataTimeSeg2 = 1;
  hfdcan1.Init.StdFiltersNbr = 0;
  hfdcan1.Init.ExtFiltersNbr = 0;
  hfdcan1.Init.TxFifoQueueMode = FDCAN_TX_FIFO_OPERATION;
  if (HAL_FDCAN_Init(&hfdcan1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN FDCAN1_Init 2 */

  /* USER CODE END FDCAN1_Init 2 */

}

void HAL_FDCAN_MspInit(FDCAN_HandleTypeDef* fdcanHandle)
{

  GPIO_InitTypeDef GPIO_InitStruct = {0};
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};
  if(fdcanHandle->Instance==FDCAN1)
  {
  /* USER CODE BEGIN FDCAN1_MspInit 0 */

  /* USER CODE END FDCAN1_MspInit 0 */

  /** Initializes the peripherals clocks
  */
    PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_FDCAN;
    PeriphClkInit.FdcanClockSelection = RCC_FDCANCLKSOURCE_PCLK1;
    if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
    {
      Error_Handler();
    }

    /* FDCAN1 clock enable */
    __HAL_RCC_FDCAN_CLK_ENABLE();

    __HAL_RCC_GPIOA_CLK_ENABLE();
    /**FDCAN1 GPIO Configuration
    PA11     ------> FDCAN1_RX
    PA12     ------> FDCAN1_TX
    */
    GPIO_InitStruct.Pin = GPIO_PIN_11|GPIO_PIN_12;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    GPIO_InitStruct.Alternate = GPIO_AF9_FDCAN1;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

    /* FDCAN1 interrupt Init */
    HAL_NVIC_SetPriority(FDCAN1_IT0_IRQn, 0, 0);
    HAL_NVIC_EnableIRQ(FDCAN1_IT0_IRQn);
  /* USER CODE BEGIN FDCAN1_MspInit 1 */

  /* USER CODE END FDCAN1_MspInit 1 */
  }
}

void HAL_FDCAN_MspDeInit(FDCAN_HandleTypeDef* fdcanHandle)
{

  if(fdcanHandle->Instance==FDCAN1)
  {
  /* USER CODE BEGIN FDCAN1_MspDeInit 0 */

  /* USER CODE END FDCAN1_MspDeInit 0 */
    /* Peripheral clock disable */
    __HAL_RCC_FDCAN_CLK_DISABLE();

    /**FDCAN1 GPIO Configuration
    PA11     ------> FDCAN1_RX
    PA12     ------> FDCAN1_TX
    */
    HAL_GPIO_DeInit(GPIOA, GPIO_PIN_11|GPIO_PIN_12);

    /* FDCAN1 interrupt Deinit */
    HAL_NVIC_DisableIRQ(FDCAN1_IT0_IRQn);
  /* USER CODE BEGIN FDCAN1_MspDeInit 1 */

  /* USER CODE END FDCAN1_MspDeInit 1 */
  }
}

/* USER CODE BEGIN 1 */

static const uint32_t kDlcLut[9] = {
  FDCAN_DLC_BYTES_0, FDCAN_DLC_BYTES_1, FDCAN_DLC_BYTES_2,
  FDCAN_DLC_BYTES_3, FDCAN_DLC_BYTES_4, FDCAN_DLC_BYTES_5,
  FDCAN_DLC_BYTES_6, FDCAN_DLC_BYTES_7, FDCAN_DLC_BYTES_8
};

/**
  * @brief  Configure and start FDCAN1 (call after MX_FDCAN1_Init).
  *         No RX filters (TX-only for now); starts the peripheral.
  * @retval HAL_OK on success, HAL_ERROR otherwise
  */
HAL_StatusTypeDef configureFdcan1(void)
{
  if (HAL_FDCAN_ConfigGlobalFilter(&hfdcan1,
                                   FDCAN_REJECT, FDCAN_REJECT,
                                   FDCAN_FILTER_REMOTE, FDCAN_FILTER_REMOTE) != HAL_OK)
  {
    return HAL_ERROR;
  }

  return HAL_FDCAN_Start(&hfdcan1);
}

/**
  * @brief  Transmit a classic CAN frame on FDCAN1.
  * @param  iData  payload (may be NULL only if iLen == 0)
  * @param  iId    11-bit standard ID (<= 0x7FF) or 29-bit extended ID otherwise
  * @param  iLen   payload length, 0..8
  * @retval HAL_OK on success, HAL_ERROR on bad args/failure, HAL_TIMEOUT if TX FIFO full
  */
HAL_StatusTypeDef fdcan1_tx(uint8_t* iData, uint32_t iId, uint8_t iLen)
{
  FDCAN_TxHeaderTypeDef hdr;

  if (iLen > 8U || (iLen > 0U && iData == NULL) || iId > 0x1FFFFFFFU)
  {
    return HAL_ERROR;
  }

  hdr.Identifier          = iId;
  hdr.IdType              = (iId > 0x7FFU) ? FDCAN_EXTENDED_ID : FDCAN_STANDARD_ID;
  hdr.TxFrameType         = FDCAN_DATA_FRAME;
  hdr.DataLength          = kDlcLut[iLen];
  hdr.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
  hdr.BitRateSwitch       = FDCAN_BRS_OFF;
  hdr.FDFormat            = FDCAN_CLASSIC_CAN;
  hdr.TxEventFifoControl  = FDCAN_NO_TX_EVENTS;
  hdr.MessageMarker       = 0;

  /* Wait briefly for a free TX FIFO slot */
  uint32_t t0 = HAL_GetTick();
  while (HAL_FDCAN_GetTxFifoFreeLevel(&hfdcan1) == 0U)
  {
    if ((HAL_GetTick() - t0) > 10U)
    {
      return HAL_TIMEOUT;
    }
  }

  return HAL_FDCAN_AddMessageToTxFifoQ(&hfdcan1, &hdr, iData);
}


//void HAL_FDCAN_RxFifo0Callback(FDCAN_HandleTypeDef *hfdcan, uint32_t RxFifo0ITs)
//{
//	if ((RxFifo0ITs & FDCAN_IT_RX_FIFO0_NEW_MESSAGE) == 0) {return;}
//
//	FDCAN_RxHeaderTypeDef wRxHeader;
//	uint8_t wRxData[8];
//
//	if (HAL_FDCAN_GetRxMessage(hfdcan, FDCAN_RX_FIFO0, &wRxHeader, wRxData) != HAL_OK) {return;}
//
//	uint32_t wId = wRxHeader.Identifier;
//
//	if (wId == BOOTLOADER_ID)
//  {
//    if (!wSizeReceived)
//    {
//      wSizeReceived = true;
//      gImageSize = (uint32_t)wRxData[0] | (uint32_t)wRxData[1] << 8 |
//        (uint32_t)wRxData[2] << 16 | (uint32_t)wRxData[3] << 24;
//      return;
//    }
//
//    if (!wCRCReceived)
//    {
//      wCRCReceived = true;
//      gExpectedCRC = (uint32_t)wRxData[0] | (uint32_t)wRxData[1] << 8 |
//        (uint32_t)wRxData[2] << 16 | (uint32_t)wRxData[3] << 24;
//      return;
//    }
//
//    if (wRxData[0] == 0xBEEF && wRxData[1] == 0xDEAD)
//    {
//      gImageComplete = true;
//      return;
//    }
//
//    for (int i = 0; i < wRxHeader.DataLength; i++)
//    {
//      gImageBuffer[gWriteIdx] = wRxData[i];
//      gWriteIdx++;
//    }
//
//
//  }
//}
/* USER CODE END 1 */
