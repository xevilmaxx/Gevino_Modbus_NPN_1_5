#include "project.h"

// Ethernet link supervision and server startup.

void serviceLink() {
  if (Ethernet.linkStatus() != LinkOFF) {
    if (linkDownSinceMs != 0) {
      // link came back: re-init Ethernet and forget the old session
      linkDownSinceMs = 0;
      if (modbusTCPServer.clientCount() > 0) {
        modbusTCPServer.dropAll();
        if (isCanDoSerialLog == true) {
          SerialUSB.println("Modbus clients dropped: link was down");
        }
      }
      dhtPhase = DHT_IDLE;
      dhtDue = false;
      dropWebRequest();
      OpenEthernet();
      if (isCanDoSerialLog == true) {
        SerialUSB.println("Ethernet link recovered");
      }
    }
    return;
  }

  if (linkDownSinceMs == 0) {
    linkDownSinceMs = millis();
    if (modbusTCPServer.clientCount() > 0) {
      modbusTCPServer.dropAll();
      if (isCanDoSerialLog == true) {
        SerialUSB.println("Modbus clients dropped: link down");
      }
    }
    dhtPhase = DHT_IDLE;
    dhtDue = false;
    dropWebRequest();
    if (isCanDoSerialLog == true) {
      SerialUSB.println("Ethernet cable is not connected");
    }
  }
  else if (millis() - linkDownSinceMs > linkRetryMs) {
    // keep trying while the cable/switch is unavailable
    linkDownSinceMs = millis();
    dropWebRequest();
    OpenEthernet();
    if (isCanDoSerialLog == true) {
      SerialUSB.println("Retrying Ethernet init (no link)");
    }
  }
}

void OpenEthernet() {

  if (isCanDoSerialLog == true) {
    SerialUSB.println("Enabling Ethernet shield");
  }

  // Use committed network settings from flash when present; otherwise the
  // compiled defaults in globals.cpp. Staged (uncommitted) settings are ignored.
  GevinoNetCfg net = gevinoReadNet(webConfig);
  if (net.magic == GEVINO_NET_MAGIC && net.commit == 1) {
    memcpy(mac, net.mac, 6);
    ip = IPAddress(net.ip[0], net.ip[1], net.ip[2], net.ip[3]);
    IPAddress dns(net.dns[0], net.dns[1], net.dns[2], net.dns[3]);
    IPAddress gw(net.gw[0], net.gw[1], net.gw[2], net.gw[3]);
    IPAddress mask(net.mask[0], net.mask[1], net.mask[2], net.mask[3]);
    Ethernet.begin(mac, ip, dns, gw, mask);
  } else {
    Ethernet.begin(mac, ip);
  }

  // Check for Ethernet hardware present
  if (Ethernet.hardwareStatus() == EthernetNoHardware) {
    SerialUSB.println("Ethernet shield was not found.  Sorry, can't run without hardware. :(");
    while (true) {
      delay(1); // do nothing, no point running without Ethernet hardware
    }
  }
  
  // start listening for clients
  server.begin();
  webServer.begin();

  if (isCanDoSerialLog == true) {
    SerialUSB.print("Ethernet Modbus server address:");
    SerialUSB.println(Ethernet.localIP());
  }

}

void SetUpModbusServer() {
  // start the Modbus TCP server
  if (!modbusTCPServer.begin()) {
    SerialUSB.println("Failed to start Modbus TCP Server!");
    while (1);
  }

  //configure registers
  modbusTCPServer.configureCoils(0, numCoils);
  modbusTCPServer.configureDiscreteInputs(0, numDiscreteInputs);
  modbusTCPServer.configureInputRegisters(0, numInputs);
  //for KeepAlive + configs
  //modbusTCPServer.configureHoldingRegisters(0, 1);
  //1 for keep alice (0)
  //5 for settings (1,2,3,4,5)
  //6 registers in total
  modbusTCPServer.configureHoldingRegisters(0, 6);
}
