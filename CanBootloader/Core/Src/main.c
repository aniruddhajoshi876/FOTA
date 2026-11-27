/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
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
#include "main.h"
#include "crc.h"
#include "fdcan.h"
#include "spi.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include "SEGGER_RTT.h"
#include "mcp2515.h"

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
/* 1 = CAN bus polarity test: PA12 is driven as plain GPIO, alternating
 * dominant (TX low) and recessive (TX high) every 5 s. FDCAN is not started.
 * Measure DC voltage DB9 pin 7 (+) to pin 2 (-):
 *   dominant: ~+1.5..2 V = OK, ~-1.5..2 V = CANH/CANL swapped, ~0 V = not connected
 *   recessive: ~0 V
 * Set back to 0 for normal operation. */
#define CAN_POLARITY_TEST 0

/* MCP2515 crystal frequency: must match the crystal on the board (often 8 or 16 MHz).
 * 1 Mbit/s needs a 16 MHz crystal; with 8 MHz the max is 500 kbit/s. */
#define MCP2515_OSC_HZ   16000000UL
#define CAN_BITRATE      500000UL

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
static MCP2515_Handle hmcp = { &hspi1, MCP_CS_GPIO_Port, MCP_CS_Pin, MCP2515_OSC_HZ };

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* The MCP2515 has no LEC register: it detects bit/stuff/form/CRC/ACK errors
 * but only reports "TX error" (TXERR) plus the TEC/REC counters. This infers
 * the most likely error type from how the counters behave (ISO 11898-1 rules):
 *  - ACK error: TEC +8 per attempt up to 128, then frozen at 128 while error
 *    passive (an error-passive transmitter does not count ACK errors further).
 *  - Bit/stuff/form errors on our own TX: TEC keeps climbing past 128 to bus-off.
 *  - REC rising: errors in frames received from other nodes (bit-rate mismatch,
 *    noise, bad termination). */
static void print_inferred_error(uint8_t tec, uint8_t rec, uint8_t eflg, uint8_t txbctrl)
{
  static uint8_t prevTec = 0, prevRec = 0;
  const char *lec;

  if (eflg & MCP2515_EFLG_TXBO)
  {
    lec = "BUS-OFF: repeated bit/stuff/form errors on TX (wiring, CANH/CANL swap, bit rate)";
  }
  else if ((txbctrl & MCP2515_TXB_TXERR) == 0U)
  {
    lec = (txbctrl & MCP2515_TXB_MLOA) ? "None (lost arbitration to a higher-priority frame)" : "None";
  }
  else if (tec == 128U && tec == prevTec && rec == prevRec)
  {
    lec = "ACK error (NACK): frame sent but no node acknowledged it";
  }
  else if (tec > 128U || (tec > prevTec && rec > prevRec))
  {
    lec = "Bit/stuff/form error: bus disturbed (bit-rate mismatch, noise, termination)";
  }
  else if (tec > prevTec && rec == prevRec)
  {
    lec = "Likely ACK error (TEC rising, no RX errors)";
  }
  else
  {
    lec = "TX error, type unknown";
  }

  if (rec > prevRec)
  {
    printf("RX errors increasing (+%u): bit-rate mismatch or noise from other nodes\r\n",
           (unsigned)(rec - prevRec));
  }
  printf("Inferred LEC: %s\r\n", lec);

  prevTec = tec;
  prevRec = rec;
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_FDCAN1_Init();
  MX_USART1_UART_Init();
  MX_CRC_Init();
  MX_SPI1_Init();
  /* USER CODE BEGIN 2 */
  SEGGER_RTT_Init();
  printf("CanBootloader started (build " __DATE__ " " __TIME__ ")\n");

#if CAN_POLARITY_TEST
  {
    /* Take PA12 away from FDCAN1_TX and drive it manually */
    GPIO_InitTypeDef g = {0};
    g.Pin   = GPIO_PIN_12;
    g.Mode  = GPIO_MODE_OUTPUT_PP;
    g.Pull  = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOA, &g);

    while (1)
    {
      HAL_GPIO_WritePin(GPIOA, GPIO_PIN_12, GPIO_PIN_RESET);
      HAL_Delay(10);
      printf("DOMINANT  (TX=0)  RX(PA11)=%d  -> measure pin7-pin2 now\r\n",
             HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_11));
      HAL_Delay(4990);

      HAL_GPIO_WritePin(GPIOA, GPIO_PIN_12, GPIO_PIN_SET);
      HAL_Delay(10);
      printf("RECESSIVE (TX=1)  RX(PA11)=%d  -> should read ~0 V\r\n",
             HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_11));
      HAL_Delay(4990);
    }
  }
#endif

  {
    MCP2515_Status st = MCP2515_Init(&hmcp, CAN_BITRATE, MCP2515_MODE_NORMAL);

    if (MCP2515_Detect(&hmcp))
    {
      printf("MCP2515 detected\r\n");
    }
    else
    {
      printf("MCP2515 NOT detected - check SPI wiring, CS (PB6) and power\r\n");
    }

    if (st != MCP2515_OK)
    {
      printf("MCP2515 init failed: %d\r\n", (int)st);
      Error_Handler();
    }
    printf("MCP2515 init OK (%lu bit/s, %lu Hz crystal)\r\n",
           (unsigned long)CAN_BITRATE, (unsigned long)MCP2515_OSC_HZ);
  }

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    MCP2515_Frame tx = { .id = 0x03, .extended = false, .rtr = false,
                         .dlc = 3, .data = { 0x01, 0x02, 0x03 } };
    MCP2515_Status st = MCP2515_Transmit(&hmcp, &tx);

    if (st == MCP2515_OK)
    {
      uint8_t status = 0;
      uint32_t start = HAL_GetTick();
      const uint8_t txReq = MCP2515_STAT_TX0REQ | MCP2515_STAT_TX1REQ | MCP2515_STAT_TX2REQ;

      do
      {
        MCP2515_ReadStatus(&hmcp, &status);
      } while ((status & txReq) && (HAL_GetTick() - start < 100));

      if (status & txReq)
      {
        printf("Transmission failed or timed out\r\n");
        MCP2515_AbortAll(&hmcp);   /* free the buffer so the next attempt can queue */
      }
      else
      {
        printf("Transmitted successfully\r\n");
      }
    }
    else
    {
      printf("Failed to queue message (%d)\r\n", (int)st);
    }

    {
      uint8_t tec = 0, rec = 0, eflg = 0, intf = 0, canstat = 0, txb0 = 0;
      uint8_t cnf[3] = { 0 };   /* CNF3, CNF2, CNF1 */

      MCP2515_GetErrorCounters(&hmcp, &tec, &rec);
      MCP2515_GetErrorFlags(&hmcp, &eflg);
      MCP2515_GetInterrupts(&hmcp, &intf);
      MCP2515_ReadRegister(&hmcp, MCP2515_CANSTAT, &canstat);
      MCP2515_ReadRegister(&hmcp, MCP2515_TXB0CTRL, &txb0);
      MCP2515_ReadRegisters(&hmcp, MCP2515_CNF3, cnf, 3);

      printf("TEC: %u, REC: %u\r\n", tec, rec);
      printf("EFLG: 0x%02X (bus off: %u, TX passive: %u, RX passive: %u)\r\n",
             eflg, (eflg & MCP2515_EFLG_TXBO) != 0, (eflg & MCP2515_EFLG_TXEP) != 0,
             (eflg & MCP2515_EFLG_RXEP) != 0);
      printf("CANSTAT: 0x%02X (mode 0x%02X), CANINTF: 0x%02X\r\n",
             canstat, canstat & MCP2515_CANSTAT_OPMOD_MASK, intf);
      printf("TXB0CTRL: 0x%02X (TXREQ %u, TXERR %u, MLOA %u, ABTF %u)\r\n", txb0,
             (txb0 & MCP2515_TXB_TXREQ) != 0, (txb0 & MCP2515_TXB_TXERR) != 0,
             (txb0 & MCP2515_TXB_MLOA) != 0, (txb0 & MCP2515_TXB_ABTF) != 0);

      /* Actual bit timing as programmed in the MCP2515 */
      {
        uint32_t brp  = (cnf[2] & 0x3FU) + 1U;
        uint32_t sjw  = ((cnf[2] >> 6) & 0x03U) + 1U;
        uint32_t prop = (cnf[1] & 0x07U) + 1U;
        uint32_t ps1  = ((cnf[1] >> 3) & 0x07U) + 1U;
        uint32_t ps2  = (cnf[0] & 0x07U) + 1U;
        uint32_t ntq  = 1U + prop + ps1 + ps2;
        uint32_t bps  = MCP2515_OSC_HZ / (2U * brp * ntq);

        printf("CNF1: 0x%02X, CNF2: 0x%02X, CNF3: 0x%02X\r\n", cnf[2], cnf[1], cnf[0]);
        printf("HW timing: BRP=%lu PROP=%lu PS1=%lu PS2=%lu SJW=%lu -> %lu bit/s, SP=%lu%%\r\n",
               (unsigned long)brp, (unsigned long)prop, (unsigned long)ps1,
               (unsigned long)ps2, (unsigned long)sjw, (unsigned long)bps,
               (unsigned long)((100U * (1U + prop + ps1)) / ntq));
      }

      print_inferred_error(tec, rec, eflg, txb0);
      printf("INT pin (PB4): %d\r\n", HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_4));
    }

    printf("-------------------------\r\n");

    HAL_Delay(500);
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
