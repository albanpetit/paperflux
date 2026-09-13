/*
AP33772S.cpp - Class file for the AP33772S USB-C PD 3.1 Sink Controller Arduino Library.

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

#if ARDUINO >= 100
#include "Arduino.h"
#else
#include "WProgram.h"
#endif

#include "AP33772S.h"
#include <Log.h>

int AP33772S::_voltageAVSbyte = 0;
int AP33772S::_currentAVSbyte = 0;
int AP33772S::_indexAVS = 0;

/**
 * @brief Class constuctor
 * @param &wire reference of Wire class. Pass in Wire or Wire1
 */
AP33772S::AP33772S(TwoWire &wire)
{
    _i2cPort = &wire;
}

/**
 * @brief Check if power supply is good and fetch the PDO profile
 * @return false if the controller does not answer on I2C
 */
bool AP33772S::begin()
{
    delay(100);
  
    /*
    After boot up expect:
    NEWPDO      = 1
    READY       = 1
    STARTED     = 1
    After read, STATUS reg will reset back to 0
    */

    // i2c_read(AP33772S_ADDRESS, CMD_STATUS, 1); // CMD: Read Status into read buff
    // uint8_t temp = readBuf[0] & 0b00000111; //Isolate bit 0 to 2
    // if(temp == 0b111) // NEWPDO = 1, I2C READY = 1, STARTED = 1;
    // {
    //     delay(100); //delay 100ms
    //     i2c_read(AP33772S_ADDRESS, CMD_SRCPDO, 26);
    //     Serial.println("Profile list detected: ");
    // }

    //Reread profile at startup
    if (!i2c_read(AP33772S_ADDRESS, CMD_SRCPDO, SRCPDO_READ_LENGTH)) {
        Log::error("USB-PD", "Controller not responding at 0x%02X", AP33772S_ADDRESS);
        return false;
    }

    for (int i = 0; i < SRCPDO_READ_LENGTH; i += 2) {
        // Store the bytes in the array of structs
        int pdoIndex = (i / 2);  // Calculate the PDO index
        SRC_SPRandEPRpdoArray[pdoIndex].byte0 = readBuf[i];
        SRC_SPRandEPRpdoArray[pdoIndex].byte1 = readBuf[i + 1];
        // displayPDOInfo(pdoIndex);
    }

    //Populate internal variable
    mapPPSAVSInfo();
    return true;
}

/**
 * @brief Print all available profile out to Serial
 */
void AP33772S::displayProfiles()
{
  Log::info("USB-PD", "PDO profiles:");
  for (int i = 0; i < MAX_PDO_ENTRIES; i++) {
    displayPDOInfo(i);
  }
}

/**
 * @brief Decode PDO information from SRC_SPRandEPR_PDO_Fields
 * @param pdoIndex feed from loop
 */
void AP33772S::displayPDOInfo(int pdoIndex) {
  bool isEPR = (pdoIndex >= 7 && pdoIndex <= 12);
  if (SRC_SPRandEPRpdoArray[pdoIndex].byte0 == 0 && SRC_SPRandEPRpdoArray[pdoIndex].byte1 == 0)
    return;

  char buf[80];
  int voltMax = SRC_SPRandEPRpdoArray[pdoIndex].fixed.voltage_max * (isEPR ? 200 : 100);
  const char* zone = pdoIndex <= 6 ? "SPR" : "EPR";

  if (SRC_SPRandEPRpdoArray[pdoIndex].fixed.type == 0) {
    snprintf(buf, sizeof(buf), "PDO%d [%s] Fixed  %5dmV  %s",
      pdoIndex + 1, zone, voltMax,
      displayCurrentRange(SRC_SPRandEPRpdoArray[pdoIndex].fixed.current_max));
  } else {
    const char* kind   = isEPR ? "AVS" : "PPS";
    const char* vmin   = isEPR
      ? displayEPRVoltageMin(SRC_SPRandEPRpdoArray[pdoIndex].avs.voltage_min)
      : displaySPRVoltageMin(SRC_SPRandEPRpdoArray[pdoIndex].pps.voltage_min);
    snprintf(buf, sizeof(buf), "PDO%d [%s] %s    %s..%dmV  %s",
      pdoIndex + 1, zone, kind, vmin, voltMax,
      displayCurrentRange(SRC_SPRandEPRpdoArray[pdoIndex].fixed.current_max));
  }
  Log::info("USB-PD", "%s", buf);
}

/**
 * @brief Search through the list of profile and look for PPS, AVS
 * @bug If system has 2 PPS profiles. The index only show the last one. Use displayPDOInfo() to check.
 */
void AP33772S::mapPPSAVSInfo()
{
  for(int i = 1; i<=13; i++)
  {
    if(i < 8 && SRC_SPRandEPRpdoArray[i-1].pps.type == 1)
    {
      Log::info("USB-PD", "PPS profile at index %d", i);
      _indexPPSUser = i;
    }
    else if(i >= 8 && SRC_SPRandEPRpdoArray[i-1].avs.type == 1)
    {
      Log::info("USB-PD", "AVS profile at index %d", i);
      _indexAVSUser = i;
    }
  }
}


/**
 * @brief Request fixed PDO voltage, work for both standard and EPR mode
 * @param pdoIndex index 1
 * @param max_current unit in mA
 */
bool AP33772S::setFixPDO(int pdoIndex, int max_current)
{
  // cancelAVSTimer();

  // Zero-initialised: VOLTAGE_SEL (bits 7:0) is not meaningful for a fixed PDO
  // but is still transmitted, so it must not carry stack garbage.
  RDO_DATA_T rdoData = {0};

  // Max current sanity check
  if(max_current <= 0) return false;

  if(pdoIndex < 1 || pdoIndex > MAX_PDO_ENTRIES) {
    Log::warn("USB-PD", "PDO index %d out of range", pdoIndex);
    return false;
  }

  // For Fix voltage, only need to set PDO_INDEX and CURRENT_SEL
  // No need to change the selected voltage
  // handle the same in standard as well as EPR

  // PDO index need to be fixed type
  if(SRC_SPRandEPRpdoArray[pdoIndex-1].fixed.type != 0) {
    Log::warn("USB-PD", "PDO %d is not a fixed profile", pdoIndex);
    return false;
  }

  int currentCode = currentMap(max_current);
  if(currentCode < 0) {
    Log::warn("USB-PD", "Current %dmA out of encodable range", max_current);
    return false;
  }
  if(currentCode > (int)SRC_SPRandEPRpdoArray[pdoIndex-1].fixed.current_max)
  {
    Log::warn("USB-PD", "Current %dmA exceeds PDO %d capacity", max_current, pdoIndex);
    return false;
  }

  rdoData.REQMSG_Fields.PDO_INDEX = pdoIndex;
  rdoData.REQMSG_Fields.CURRENT_SEL = currentCode;
  // Note: For profile less than or equal to 3A power, CURRENT_SEL = 9 will not work.
  // rdoData.REQMSG_Fields.CURRENT_SEL = 9;
  writeBuf[0] = rdoData.byte0;  // Bits 7:0
  writeBuf[1] = rdoData.byte1;  // Bits 15:8
  return i2c_write(AP33772S_ADDRESS, CMD_PD_REQMSG, 2);
}

/**
 * @brief Request PPS voltage
 * @param pdoIndex index 1
 * @param target_voltage unit in mV
 * @param max_current unit in mA
 * @bug only work if min PPS voltage is 3.3V
 */
bool AP33772S::setPPSPDO(int pdoIndex, int target_voltage, int max_current)
{
  // cancelAVSTimer();
  RDO_DATA_T rdoData = {0};

  if(pdoIndex < 1 || pdoIndex >= 8) {
    Log::warn("USB-PD", "PPS index %d out of SPR range", pdoIndex);
    return false;
  }
  if(SRC_SPRandEPRpdoArray[pdoIndex-1].pps.type != 1) {
    Log::warn("USB-PD", "PDO %d is not a PPS profile", pdoIndex);
    return false;
  }

  int currentCode = currentMap(max_current);
  if(currentCode < 0) {
    Log::warn("USB-PD", "PPS current %dmA out of encodable range", max_current);
    return false;
  }
  if(currentCode > (int)SRC_SPRandEPRpdoArray[pdoIndex-1].pps.current_max)
  {
    Log::warn("USB-PD", "PPS current %dmA exceeds PDO %d capacity", max_current, pdoIndex);
    return false;
  }

  // voltage_min encodes a range selector, not a voltage. 0 means the source
  // did not advertise one, in which case the PPS floor of 3300mV applies.
  int voltage_min_decoded = 3300;

  if(target_voltage < voltage_min_decoded ||
        target_voltage > SRC_SPRandEPRpdoArray[pdoIndex-1].pps.voltage_max*100)
  {
    Log::warn("USB-PD", "PPS voltage %dmV out of range for PDO %d", target_voltage, pdoIndex);
    return false;
  }

  rdoData.REQMSG_Fields.PDO_INDEX = pdoIndex;
  rdoData.REQMSG_Fields.VOLTAGE_SEL = target_voltage/100;  // Output Voltage in 100mV units
  rdoData.REQMSG_Fields.CURRENT_SEL = currentCode;

  writeBuf[0] = rdoData.byte0;  // Bits 7:0
  writeBuf[1] = rdoData.byte1;  // Bits 15:8
  return i2c_write(AP33772S_ADDRESS, CMD_PD_REQMSG, 2);
}

/**
 * @brief Request AVS voltage
 * @param pdoIndex index 1
 * @param target_voltage unit in mV
 * @param max_current unit in mA
 * @bug only work if min AVS voltage is 15V, AVS max voltage is not capped at 30V
 */
bool AP33772S::setAVSPDO(int pdoIndex, int target_voltage, int max_current)
{
  // cancelAVSTimer();

  RDO_DATA_T rdoData = {0};

  if(pdoIndex < 8 || pdoIndex > MAX_PDO_ENTRIES) {
    Log::warn("USB-PD", "AVS index %d out of EPR range", pdoIndex);
    return false;
  }
  if(SRC_SPRandEPRpdoArray[pdoIndex-1].avs.type != 1) {
    Log::warn("USB-PD", "PDO %d is not an AVS profile", pdoIndex);
    return false;
  }

  int currentCode = currentMap(max_current);
  if(currentCode < 0) {
    Log::warn("USB-PD", "AVS current %dmA out of encodable range", max_current);
    return false;
  }
  if(currentCode > (int)SRC_SPRandEPRpdoArray[pdoIndex-1].avs.current_max)
  {
    Log::warn("USB-PD", "AVS current %dmA exceeds PDO %d capacity", max_current, pdoIndex);
    return false;
  }

  // voltage_min encodes a range selector, not a voltage. 0 means the source
  // did not advertise one, in which case the AVS floor of 15000mV applies.
  int voltage_min_decoded = 15000;

  if(target_voltage < voltage_min_decoded ||
        target_voltage > SRC_SPRandEPRpdoArray[pdoIndex-1].avs.voltage_max*200)
  {
    Log::warn("USB-PD", "AVS voltage %dmV out of range for PDO %d", target_voltage, pdoIndex);
    return false;
  }

  rdoData.REQMSG_Fields.PDO_INDEX = pdoIndex;
  rdoData.REQMSG_Fields.VOLTAGE_SEL = target_voltage/200;  // Output Voltage in 200mV units
  rdoData.REQMSG_Fields.CURRENT_SEL = currentCode;

  writeBuf[0] = rdoData.byte0;  // Bits 7:0
  writeBuf[1] = rdoData.byte1;  // Bits 15:8
  bool ok = i2c_write(AP33772S_ADDRESS, CMD_PD_REQMSG, 2);

  _indexAVS = rdoData.REQMSG_Fields.PDO_INDEX;
  _voltageAVSbyte = rdoData.REQMSG_Fields.VOLTAGE_SEL;
  _currentAVSbyte = rdoData.REQMSG_Fields.CURRENT_SEL;

  // Required to maintain AVS voltage negotiation.
  // setupAVSTimer();
  return ok;
}

// void AP33772S::timerISR1()
// {
//   // Clear the alarm irq
//   hw_clear_bits(&timer_hw->intr, 1u << ALARM_NUM1);

//   // Reset the alarm register
//   timer_hw->alarm[ALARM_NUM1] = timer_hw->timerawl + DELAY1;

//   RDO_DATA_T rdoData;
//   rdoData.REQMSG_Fields.PDO_INDEX = _indexAVS;
//   rdoData.REQMSG_Fields.VOLTAGE_SEL = _voltageAVSbyte;
//   rdoData.REQMSG_Fields.CURRENT_SEL = _currentAVSbyte;

//   // Trying to call non static function/variable
//   // TODO Check scope if keep spawning too many object
//   writeBuf[0] = rdoData.byte0;  // Store the upper 8 bits
//   writeBuf[1] = rdoData.byte1;  // Store the lower 8 bits
//   i2c_write(AP33772S_ADDRESS, CMD_PD_REQMSG, 2);
// }

// void AP33772S::setupAVSTimer()
// {
//   // Set up 0.5s timer using timer1
//   hw_set_bits(&timer_hw->inte, 1u << ALARM_NUM1);
//   // Associate an interrupt handler with the ALARM_IRQ
//   irq_set_exclusive_handler(ALARM_IRQ1, timerISR1);
//   // Enable the alarm interrupt
//   irq_set_enabled(ALARM_IRQ1, true);
//   // Write the lower 32 bits of the target time to the alarm register, arming it.
//   timer_hw->alarm[ALARM_NUM1] = timer_hw->timerawl + DELAY1;
// }

// void AP33772S::cancelAVSTimer()
// {
//   hw_clear_bits(&timer_hw->inte, 1u << ALARM_NUM1); // Disable alarm interrupt
//   hw_set_bits(&timer_hw->intr, 1u << ALARM_NUM1);   // Clear pending interrupt
// }


/**
 * @brief Set resistance value of 10K NTC at 25C, 50C, 75C and 100C.
 *          Default is 10000, 4161, 1928, 974Ohm
 * @param TR25, TR50, TR75, TR100 unit in Ohm
 * @attention Blocking function due to long I2C write, min blocking time 15ms
 */
void AP33772S::setNTC(int TR25, int TR50, int TR75, int TR100)
{
  writeBuf[0] = TR25 & 0xff;
  writeBuf[1] = (TR25 >> 8) & 0xff;
  i2c_write(AP33772S_ADDRESS, CMD_TR25, 2);
  delay(5);
  writeBuf[0] = TR50 & 0xff;
  writeBuf[1] = (TR50 >> 8) & 0xff;
  i2c_write(AP33772S_ADDRESS, CMD_TR50, 2);
  delay(5);
  writeBuf[0] = TR75 & 0xff;
  writeBuf[1] = (TR75 >> 8) & 0xff;
  i2c_write(AP33772S_ADDRESS, CMD_TR75, 2);
  delay(5);
  writeBuf[0] = TR100 & 0xff;
  writeBuf[1] = (TR100 >> 8) & 0xff;
  i2c_write(AP33772S_ADDRESS, CMD_TR100, 2);
}

/**
 * @brief Read NTC temperature
 * @return tempearture in C
 */
int AP33772S::readTemp()
{
    if (!i2c_read(AP33772S_ADDRESS, CMD_TEMP, 1)) return -1;
    return readBuf[0]; // I2C read return 1C/LSB
}

/**
 * @brief Read VBUS voltage
 * @return voltage in mV
 */
int AP33772S::readVoltage()
{
    if (!i2c_read(AP33772S_ADDRESS, CMD_VOLTAGE, 2)) return -1;
    return ((readBuf[1] << 8) | readBuf[0]) * 80; // I2C read return 80mV/LSB
}

/**
 * @brief Read VBUS current
 * @return current in mA
 */
int AP33772S::readCurrent()
{
    if (!i2c_read(AP33772S_ADDRESS, CMD_CURRENT, 1)) return -1;
    return readBuf[0] * 24; // I2C read return 24mA/LSB
}

/**
 * @brief Read VREQ The latest requested voltage negotiated with the source
 * @return voltage in mV
 */
int AP33772S::readVREQ()
{
    if (!i2c_read(AP33772S_ADDRESS, CMD_VREQ, 1)) return -1;
    return readBuf[0] * 50; // I2C read return 50mV/LSB
}

/**
 * @brief Read IREQ The latest requested voltage negotiated with the source
 * @return current in mA
 */
int AP33772S::readIREQ()
{
    if (!i2c_read(AP33772S_ADDRESS, CMD_IREQ, 1)) return -1;
    return readBuf[0] * 10; // I2C read return 10mA/LSB
}

/**
 * @brief Read VSELMIN register. The Minimum Selection Voltage
 * @return voltage in mV
 */
int AP33772S::readVSELMIN()
{
  if (!i2c_read(AP33772S_ADDRESS, CMD_VSELMIN, 1)) return -1;
  return readBuf[0] * 200; // I2C read return 200mV/LSB
}

/**
 * @brief Set VSELMIN register. The Minimum Selection Voltage
 * @param voltage in mV
 */
void AP33772S::setVSELMIN(int voltage)
{
  writeBuf[0] = voltage/200; // 200mV/LSB
  i2c_write(AP33772S_ADDRESS, CMD_VSELMIN, 1);
}

/**
 * @brief Read UVP Threshold, percentage(%) of VREQ
 * @return percentage, should only return 80%, 75%, or 70%. -1 for error
 */
int AP33772S::readUVPTHR()
{
  if (!i2c_read(AP33772S_ADDRESS, CMD_UVPTHR, 1)) return -1;
  switch(readBuf[0])
  {
    case 1:
      return 80;
    case 2:
      return 75;
    case 3:
      return 70;
  }
  return -1;
}

/**
 * @brief Set UVP Threshold, percentage(%) of VREQ
 * @param value percentage. If 80% then value = 80
 */
void AP33772S::setUVPTHR(int value)
{
  switch(value)
  {
    case 80:
      writeBuf[0] = 1;
      break;
    case 75:
      writeBuf[0] = 2;
      break;
    case 70:
      writeBuf[0] = 3;
      break;
    default:
      Log::warn("USB-PD", "UVP threshold %d%% invalid (expected 70, 75 or 80)", value);
      return;
  }
  i2c_write(AP33772S_ADDRESS, CMD_UVPTHR, 1);
}

/**
 * @brief Read OVP Threshold Voltage is the VREQ voltage plus OVPTHR offset voltage (mV)
 * @return voltage in mV
 */
int AP33772S::readOVPTHR()
{
  if (!i2c_read(AP33772S_ADDRESS, CMD_OVPTHR, 1)) return -1;
  return readBuf[0] * 80; // I2C read return 80mV/LSB
}

/**
 * @brief Set OVP Threshold Voltage is the VREQ voltage plus OVPTHR offset voltage (mV)
 * @param voltage in mV
 */
void AP33772S::setOVPTHR(int value)
{
  writeBuf[0] = value/80; //80mV/LSB
  i2c_write(AP33772S_ADDRESS, CMD_OVPTHR, 1);
}

int AP33772S::readOCPTHR()
{
  if (!i2c_read(AP33772S_ADDRESS, CMD_OCPTHR, 1)) return -1;
  return readBuf[0] * 50; // I2C read return 50mA/LSB
}
void AP33772S::setOCPTHR(int value)
{
  writeBuf[0] = value/50; // 50mA/LSB
  i2c_write(AP33772S_ADDRESS, CMD_OCPTHR, 1);
}
int AP33772S::readOTPTHR()
{
  if (!i2c_read(AP33772S_ADDRESS, CMD_OTPTHR, 1)) return -1;
  return readBuf[0]; // I2C read return 1C/LSB
}
void AP33772S::setOTPTHR(int value)
{
  writeBuf[0] = value; // 1C/LSB
  i2c_write(AP33772S_ADDRESS, CMD_OTPTHR, 1);
}
int AP33772S::readDRTHR()
{
  if (!i2c_read(AP33772S_ADDRESS, CMD_DRTHR, 1)) return -1;
  return readBuf[0]; // I2C read return 1C/LSB
}
void AP33772S::setDRTHR(int value)
{
  writeBuf[0] = value; // 1C/LSB
  i2c_write(AP33772S_ADDRESS, CMD_DRTHR, 1);
}


/**
 * @brief Get internal PPS profile index (index start at 1)
 * @return indexPPS
 */
int AP33772S::getPPSIndex()
{
  return _indexPPSUser;
}

/**
 * @brief Get internal AVS profile index (index start at 1)
 * @return indexAVS
 */
int AP33772S::getAVSIndex()
{
  return _indexAVSUser;
}


const char* AP33772S::displaySPRVoltageMin(unsigned int voltage_min) {
  switch (voltage_min) {
    case 1:  return "3300mV";
    case 2:  return "3300..5000mV";
    default: return "?mV";
  }
}

const char* AP33772S::displayEPRVoltageMin(unsigned int voltage_min) {
  switch (voltage_min) {
    case 1:  return "15000mV";
    case 2:  return "15000..20000mV";
    default: return "?mV";
  }
}

/**
 * @brief take in current in mA unit
 * @return value from 0 to 15
 * @return -1 if there is an error
 *
 * CURRENT_SEL is the 4-bit field of PD_REQMSG (user guide, table "PD_REQMSG"):
 *   0: 1.00A  1: 1.25A  ...  14: 4.50A  15: 5.00A or maximum current
 * The step is 250mA from code 1 to 14 — there is no 4.75A code, 15 jumps
 * straight to 5A.
 */
int AP33772S::currentMap(int current)
{
  // Check if the value is out of bounds
  if (current < 0 || current > 5000) {
      return -1; // Return -1 for invalid inputs
  }

  // Code 15 is the only encoding for 5A.
  if (current >= 5000) {
      return 15;
  }

  // If value is below 1250, return 0
  if (current < 1250) {
      return 0;
  }

  // Calculate the result for ranges above 1250. The result must stay inside
  // the 4-bit field: 5000mA used to compute 16, which overflowed CURRENT_SEL
  // and silently requested 1A. Anything between 4.50A and 5A has no code of
  // its own, so it rounds down rather than over-requesting 5A.
  int code = ((current - 1250) / 250) + 1;
  return code > 14 ? 14 : code;
}

/**
 * @brief Search for a fixed PDO matching a target voltage with at least a minimum current
 * @param targetVoltageMV target voltage in mV (e.g. 9000 for 9V, 5000 for 5V)
 * @param minCurrentMA minimum acceptable current in mA (e.g. 2000 for 2A)
 * @return 1-based PDO index if found, -1 otherwise
 */
int AP33772S::findFixedPDO(int targetVoltageMV, int minCurrentMA)
{
  int minCurrentCode = currentMap(minCurrentMA);
  if (minCurrentCode < 0) return -1; // invalid current argument

  for (int i = 0; i < MAX_PDO_ENTRIES; i++) {
    // Skip empty entries
    if (SRC_SPRandEPRpdoArray[i].byte0 == 0 && SRC_SPRandEPRpdoArray[i].byte1 == 0)
      continue;

    // Only fixed PDOs (type == 0)
    if (SRC_SPRandEPRpdoArray[i].fixed.type != 0)
      continue;

    // SPR (indices 0-6): voltage unit = 100mV
    // EPR (indices 7-12): voltage unit = 200mV
    bool isEPR = (i >= 7);
    int voltageMV = SRC_SPRandEPRpdoArray[i].fixed.voltage_max * (isEPR ? 200 : 100);

    if (voltageMV != targetVoltageMV)
      continue;

    // Check that the PDO supports at least minCurrentMA
    if ((int)SRC_SPRandEPRpdoArray[i].fixed.current_max < minCurrentCode)
      continue;

    return i + 1; // 1-based index expected by setFixPDO()
  }
  return -1;
}

const char* AP33772S::displayCurrentRange(unsigned int current_max) {
  switch (current_max) {
    case 0:  return "<1.25A";
    case 1:  return "1.25A";
    case 2:  return "1.50A";
    case 3:  return "1.75A";
    case 4:  return "2.00A";
    case 5:  return "2.25A";
    case 6:  return "2.50A";
    case 7:  return "2.75A";
    case 8:  return "3.00A";
    case 9:  return "3.25A";
    case 10: return "3.50A";
    case 11: return "3.75A";
    case 12: return "4.00A";
    case 13: return "4.25A";
    case 14: return "4.50A";
    case 15: return ">5.00A";
    default: return "?A";
  }
}

/**
 * @brief Turn on/off the NMOS switch
 * @param flag 0 or 1 for OFF/ON
 * @return true if the flag is valid and the I2C write succeeded
 * @bug can add code to check Vout voltage to ensure on or off, worry about settle time required for VOUT
 */
bool AP33772S::setOutput(uint8_t flag){
    switch(flag){
        case 0:
            writeBuf[0] = 0b00010001; //turn off
            return i2c_write(AP33772S_ADDRESS, CMD_SYSTEM, 1);
        case 1:
            writeBuf[0] = 0b00010010; //turn on
            return i2c_write(AP33772S_ADDRESS, CMD_SYSTEM, 1);
        default:
            return false; //Error, dont know the input
    }
}

//** Need basic I2C function here */

bool AP33772S::i2c_read(byte slvAddr, byte cmdAddr, byte len)
{
    memset(readBuf, 0, READ_BUFF_LENGTH);
    if (len > READ_BUFF_LENGTH) return false;

    _i2cPort->beginTransmission(slvAddr); // transmit to device SLAVE_ADDRESS
    _i2cPort->write(cmdAddr);             // sets the command register
    if (_i2cPort->endTransmission() != 0)  // stop transmitting
    {
        Log::error("USB-PD", "I2C NACK addressing cmd 0x%02X", cmdAddr);
        return false;
    }

    // request len bytes from peripheral device
    if (_i2cPort->requestFrom(slvAddr, len) != len)
    {
        Log::error("USB-PD", "I2C short read on cmd 0x%02X", cmdAddr);
        return false;
    }

    byte i = 0;
    while (_i2cPort->available() && i < len)
    {
        readBuf[i] = (byte)_i2cPort->read();
        i++;
    }
    return true;
}

bool AP33772S::i2c_write(byte slvAddr, byte cmdAddr, byte len)
{
    _i2cPort->beginTransmission(slvAddr); // transmit to device SLAVE_ADDRESS
    _i2cPort->write(cmdAddr);             // sets the command register
    _i2cPort->write(writeBuf, len);       // write data with len
    bool ok = (_i2cPort->endTransmission() == 0); // stop transmitting

    if (!ok) Log::error("USB-PD", "I2C write failed on cmd 0x%02X", cmdAddr);

    // clear writeBuffer
    memset(writeBuf, 0, WRITE_BUFF_LENGTH);
    return ok;
}
