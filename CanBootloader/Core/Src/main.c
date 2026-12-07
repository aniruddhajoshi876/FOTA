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
#include "bootloader.h"
#include "boot_diag.h"

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
volatile BootloaderState gBootloaderStates=0;
BootloaderData gBootloaderData={};
volatile uint32_t ImageSize=0;

extern volatile bool RxReady;   /* set by HAL_UART_RxCpltCallback (usart.c) */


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
  BootDiag_StackFill();   /* before anything else uses the stack deeply */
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
  BootDiag_Init();        /* SystemView (bare-metal config), MPU stack guard */
  printf("CanBootloader started (build " __DATE__ " " __TIME__ ")\n"); /* after Init: also reaches SystemView */
  BootDiag_StateChange((uint32_t)gBootloaderStates, (uint32_t)gBootloaderStates, 0u); /* initial state */

  (void)Boot_ArmRx(&gBootAck, sizeof(gBootAck));
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */

    BootDiag_Poll();      /* stack low-water, rate-limited */

    Boot_PollRecovery();  /* UART error abort / failed arm: back to a fresh handshake */

    if (RxReady)
    {
    	RxReady=false;
    	switch (gBootloaderStates)
    	{
    		case ACK:
    			if (gBootAck == 0xFF)
    			{
    				printf("ACK Received\r\n");
    				HAL_UART_Transmit(&huart1, &gBootAck, 1, 100);
    				Boot_SetState(SIZE);
    				(void)Boot_ArmRx((uint8_t *) gBootloaderData.ImageSize, sizeof(gBootloaderData.ImageSize));
    			}
    			else
    			{
    				/* Not a handshake byte: discard and keep waiting for 0xFF. */
    				(void)Boot_ArmRx(&gBootAck, sizeof(gBootAck));
    			}
    			break;

    		case SIZE:
    			/* Decode first: an image that does not fit is rejected before the
    			 * size is echoed (acknowledged) and before any payload is armed. */
    			ImageSize = 	 (uint32_t)gBootloaderData.ImageSize[0]
    			    			              | ((uint32_t)gBootloaderData.ImageSize[1] << 8)
    			    			              | ((uint32_t)gBootloaderData.ImageSize[2] << 16)
    			    			              | ((uint32_t)gBootloaderData.ImageSize[3] << 24);
    			BootDiag_SizeAdvertised(ImageSize, BOOT_IMAGE_CAPACITY);
    			if ((ImageSize == 0u) || (ImageSize > BOOT_IMAGE_CAPACITY))
    			{
    				printf("Size %lu rejected (capacity %lu)\r\n", (unsigned long)ImageSize, (unsigned long)BOOT_IMAGE_CAPACITY);
    				BootDiag_SizeRejected(ImageSize, BOOT_IMAGE_CAPACITY);
    				Boot_ResetToHandshake(BOOT_ABORT_SIZE_INVALID);
    				break;
    			}
    			printf("Size Received\r\n");
    			HAL_UART_Transmit(&huart1, (const uint8_t *) gBootloaderData.ImageSize, sizeof(gBootloaderData.ImageSize),  100);
    			Boot_SetState(EXPECTED_CRC);
    			(void)Boot_ArmRx((uint8_t *) gBootloaderData.ExpectedCRC, sizeof(gBootloaderData.ExpectedCRC));
    			break;

    		case EXPECTED_CRC:
    			if (memcmp((uint8_t*) gBootloaderData.ExpectedCRC, (const uint8_t[4]){0}, (uint32_t) sizeof(gBootloaderData.ExpectedCRC)))
    			{
    				printf("Expected CRC Received\r\n");
    				HAL_UART_Transmit(&huart1, (uint8_t*) gBootloaderData.ExpectedCRC, sizeof(gBootloaderData.ExpectedCRC), 100);
    				gBootloaderData.ImageIdx = 0u;
    				Boot_SetState(IMAGE);
    				Boot_ArmNextChunk();    /* first payload chunk; starts the timing marker */
    			}
    			else
    			{
    				Boot_ResetToHandshake(BOOT_ABORT_CRC_INVALID);
    			}
    			break;

    		case IMAGE:
    			if (gBootloaderData.ImageIdx == ImageSize)
    			{
    				printf("Image binary received\r\n");
    				HAL_UART_Transmit(&huart1, (uint8_t*) "Image Complete\r\n", 16, 100);
    				Boot_SetState(CONFIRM_CRC);
    			}
    			else
    			{
    				Boot_ArmNextChunk();
    				break;
    			}

    		case CONFIRM_CRC:
    			uint32_t wExpectedCRC = (gBootloaderData.ExpectedCRC[0] | gBootloaderData.ExpectedCRC[1] << 8
    					| gBootloaderData.ExpectedCRC[2] << 16 | (uint32_t) gBootloaderData.ExpectedCRC[3] << 24);
    			__HAL_RCC_CRC_CLK_ENABLE();
    			uint32_t wCalculatedCRC = HAL_CRC_Calculate(&hcrc, (const uint32_t*) gBootloaderData.ImageBuffer, (size_t) ImageSize);
    			if (wExpectedCRC != wCalculatedCRC)
    			{
    				printf("Incorrect CRC\r\n");
    				HAL_UART_Transmit(&huart1, (uint8_t*) "Incorrect CRC\r\n", 15, 100);
    				Boot_ResetToHandshake(BOOT_ABORT_CRC_INVALID);
    			}

    			else
    			{
    				printf("Correct CRC\r\n");
    				HAL_UART_Transmit(&huart1, (uint8_t*) "Correct CRC\r\n", 13, 100);
    				Boot_SetState(BOOTLOADER);
    				break;
    			}

    		default:
    			break;
    	}
    }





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
