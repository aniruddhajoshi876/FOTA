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

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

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

  configureFdcan1();


  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
	  if (HAL_OK == fdcan1_tx((uint8_t[]){0x01, 0x02, 0x03}, 0x03, 3))
	  {
	      uint32_t mask = HAL_FDCAN_GetLatestTxFifoQRequestBuffer(&hfdcan1);
	      uint32_t start = HAL_GetTick();

	      while ((FDCAN1->TXBRP & mask) && (HAL_GetTick() - start < 100))
	      {
	      }

	      if (FDCAN1->TXBTO & mask)
	      {
	          printf("Transmitted successfully\r\n");
	      }
	      else
	      {
	          printf("Transmission failed or timed out\r\n");
	      }
	  }
	  else
	  {
	      printf("Failed to queue message\r\n");
	  }

	  uint32_t psr = FDCAN1->PSR;
	  uint32_t ecr = FDCAN1->ECR;

	  printf("LEC: %lu\r\n", (unsigned long)(psr & 0x7));

	  printf("TXBTO: 0x%lX, TXBRP: 0x%lX\r\n",
	         (unsigned long)FDCAN1->TXBTO,
	         (unsigned long)FDCAN1->TXBRP);

	  printf("PSR: 0x%lX, CCCR: 0x%lX\r\n",
	         (unsigned long)psr,
	         (unsigned long)FDCAN1->CCCR);

	  printf("TEC: %lu, REC: %lu\r\n",
	         (unsigned long)(ecr & 0xFF),
	         (unsigned long)((ecr >> 8) & 0x7F));

	  printf("Bus off: %lu\r\n",
	         (unsigned long)((psr >> 7) & 1));

	  printf("ACT: %lu\r\n",
	         (unsigned long)((psr >> 3) & 0x3));

	  printf("RX pin (PA11): %d\r\n",
	         HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_11));

	  printf("TX pin (PA12): %d\r\n",
	         HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_12));

	  printf("3v3 pin: %d\r\n",
	         HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_4));

	  printf("Prescaler: %lu\r\n", hfdcan1.Init.NominalPrescaler);
	  printf("TimeSeg1: %lu\r\n", hfdcan1.Init.NominalTimeSeg1);
	  printf("TimeSeg2: %lu\r\n", hfdcan1.Init.NominalTimeSeg2);
	  printf("SJW: %lu\r\n", hfdcan1.Init.NominalSyncJumpWidth);

	  printf("FDCAN clock: %lu Hz\r\n",
	         HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_FDCAN));

	  {
	      /* Actual bit timing as programmed in hardware (not the HAL struct) */
	      uint32_t ckdiv = FDCAN_CONFIG->CKDIV & 0xFU;
	      uint32_t nbtp  = FDCAN1->NBTP;
	      uint32_t div   = (ckdiv == 0U) ? 1U : (2U * ckdiv);
	      uint32_t brp   = ((nbtp >> 16) & 0x1FFU) + 1U;
	      uint32_t tseg1 = ((nbtp >> 8)  & 0xFFU)  + 1U;
	      uint32_t tseg2 = ( nbtp        & 0x7FU)  + 1U;
	      uint32_t sjw   = ((nbtp >> 25) & 0x7FU)  + 1U;
	      uint32_t ntq   = 1U + tseg1 + tseg2;
	      uint32_t bps   = HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_FDCAN) / div / brp / ntq;

	      printf("CKDIV: %lu (/%lu), NBTP: 0x%08lX\r\n",
	             (unsigned long)ckdiv, (unsigned long)div, (unsigned long)nbtp);
	      printf("HW timing: BRP=%lu TSEG1=%lu TSEG2=%lu SJW=%lu -> %lu bit/s, SP=%lu%%\r\n",
	             (unsigned long)brp, (unsigned long)tseg1, (unsigned long)tseg2,
	             (unsigned long)sjw, (unsigned long)bps,
	             (unsigned long)((100U * (1U + tseg1)) / ntq));
	      printf("DAR (auto-retx disabled): %lu\r\n",
	             (unsigned long)((FDCAN1->CCCR >> 6) & 1U));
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
