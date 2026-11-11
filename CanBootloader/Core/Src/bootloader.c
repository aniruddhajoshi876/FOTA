/*
 * bootloader.c
 *
 *  Created on: Nov 11, 2026
 *      Author: aniru
 */

#include "bootloader.h"

volatile uint32_t gImageSize;
__attribute__((aligned(4))) uint8_t gImageBuffer[MAX_BUFFER_SIZE];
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
    *(volatile uint32_t*)(0xE000ED08) = APP_START_ADDRESS;

    // 6. Call the function pointer to leap into the application!
    app_reset_handler();
}

static HAL_StatusTypeDef EraseFlash(uint32_t iStartAdr, uint32_t iSize)
{
  FLASH_EraseInitTypeDef wEraseHandle;
  uint32_t wPageError=0;

  //the first page where you begin erasing flash
  uint32_t start_page = (start_address - FLASH_BASE) / FLASH_PAGE_SIZE;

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
  // (Crucial step for STM32G4 to ensure smooth writes)
  __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_ALL_ERRORS);


}

static void enterApplication(void)
{
  //set msp
  //call reset handler
}


void runBootloader(void)
{
  static uint32_t wStartTime = 0;
  while (!gImageComplete || HAL_GetTick() - wStartTime <= 10000)
  {
  }

  if (!gImageComplete || gExpectedCRC != HAL_CRC_Calculate(&hcrc, (uint32_t*)gImageBuffer, gImageSize)
  {
    jump_to_prev_application();
    return;
  }
   


}


