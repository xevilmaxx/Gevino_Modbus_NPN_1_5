#include "project.h"

// Modbus holding-register firmware parameters.

void SetFirmwareParams()
{
  if(isCanDoSerialLog == true)
  {
    SerialUSB.println("SetFirmwareParams Invoked!");
  }
  //if you see strange base numberin the register you are trying to read and you know noone yet have written there
  //it might be becouse you havent allovccated registers on modbus
  //check SetUpModbusServer() just to be sure
  //long defaultValOfRegister = 0;

  unsigned long newDelayBetweenOpsVal = (unsigned long)modbusTCPServer.holdingRegisterRead(1);
  //SerialUSB.println(newDelayBetweenOpsVal);
  if(newDelayBetweenOpsVal > 0 && delayBetweenOps != newDelayBetweenOpsVal)
  {
    delayBetweenOps = newDelayBetweenOpsVal;
    //reset value, eventually may be used to tell counterpart that it was consumed
    //or simple safety guard if someone in future tries to averride it
    //modbusTCPServer.holdingRegisterWrite(1, 0);

    if(isCanDoSerialLog == true)
    {
      SerialUSB.print("new delayBetweenOps: ");
      SerialUSB.print(delayBetweenOps);
      SerialUSB.println();
    }
  }

  unsigned int newReadDhtSensorEach = (unsigned int)modbusTCPServer.holdingRegisterRead(2);
  //SerialUSB.println(newReadDhtSensorEach);
  if(newReadDhtSensorEach > 0 && readDhtSensorEach != newReadDhtSensorEach)
  {
    readDhtSensorEach = newReadDhtSensorEach;
    //reset value, eventually may be used to tell counterpart that it was consumed
    //or simple safety guard if someone in future tries to averride it
    //modbusTCPServer.holdingRegisterWrite(2, 0);

    if(isCanDoSerialLog == true)
    {
      SerialUSB.print("new readDhtSensorEach: ");
      SerialUSB.print(readDhtSensorEach);
      SerialUSB.println();
    }
  }

  unsigned int newReadEventualNewParamsEach = (unsigned int)modbusTCPServer.holdingRegisterRead(3);
  //SerialUSB.println(newReadEventualNewParamsEach);
  if(newReadEventualNewParamsEach > 0 && readEventualNewParamsEach != newReadEventualNewParamsEach)
  {
    readEventualNewParamsEach = newReadEventualNewParamsEach;
    //reset value, eventually may be used to tell counterpart that it was consumed
    //or simple safety guard if someone in future tries to averride it
    //modbusTCPServer.holdingRegisterWrite(3, 0);
    if(isCanDoSerialLog == true)
    {
      SerialUSB.print("new readEventualNewParamsEach: ");
      SerialUSB.print(readEventualNewParamsEach);
      SerialUSB.println();
    }
  }

  unsigned int newMaxSameKeepAlives = (unsigned int)modbusTCPServer.holdingRegisterRead(4);
  //deprecated: keepAliveTimeoutMs is now time based. HR4 is still read so that
  //existing tooling can write it without errors, but it no longer controls
  //connection lifetime.
  if(newMaxSameKeepAlives > 0 && maxSameKeepAlives != newMaxSameKeepAlives)
  {
    maxSameKeepAlives = newMaxSameKeepAlives;
    if(isCanDoSerialLog == true)
    {
      SerialUSB.print("new maxSameKeepAlives (ignored): ");
      SerialUSB.print(maxSameKeepAlives);
      SerialUSB.println();
    }
  }

  long newIsCanDoSerialLog = modbusTCPServer.holdingRegisterRead(5);
  if ((newIsCanDoSerialLog == 0 || newIsCanDoSerialLog == 1) &&
      isCanDoSerialLog != (newIsCanDoSerialLog == 1))
  {
    isCanDoSerialLog = (newIsCanDoSerialLog == 1);
    if(isCanDoSerialLog == true)
    {
      SerialUSB.println("new isCanDoSerialLog: 1");
    }
  }
}
