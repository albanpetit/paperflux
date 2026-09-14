/*
AP33772S.h - Header file for the AP33772S USB-C PD 3.1 Sink Controller Arduino Library.

Version: 1.0.0
(c) 2024 CentyLab
www.centylab.com

This program is free software: you can redistribute it and/or modify
it under the terms of the version 3 GNU General Public License as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef __AP33772S__
#define __AP33772S__

#include "Arduino.h"
#include "Wire.h"

#define MAX_PDO_ENTRIES 13  // Define the maximum number of PDO entries you expect

#define AP33772S_ADDRESS 0x52
#define READ_BUFF_LENGTH 128
#define WRITE_BUFF_LENGTH 6
// Bytes fetched from CMD_SRCPDO: 2 per PDO entry
#define SRCPDO_READ_LENGTH (MAX_PDO_ENTRIES * 2)

#define CMD_STATUS    0x01 //Reset to 0 after very Read
#define CMD_MASK      0x02
#define CMD_OPMODE    0x03
#define CMD_CONFIG    0x04
#define CMD_PDCONFIG  0x05
#define CMD_SYSTEM    0x06
// Temperature setting register
#define CMD_TR25     0x0C 
#define CMD_TR50     0x0D 
#define CMD_TR75     0x0E
#define CMD_TR100    0x0F

//Power reading related
#define CMD_VOLTAGE   0x11
#define CMD_CURRENT   0x12
#define CMD_TEMP      0x13
#define CMD_VREQ      0x14
#define CMD_IREQ      0x15


#define CMD_VSELMIN   0x16 //Minimum Selection Voltage
#define CMD_UVPTHR    0x17
#define CMD_OVPTHR    0x18
#define CMD_OCPTHR    0x19
#define CMD_OTPTHR    0x1A
#define CMD_DRTHR     0x1B

#define CMD_SRCPDO    0x20

#define CMD_PD_REQMSG 0x31
#define CMD_PD_CMDMSG 0x32
#define CMD_PD_MSGRLT 0x33

typedef enum
{
  STARTED_MSK   = 1 << 0,     // 0000 0001
  READY_MSK     = 1 << 1,     // 0000 0010
  NEWPDO_MSK    = 1 << 2,     // 0000 0100
  UVP_MSK       = 1 << 3,     // 0000 1000
  OVP_MSK       = 1 << 4,     // 0001 0000
  OCP_MSK       = 1 << 5,     // 0010 0000
  OTP_MSK       = 1 << 6      // 0100 0000
} AP33772_MASK;

//DONE
typedef struct {
  union {
    struct {
      unsigned int voltage_max: 8;   // Bits 7:0, VOLTAGE_MAX field
      unsigned int peak_current: 2;  // Bits 9:8, PEAK_CURRENT field
      unsigned int current_max: 4;   // Bits 13:10, CURRENT_MAX field
      unsigned int type: 1;          // Bit 14, TYPE field
      unsigned int detect: 1;        // Bit 15, DETECT field
    } fixed;
    struct {
      unsigned int voltage_max: 8;   // Bits 7:0, VOLTAGE_MAX field
      unsigned int voltage_min: 2;   // Bits 9:8, VOLTAGE_MIN field
      unsigned int current_max: 4;   // Bits 13:10, CURRENT_MAX field
      unsigned int type: 1;          // Bit 14, TYPE field
      unsigned int detect: 1;        // Bit 15, DETECT field
    } pps;
  struct {
      unsigned int voltage_max: 8;   // Bits 7:0, VOLTAGE_MAX field
      unsigned int voltage_min: 2;   // Bits 9:8, VOLTAGE_MIN field
      unsigned int current_max: 4;   // Bits 13:10, CURRENT_MAX field
      unsigned int type: 1;          // Bit 14, TYPE field
      unsigned int detect: 1;        // Bit 15, DETECT field
    } avs;
  struct {
      byte byte0;
      byte byte1;
  };
  };
  // A `unsigned long data` member used to sit here, outside the union: unused,
  // and 4 bytes wide for a 2-byte register, which doubled the array footprint.
} SRC_SPRandEPR_PDO_Fields;

//DONE
typedef struct {
  union {
    struct {
      unsigned int VOLTAGE_SEL: 8;  // Bits 7:0, Output Voltage Select
      unsigned int CURRENT_SEL: 4;  // Bits 11:8, Operating Current Select
      unsigned int PDO_INDEX: 4;  // Bits 15:12, Source PDO index select
      
    } REQMSG_Fields;
    struct {
      byte byte0;
      byte byte1;
    };
  unsigned long data;
  };
} RDO_DATA_T;

class AP33772S
{
public:
  AP33772S(TwoWire &wire = Wire);

  // Fetch the source PDO profiles. Returns false if the controller does not
  // answer on I2C (absent, unpowered or wrong bus).
  bool begin();
  void displayProfiles();
  // Returns false if the request is rejected locally (bad index, not a fixed
  // profile, current out of range) or if the I2C write fails.
  bool setFixPDO(int pdoIndex, int max_current);
  bool setOutput(uint8_t flag);

  // Monitor functions — all return -1 if the I2C transaction fails
  // STATUS clears on read: each call returns what was latched since the last.
  int readStatus();
  int readVoltage();
  int readVREQ();
  int readIREQ();

  int findFixedPDO(int targetVoltageMV, int minCurrentMA);

private:
  // Both return false on I2C error (NACK or short read).
  // Non-static so they honour the TwoWire instance given to the constructor.
  bool i2c_read(byte slvAddr, byte cmdAddr, byte len);
  bool i2c_write(byte slvAddr, byte cmdAddr, byte len);
  TwoWire *_i2cPort = &Wire;
  byte readBuf[READ_BUFF_LENGTH] = {0};
  byte writeBuf[WRITE_BUFF_LENGTH] = {0};

  SRC_SPRandEPR_PDO_Fields SRC_SPRandEPRpdoArray[MAX_PDO_ENTRIES] = {0};

  //Helper functions
  void displayPDOInfo(int pdoIndex);
  const char* displaySPRVoltageMin(unsigned int voltage_min);
  const char* displayEPRVoltageMin(unsigned int voltage_min);
  const char* displayCurrentRange(unsigned int current_max);
  int currentMap(int current);
  int minCurrentCode(int current);
};



#endif
