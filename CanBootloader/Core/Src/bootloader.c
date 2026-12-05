/*
 * bootloader.c
 *
 *  Created on: Nov 11, 2026
 *      Author: aniru
 */

#include "bootloader.h"
#include "boot_diag.h"

volatile uint32_t gImageSize;
__attribute__((aligned(8))) uint8_t gImageBuffer[MAX_BUFFER_SIZE];
volatile uint32_t gExpectedCRC;
volatile uint8_t gWriteIdx = 0;
volatile bool gImageComplete = false;

typedef void (*pFunction)(void);

static void jump_to_prev_application(void)
{

  // 3. Read the 32-bit execution address stored inside 0x08008004
  // We cast the number to a pointer to a volatile 32-bit unsigned integer, then dereference it.
    uint32_t jump_address = *(volatile uint32_t*)APP_RESET_VECTOR;

    // 4. Cast that raw 32-bit memory address into our function pointer type
    pFunction app_reset_handler = (pFunction)jump_address;

    // 5. Relocate the CPU Vector Table to match the application boundary
    // This points to the ARM Cortex-M Vector Table Offset Register (VTOR)
    BootDiag_MpuDisable();  // the application must not inherit the stack guard
    *(volatile uint32_t*)(0xE000ED08) = APP_START_ADDRESS;

    // 6. Call the function pointer to leap into the application!
    app_reset_handler();
}

static void WriteImage(void)
{
  __disable_irq();

  if (HAL_FLASH_Unlock() != HAL_OK) 
  {
    // Unlocking failed! 
    __enable_irq();
    jump_to_prev_application();
    return;
  }

  //Clear any lingering error flags from previous operations
  __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_ALL_ERRORS);

  HAL_FLASH_Unlock();

  /* 1. Erase destination pages */
  FLASH_EraseInitTypeDef wEraseHandle = {0};
  uint32_t wPageError;

  //the first page where you begin erasing flash
  uint32_t start_page = (APP_START_ADDRESS - FLASH_BASE) / FLASH_PAGE_SIZE;

  wEraseHandle.TypeErase = FLASH_TYPEERASE_PAGES;
  wEraseHandle.Banks = FLASH_BANK_1;
  wEraseHandle.Page = start_page;
  wEraseHandle.NbPages = (gImageSize + FLASH_PAGE_SIZE - 1U) / FLASH_PAGE_SIZE;

  HAL_FLASHEx_Erase(&wEraseHandle, &wPageError);

  if (wPageError != 0xFFFFFFFFU) {return;}
  uint64_t wData = UINT64_MAX;
  uint32_t wRemaining;
  uint32_t wCount;
  HAL_StatusTypeDef wStatus;
  for (int Offset; Offset < gImageSize; Offset+=8)
  {
	  wRemaining = gImageSize - Offset;
	  wCount = wRemaining < 8U ? wRemaining : 8U;
	  memcpy(&wData, &gImageBuffer[Offset], sizeof(wCount));
	  wStatus = HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, APP_START_ADDRESS, wData);

	  if (wStatus != HAL_OK) {return;}
  }

  HAL_FLASH_Lock();
}

__attribute__((naked, noreturn)) static void jumpToApp(uint32_t iMsp, uint32_t iResetHandler)
{
    __asm volatile(
        "msr msp, r0 \n"
        "bx r1      \n"
    );
}
void runBootloader(void)
{
  static uint32_t wStartTime = 0;
  while (!gImageComplete || HAL_GetTick() - wStartTime >= 10000)
  {
  }

  if (!gImageComplete || gExpectedCRC != HAL_CRC_Calculate(&hcrc, (uint32_t*)gImageBuffer, gImageSize))
  {
    return;
  }

  WriteImage();

  BootDiag_MpuDisable();  // the application must not inherit the stack guard
  jumpToApp(*(volatile uint32_t *)APP_START_ADDRESS, *(volatile uint32_t *)(APP_START_ADDRESS + 4U));
   


}


