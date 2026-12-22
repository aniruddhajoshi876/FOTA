/*
 * bootloader.c
 *
 *  Created on: Nov 11, 2026
 *      Author: aniru
 */

#include "bootloader.h"
#include "boot_diag.h"
#include "tim.h"
typedef void (*pFunction)(void);

volatile BootloaderState gBootloaderStates={};
BootloaderData gBootloaderData={};
volatile uint32_t ImageSize=0;

void jump_to_prev_application(uint32_t iAppStartAdr, uint32_t iAppResetVtor)
{

	__disable_irq();                               // Mask interrupts during handoff
	HAL_TIM_Base_Stop_IT(&htim1);                 // Stop the timer and its update IRQ
	__HAL_TIM_CLEAR_FLAG(&htim1, TIM_FLAG_UPDATE);
	HAL_NVIC_DisableIRQ(TIM1_UP_TIM16_IRQn);
	HAL_NVIC_ClearPendingIRQ(TIM1_UP_TIM16_IRQn);

  // 3. Read the 32-bit execution address stored inside 0x08008004
  // We cast the number to a pointer to a volatile 32-bit unsigned integer, then dereference it.
    uint32_t jump_address = *(volatile uint32_t*)iAppResetVtor;

    // 4. Cast that raw 32-bit memory address into our function pointer type
    pFunction app_reset_handler = (pFunction)jump_address;

    // 5. Relocate the CPU Vector Table to match the application boundary
    // This points to the ARM Cortex-M Vector Table Offset Register (VTOR)
    BootDiag_MpuDisable();  // the application must not inherit the stack guard
    SCB->VTOR = iAppStartAdr;

    // 6. Call the function pointer to leap into the application
    app_reset_handler();
}

static void WriteImage(void)
{
  __disable_irq();

  if (HAL_FLASH_Unlock() != HAL_OK) 
  {
    // Unlocking failed! 
    __enable_irq();
//    jump_to_prev_application();
    return;
  }

  //Clear any lingering error flags from previous operations
  __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_ALL_ERRORS);

  HAL_FLASH_Unlock();

  /* 1. Erase destination pages */
  FLASH_EraseInitTypeDef wEraseHandle = {0};
  uint32_t wPageError = UINT32_MAX;

  //the first page where you begin erasing flash
  uint32_t start_page = START_PAGE;

  wEraseHandle.TypeErase = FLASH_TYPEERASE_PAGES;
  wEraseHandle.Banks = FLASH_BANK_1;
  wEraseHandle.Page = start_page;
  wEraseHandle.NbPages = (ImageSize + FLASH_PAGE_SIZE - 1U) / FLASH_PAGE_SIZE;

  /* One erase interval covers all the pages in this request. */
  BootDiag_EraseStart(&wEraseHandle);
  HAL_StatusTypeDef wStatus = HAL_FLASHEx_Erase(&wEraseHandle, &wPageError);
  BootDiag_EraseStop(wStatus, wPageError);

  if (wStatus != HAL_OK || wPageError != UINT32_MAX) {return;}

  uint64_t wData = UINT64_MAX;
  const uint32_t imageBytes = ImageSize;
  uint32_t offset;

  /* Time the whole image write. */
  BootDiag_WriteStart(APP_START_ADDRESS, imageBytes);
  for (offset = 0; offset < imageBytes; offset += 8U)
  {
    const uint32_t remaining = imageBytes - offset;
    const uint32_t count = remaining < 8U ? remaining : 8U;
    memcpy(&wData, &gBootloaderData.ImageBuffer[offset], count);
    wStatus = HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD,
                                APP_START_ADDRESS + offset, wData);
    if (wStatus != HAL_OK) {break;}
  }
  BootDiag_WriteStop(wStatus, APP_START_ADDRESS + offset);
  if (wStatus != HAL_OK) {return;}

  HAL_FLASH_Lock();
}

__attribute__((naked, noreturn)) static void jumpToApp(uint32_t iMsp, uint32_t iResetHandler)
{

    __asm volatile(
        "msr msp, r0 \n" //	Copies r0 into the main stack pointer. r0 is expected to hold iMsp, the first word of the app’s vector table.
        "bx r1      \n"	//	Branches to the address in r1. That is expected to be iResetHandler, the second word of the app’s vector table. This is where application code starts executing.
    );
}
void runBootloader(void)
{
  WriteImage();

  BootDiag_MpuDisable();  // the application must not inherit the stack guard

  HAL_TIM_Base_Stop_IT(&htim1);
  __HAL_TIM_CLEAR_FLAG(&htim1, TIM_FLAG_UPDATE);

  HAL_NVIC_DisableIRQ(TIM1_UP_TIM16_IRQn);
  HAL_NVIC_ClearPendingIRQ(TIM1_UP_TIM16_IRQn);

  SCB->VTOR = APP_START_ADDRESS;

  jumpToApp(*(volatile uint32_t *)APP_START_ADDRESS, *(volatile uint32_t *)(APP_START_ADDRESS + 4U));

}

void AcquireNewImage(void)
{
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
				Boot_ArmNextChunk();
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
				HAL_UART_AbortReceive(&huart1);
			}

			break;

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
				break;
			}

			else
			{
				printf("Correct CRC\r\n");
				HAL_UART_Transmit(&huart1, (uint8_t*) "Correct CRC\r\n", 13, 100);
				Boot_SetState(BOOTLOADER);
				break;
			}

		case BOOTLOADER:
			runBootloader();
			break;

		default:
			break;
	}
}


volatile bool RxReady = false;
volatile uint16_t gRxArmedLen = 0;   /* set by main before each image chunk is armed */
volatile bool gRxErrorAbort = false; /* HAL ended the receive after an error          */
void IncrementIndex(uint16_t iSize)
{
	/* Advance by what was actually armed and has now arrived. */
	const uint32_t idx = gBootloaderData.ImageIdx + iSize;
	gBootloaderData.ImageIdx = idx;
	BOOT_DIAG_CHUNK_DONE(idx);
	BootDiag_BytesLeft(ImageSize - idx);  /* bounds-checked before arming: idx <= ImageSize */
	if (idx == ImageSize)
	{
		BootDiag_TransferDone(idx);   /* final chunk arrived: stop the timing marker */
	}
}
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t iSize)
{
	BOOT_DIAG_RX_CB_START();
	uint32_t event = HAL_UARTEx_GetRxEventType(huart);
    if (huart == &huart1)
	{
		memcpy(&gBootloaderData.ImageBuffer[gBootloaderData.ImageIdx], gBootloaderData.DmaBuffer, iSize);
		IncrementIndex(iSize);
		RxReady=true;
    }
	BOOT_DIAG_RX_CB_STOP();
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
	BOOT_DIAG_RX_CB_START();
	if (huart == &huart1)
	{
		if (gBootloaderStates == IMAGE)
		{
			uint16_t bytesReceived = sizeof(gBootloaderData.DmaBuffer) - __HAL_DMA_GET_COUNTER(huart->hdmarx);
			IncrementIndex(bytesReceived);
			Boot_ArmNextChunk();
		}
		RxReady = true;
	}
	BOOT_DIAG_RX_CB_STOP();
}


void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
	if (huart == &huart1)
	{
		/* In DMA mode any UART error can end RX. Check the HAL state. */
		const bool rx_aborted = (huart->RxState == HAL_UART_STATE_READY);
		BootDiag_UartError(huart->ErrorCode, (uint32_t)gBootloaderStates,
		                   gBootloaderData.ImageIdx, rx_aborted);
		if (((huart->ErrorCode & HAL_UART_ERROR_DMA) != 0u) &&
		    (huart->hdmarx != NULL))
		{
			BootDiag_DmaError(huart->hdmarx->ErrorCode, (uint32_t)gBootloaderStates,
			                  gBootloaderData.ImageIdx);
		}
		if (rx_aborted)
		{
			gRxErrorAbort = true;
		}
	}
}

