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

  tty.c_cc[VMIN] = 1; //wait for at least one byte
  tty.c_cc[VTIME] = 10; //no read timeout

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

int main()
{
    int fd;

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
    }

}

