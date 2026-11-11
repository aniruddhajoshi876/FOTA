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

#define IMAGE_SIZE_ID		0x01
#define IMAGE_DATA_ID		0x02

extern volatile uint64_t gImageSize;



#endif /* INC_BOOTLOADER_H_ */
