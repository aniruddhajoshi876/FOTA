#include <stdio.h>
#include <unistd.h>
#include <sys/socket.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <stdint.h>
#include <libsocketcan.h>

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

  //Populate struct sockaddr_can
  struct sockaddr_can addr;
  memset(&addr, 0, sizeof(addr));
  addr.can_family = AF_CAN;
  addr.can_ifindex = ifr.ifr_ifindex;

  //Pass pointer cast to (struct sockaddr *) and byte size. binds can0 to socket
  bind(fd, (struct sockaddr*)&addr, sizeof(addr));
  
  return 0;

}

int CAN_RX(uint8_t* iRxData, struct can_frame* iRxFrame)
{
  NBytes = read(fd, iRxFrame, sizeof(*iRxFrame));

  if (iRxFrame->can_dlc == 0)
  {
    return 1;
  }
  
  memcpy(iRxData, iRxFrame->data, iRxFrame->can_dlc);
  return 0;
}

int CAN_TX(uint32_t iId, uint8_t iLen, uint8_t* iData)
{
  struct can_frame txFrame;
  memset(&txFrame, 0, sizeof(txFrame));
  memcpy(txFrame.data, iData, iLen);
  return write(fd, &txFrame, sizeof(struct can_frame));
}

int main()
{

  uint32_t NBytes;
  struct can_frame RxFrame;
  struct socket_can;
  int fd;
  
  if (CAN_init("can0", 1000000, &fd) < 0);
  uint8_t* RxData;

  if (fd < 0) { return 1; }

  while (1)
  {




  }

}

