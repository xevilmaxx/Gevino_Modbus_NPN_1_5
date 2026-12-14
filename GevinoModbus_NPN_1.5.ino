#include "project.h"

void setup() {

  SerialUSB.begin(9600);
  /*while (!SerialUSB) {
    ; // wait for serial port to connect. Needed for native USB port only
    }*/
  
  // SerialUSB.print("Free RAM at start up=");
  // SerialUSB.println(freeMemory());

  dht.begin();
  gevino_io_setup();
  OpenEthernet();
  SetUpModbusServer();
  initDiscovery();

  // Password hash lives in the last flash row, so it survives reboot/OTA.
  webConfig = gevinoReadConfig();
  gevinoOtaReset(otaUpload);

  // One initial sensor sample while no Modbus client can be delayed by it.
  readDhtValues();

  // SerialUSB.print("Free RAM after start up=");
  // SerialUSB.println(freeMemory());

  // SerialUSB.println(UINT_MAX);
}

void loop() {

  serviceLink();

  // Poll for clients on EVERY outer iteration. A newcomer is never blocked by
  // a half-open session: the multi-client server either uses a free slot or
  // replaces the least-recently-active one.
  // accept() hands over each connection exactly once. available() would
  // return the same established socket again whenever it has pending bytes,
  // which used to create duplicate slots and drop the real client.
  // During an OTA upload no Modbus master is accepted; the web slot owns all
  // Ethernet resources until the reboot.
  EthernetClient newClient = otaMaintenance ? EthernetClient() : server.accept();
  if (newClient) {
    newClient.setConnectionTimeout(10);
    bool wasEmpty = modbusTCPServer.clientCount() == 0;

    if (modbusTCPServer.accept(newClient) == false) {
      newClient.stop();
      if (isCanDoSerialLog == true) {
        SerialUSB.println("modbus client rejected");
      }
    } else {
      if (wasEmpty) {
        // First client after an idle period: restart the sensor cadence.
        curCycleStep = 0;
        dhtPhase = DHT_IDLE;
        dhtDue = false;
      }
      if (isCanDoSerialLog == true) {
        SerialUSB.print("new modbus client, total: ");
        SerialUSB.println(modbusTCPServer.clientCount());
      }
    }
  }

  if (modbusTCPServer.clientCount() > 0) {
    // Service every connected client, at most one request each.
    modbusTCPServer.poll();
    delay(delayBetweenOps);

    updateCoil();
    delay(delayBetweenOps);

    updateDiscreteInput();
    delay(delayBetweenOps);

    //this will trigger Humidity/Temperature read only sometimes (non blocking)
    // cycle 0 is skipped: the initial sample was taken in setup(), and a
    // reconnect must not immediately inject a blocking DHT read.
    if (curCycleStep > 0 && curCycleStep % readDhtSensorEach == 0) {
      dhtDue = true;
    }
    if (dhtDue == true && dhtPhase == DHT_IDLE) {
      startDhtRead();
    }
    serviceDhtRead();
    delay(delayBetweenOps);

    if (curCycleStep > 0 && curCycleStep % readEventualNewParamsEach == 0) {
      SetFirmwareParams();
      delay(delayBetweenOps);
    }

    int droppedClients = modbusTCPServer.enforceTimeouts(keepAliveTimeoutMs, noTrafficTimeoutMs);
    if (droppedClients > 0 && isCanDoSerialLog == true) {
      SerialUSB.print("modbus clients dropped: ");
      SerialUSB.println(droppedClients);
    }

    if (modbusTCPServer.clientCount() > 0) {
      curCycleStep++;

      //Dht Limiter Shit
      if (curCycleStep == (UINT_MAX - 1)) {
        curCycleStep = 0;
        if (isCanDoSerialLog == true) {
          SerialUSB.print("Resetting curCycleStep before overflow");
        }
      }
    } else {
      dhtPhase = DHT_IDLE;
      dhtDue = false;
    }
  }

  serviceWebDht();
  serviceWeb();
  serviceDiscovery();

  // Let the HTTP response leave the chip before the OTA reboot.
  if (otaRebootMs != 0 && (millis() - otaRebootMs) > 250) {
    NVIC_SystemReset();
  }

  delay(delayBetweenOps); //small yield for the rest of the loop
}
