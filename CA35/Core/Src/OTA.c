#include <stdio.h>
#include <unistd.h>
#include <sys/socket.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <stdint.h>
#include <libsocketcan.h>
#include <string.h>
#include <termios.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

int fd;

int CAN_init(const char* iCanHandle, uint32_t iBitrate)
{
  can_do_stop(iCanHandle);
  can_set_bitrate(iCanHandle, iBitrate);
  can_do_start(iCanHandle);

  //set up socket
  fd = socket(PF_CAN, SOCK_RAW, CAN_RAW);
  if (fd < 0) { return 1; }

  //create an integer handle to can0
  struct ifreq ifr;
  strcpy(ifr.ifr_name, "can0");
  ioctl(fd, SIOCGIFINDEX, &ifr);

  //configure socket
  struct sockaddr_can addr;
  memset(&addr, 0, sizeof(addr)); 
  addr.can_family = AF_CAN;
  addr.can_ifindex = ifr.ifr_ifindex;

  //Pass pointer cast to (struct sockaddr *) and byte size. binds can0 to socket
  bind(fd, (struct sockaddr*)&addr, sizeof(addr));
  
  return 0;

}

int CAN_RX(struct can_frame* iRxFrame)
{
  return read(fd, iRxFrame, sizeof(*iRxFrame));
}

int CAN_TX(uint32_t iId, uint8_t iLen, uint8_t* iData)
{
  struct can_frame txFrame;
  memset(&txFrame, 0, sizeof(txFrame));
  memcpy(txFrame.data, iData, iLen);
  txFrame.can_id = iId;
  txFrame.len = iLen;
  return write(fd, &txFrame, sizeof(struct can_frame));
}


int ConfigureUart(int iFd)
{
	struct termios tty;

	//copy uart port settings into tty
	if (tcgetattr(iFd, &tty) == -1)
	{
		perror("tcgetattr");
		return -1;
	}

	//enter raw mode, turn echo off. treat uart as a stream of bytes.
	cfmakeraw(&tty);

	tty.c_cflag &= ~(CSTOPB | CRTSCTS); //one stop bit, no RTS/CTS
	tty.c_cflag |= (CLOCAL | CREAD);       // Ignore modem lines, enable RX
	tty.c_iflag &= ~(IXON | IXOFF | IXANY); //allow certain to pass as is instead of controlling uart port

  tty.c_cc[VMIN] = 0; //read timeout
  tty.c_cc[VTIME] = 10; //wait 1s after first byte receievd

  //set i/o baud rate to 115200
  if (cfsetispeed(&tty, B115200) == -1 || cfsetospeed(&tty, B115200) == -1)
  {
    perror("setting baud rate");
    return -1;
  }

  //apply settings to peripheral
  if (tcsetattr(iFd, TCSANOW, &tty) == -1)
  {
    perror("tcsetattr");
    return -1;
  }

  return 0;
}

static uint8_t image_buffer[100000];
static uint8_t buffer_crc[4];

static void fill_buffer_and_crc(void)
{
    uint32_t crc = 0xFFFFFFFFU;

    for (size_t i = 0; i < sizeof(image_buffer); i++)
    {
        image_buffer[i] = (uint8_t)(rand() & 0xFF);

        crc ^= (uint32_t)image_buffer[i] << 24;

        for (uint8_t bit = 0; bit < 8; bit++)
        {
            if (crc & 0x80000000U)
                crc = (crc << 1) ^ 0x04C11DB7U;
            else
                crc <<= 1;
        }
    }

    buffer_crc[3] = (uint8_t)(crc >> 24);
    buffer_crc[2] = (uint8_t)(crc >> 16);
    buffer_crc[1] = (uint8_t)(crc >> 8);
    buffer_crc[0] = (uint8_t)crc;
}

int main()
{
    int fd;

    fill_buffer_and_crc();

    //opens uart for i/o and not the controlling terminal. just a serial port
    if ((fd = open("/dev/ttySTM3", O_RDWR | O_NOCTTY)) == -1) {
        perror("open");
        return 1;
    }

    ConfigureUart(fd);

      uint8_t tx = 0xFF;
      uint8_t byte;

      const uint32_t value = 100000;
      const uint8_t size[4] = {
                              (uint8_t)(value & 0xFF),
                              (uint8_t)((value >> 8) & 0xFF),
                              (uint8_t)((value >> 16) & 0xFF),
                              (uint8_t)((value >> 24) & 0xFF)
                          }; 
      uint8_t size_ack[4]={0};

    while(1)
    {



      while (1)
      {
        write(fd, &tx, sizeof(tx));
        read(fd, &byte, 1);

        if (byte == 0xFF)
        {
          puts("Received ACK");
          break;
        }
      }

      while (1)
      {
        write(fd, size, sizeof(size));

        if ( (sizeof(size) == read(fd, &size_ack, sizeof(size_ack))) && 
              !(memcmp(&size, &size_ack, sizeof(size))))
        {
          puts("Received Size");
          break;
        }
      }

      uint8_t crc_ack[4];
      while (1)
      {
        write(fd, buffer_crc, sizeof(buffer_crc));
        read(fd, crc_ack, sizeof(crc_ack));

        if (!memcmp(crc_ack, buffer_crc, sizeof(buffer_crc)))
        {
          puts("Expected CRC received");
          break;
        }
      }


      uint32_t writeIdx=0;
      const uint8_t writeAck[16] = {
            0x49, 0x6D, 0x61, 0x67, 0x65, 0x20, 0x43, 0x6F,
            0x6D, 0x70, 0x6C, 0x65, 0x74, 0x65, 0x0D, 0x0A
        };
      uint8_t rxAck[16]={0};

	    while (1)
		  {
        if (writeIdx >= sizeof(image_buffer) && read(fd, rxAck, sizeof(rxAck))) 
        {
          if (!memcmp(rxAck, writeAck, sizeof(writeAck)))
          {
            puts("Binary transmitted");
            break;
          }

        }
				write(fd, &image_buffer[writeIdx], (sizeof(image_buffer) - writeIdx > 8) 
        ? 8 : (sizeof(image_buffer) - writeIdx));
        writeIdx+=8;
        usleep(500);	
    	}

      // "Correct CRC\r\n" — 13 bytes
      const uint8_t correctCrc[13] = {
          0x43, 0x6F, 0x72, 0x72, 0x65, 0x63, 0x74, 0x20,
          0x43, 0x52, 0x43, 0x0D, 0x0A
      };

      // "Incorrect CRC\r\n" — 15 bytes
      const uint8_t incorrectCrc[15] = {
          0x49, 0x6E, 0x63, 0x6F, 0x72, 0x72, 0x65, 0x63,
          0x74, 0x20, 0x43, 0x52, 0x43, 0x0D, 0x0A
      };
      
      uint8_t ConfirmCrcAck[15]={0};
      while (1)
		  {
        read(fd, ConfirmCrcAck, sizeof(ConfirmCrcAck));
        if (!memcmp(ConfirmCrcAck, correctCrc, sizeof(correctCrc)))
        {
          puts("Correct Crc");
          break;
        }

        if (!memcmp(ConfirmCrcAck, incorrectCrc, sizeof(incorrectCrc)))
        {
          puts("Incorrect Crc");
        }
    	}

    }
}

