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
/* Receive capacity derived from the actual array, not from MAX_BUFFER_SIZE. */
#define BOOT_IMAGE_CAPACITY   ((uint32_t)sizeof(((BootloaderData *)0)->ImageBuffer))
#define BOOT_CHUNK_SIZE       (8u)
#define BOOT_RECOVERY_RETRY_MS (100u)
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
volatile BootloaderState gBootloaderStates=0;
BootloaderData gBootloaderData={};
volatile uint32_t ImageSize=0;

/* Shared with usart.c callbacks. */
extern volatile bool     RxReady;
extern volatile uint16_t gRxArmedLen;     /* length of the armed image chunk  */
extern volatile bool     gRxErrorAbort;   /* HAL aborted the receive (ORE...) */

static uint8_t           sAck = 0x0;
static bool              sRecoveryPending = false;
static BootAbortReason   sRecoveryReason  = BOOT_ABORT_NONE;
static uint32_t          sRecoveryTick    = 0;

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* Every state transition goes through here so SystemView sees all of them. */
static void Boot_SetState(BootloaderState next)
{
  const BootloaderState prev = gBootloaderStates;
  gBootloaderStates = next;
  BootDiag_StateChange((uint32_t)prev, (uint32_t)next, gBootloaderData.ImageIdx);
}

/* Arm a receive and check the result. On failure the receive never started,
 * so no callback will come: schedule a recovery instead of waiting. */
static bool Boot_ArmRx(uint8_t *buf, uint16_t len)
{
  const HAL_StatusTypeDef st = HAL_UART_Receive_IT(&huart1, buf, len);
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
static void Boot_ResetToHandshake(BootAbortReason reason)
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

  sAck = 0x0;
  sRecoveryPending = false;
  (void)Boot_ArmRx(&sAck, sizeof(sAck));  /* sets sRecoveryPending again on failure */
}

/* Bounds-check, then arm the next image chunk. */
static void Boot_ArmNextChunk(void)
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
  if (Boot_ArmRx(&gBootloaderData.ImageBuffer[idx], (uint16_t)len))
  {
    BOOT_DIAG_CHUNK_ARMED(idx);
  }
}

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
  printf("CanBootloader started (build " __DATE__ " " __TIME__ ")\n");
  BootDiag_Init();        /* SystemView (bare-metal config), MPU stack guard */
  BootDiag_StateChange((uint32_t)gBootloaderStates, (uint32_t)gBootloaderStates, 0u); /* initial state */

  (void)Boot_ArmRx(&sAck, sizeof(sAck));
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */

    BootDiag_Poll();      /* stack low-water, rate-limited */

    /* A blocking UART error (ORE/RTO) ended the receive inside HAL: no
     * RxCplt will follow, so start over instead of waiting. */
    if (gRxErrorAbort)
    {
      Boot_ResetToHandshake(BOOT_ABORT_UART_ERROR);
    }

    /* A receive failed to arm: retry the fresh handshake periodically. */
    if (sRecoveryPending && ((HAL_GetTick() - sRecoveryTick) >= BOOT_RECOVERY_RETRY_MS))
    {
      sRecoveryTick = HAL_GetTick();
      Boot_ResetToHandshake(sRecoveryReason);
    }

    if (RxReady)
    {
    	RxReady=false;
    	switch (gBootloaderStates)
    	{
    		case ACK:
    			if (sAck == 0xFF)
    			{
    				printf("ACK Received\r\n");
    				HAL_UART_Transmit(&huart1, &sAck, 1, 100);
    				Boot_SetState(SIZE);
    				(void)Boot_ArmRx((uint8_t *) gBootloaderData.ImageSize, sizeof(gBootloaderData.ImageSize));
    			}
    			else
    			{
    				/* Not a handshake byte: discard and keep waiting for 0xFF. */
    				(void)Boot_ArmRx(&sAck, sizeof(sAck));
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
    				break;
    			}
    			Boot_ArmNextChunk();
    			break;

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
