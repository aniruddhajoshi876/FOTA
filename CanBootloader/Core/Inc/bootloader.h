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


#define BOOTLOADER_ID		      (0x01)
#define BOOTLOADER_SIZE       	  (32 * 1024)
#define APP_START_ADDRESS     	  (0x08000000 + BOOTLOADER_SIZE)
#define APP_RESET_VECTOR          (APP_START_ADDRESS + 4) // 0x08008004
#define MAX_BUFFER_SIZE           (60 * 1024) // 61,440 bytes
#define START_PAGE				  (APP_START_ADDRESS - FLASH_BASE) / FLASH_PAGE_SIZE

extern volatile uint32_t gImageSize;
extern __attribute__((aligned(8))) uint8_t gImageBuffer[MAX_BUFFER_SIZE];
extern volatile uint32_t gExpectedCRC;
extern volatile uint8_t gWriteIdx;
extern volatile bool gImageComplete;

void runBootloader();


#endif /* INC_BOOTLOADER_H_ */
