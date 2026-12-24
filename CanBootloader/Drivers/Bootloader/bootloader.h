/*
 * bootloader.h
 *
 *  Created on: Nov 11, 2026
 *      Author: aniru
 */

#ifndef INC_BOOTLOADER_H_
#define INC_BOOTLOADER_H_

#include "fdcan.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "crc.h"
#include "usart.h"
#include <stdio.h>
#include <stdlib.h>


#define BOOTLOADER_ID		      (0x01)
#define BOOTLOADER_SIZE       	  (60 * 1024)
#define APP_START_ADDRESS     	  (0x08000000 + BOOTLOADER_SIZE)
#define APP_RESET_VECTOR          (APP_START_ADDRESS + 4) // 0x08008004
#define MAX_BUFFER_SIZE           (100 * 1024) // 102,400 bytes
#define START_PAGE				  (APP_START_ADDRESS - FLASH_BASE) / FLASH_PAGE_SIZE

#define BANK_A_START_ADDRESS	  APP_START_ADDRESS
#define BANK_A_RESET_VTOR		  APP_RESET_VECTOR

#define BANK_B_START_ADDRESS	  0x08040000U
#define BANK_B_RESET_VTOR 		  BANK_B_START_ADDRESS + 4U

#define BankA (TAMP->BKP10R)
#define BankB (TAMP->BKP11R)


typedef enum
{
	ACK,
	SIZE,
	EXPECTED_CRC,
	IMAGE,
	CONFIRM_CRC,
	BOOTLOADER
} BootloaderState;

typedef struct
{
	volatile uint8_t ImageSize[4];
	__attribute__((aligned(8))) uint8_t* ImageBuffer;
	volatile uint8_t ExpectedCRC[4];
	volatile uint32_t ImageIdx;
	volatile bool ImageComplete;
	uint8_t DmaBuffer[256];
	volatile uint16_t readIdx;
	volatile uint16_t wrapCount;
} BootloaderData;

typedef enum
{
	PENDING=0U,
	CONFIRMED=1U
}BankStatus;

/* Shared between main() and the USART1 callbacks (defined in main.c). */
extern volatile BootloaderState gBootloaderStates;
extern BootloaderData gBootloaderData;
extern volatile uint32_t ImageSize;

void runBootloader();
void AcquireNewImage(void);
void jump_to_prev_application(uint32_t iAppStartAdr, uint32_t iAppResetVtor);



#endif /* INC_BOOTLOADER_H_ */
