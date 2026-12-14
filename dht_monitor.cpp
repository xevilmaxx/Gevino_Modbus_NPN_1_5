#include "project.h"

// DHT22 state machine and web-driven sensor reads.

void startDhtRead() {
  //never start a sensor conversion while a Modbus request is pending
  if (modbusTCPServer.hasPendingBytes()) {
    return;
  }
  dhtPhase = DHT_PENDING;
  dhtRequestMs = millis();
}

bool readDhtValues() {
  lastDhtReadMs = millis();
  float h = dht.readHumidity();
  float t = dht.readTemperature();

  // Check if any reads failed and exit early (to try again).
  if (isnan(h) || isnan(t)) {
    dhtStatus = 0;
    if(isCanDoSerialLog == true)
    {
      SerialUSB.println(F("Failed to read from DHT sensor!"));
    }
    return false;
  }

  dhtStatus = 1;
  lastHumidity = h;
  lastTemperature = t;
  lastDhtOkMs = millis();

  modbusTCPServer.inputRegisterWrite(0, (int)(h * 100));
  modbusTCPServer.inputRegisterWrite(1, (int)(t * 100));
  //modbusTCPServer.inputRegisterWrite(2, (int)(hic * 100));

  if(isCanDoSerialLog == true)
  {
    SerialUSB.print(F("Humidity: "));
    SerialUSB.print(h);
    SerialUSB.print(F("% "));
    SerialUSB.println((int)(h * 100));

    SerialUSB.print(F("Temperature: "));
    SerialUSB.print(t);
    SerialUSB.print(F("Ãƒâ€šÃ‚Â°C "));
    SerialUSB.println((int)(t * 100));
  }

  return true;
}

void serviceDhtRead() {
  if (dhtPhase != DHT_PENDING) {
    return;
  }

  // DHT22 needs time between requests; it also needs ~250 ms to produce a value.
  if (millis() - dhtRequestMs < 250) {
    return;
  }

  //postpone if a Modbus request arrived while we were waiting
  if (modbusTCPServer.hasPendingBytes()) {
    dhtRequestMs = millis();
    return;
  }

  dhtPhase = DHT_IDLE;
  dhtDue = false;
  readDhtValues();
}

// Web-requested DHT reads are only performed when no Modbus master is
// connected. That keeps a blocking DHT conversion out of Modbus sessions.
void serviceWebDht() {
  // A closed browser tab must not leave the monitor running forever, and a
  // one-shot query must not stay pending indefinitely behind Modbus traffic.
  if (webDhtMonitor && (millis() - lastWebActivityMs) > webDhtSessionTimeoutMs) {
    webDhtMonitor = false;
  }
  if (webDhtQuery && (millis() - webDhtQueryMs) > webDhtSessionTimeoutMs) {
    webDhtQuery = false;
  }

  if (!webDhtMonitor && !webDhtQuery) {
    return;
  }
  if (modbusTCPServer.clientCount() > 0) {
    return;
  }
  if (dhtPhase != DHT_IDLE) {
    return;
  }

  unsigned long now = millis();
  if ((now - lastDhtReadMs) < webDhtMinIntervalMs) {
    return;
  }

  webDhtQuery = false;
  readDhtValues();
}

//this one will check special resgisters
//in order to update some common firmware params
//in that way you can controll some settings directly from
