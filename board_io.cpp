#include "project.h"

// Physical I/O refresh and output-state cache.

void updateCoil() {
  
  int value;
  
  for (int i = 0; i < numCoils; i++) {
    value = modbusTCPServer.coilRead(i);
    if (value == 1) {
      digitalWrite(outputs[i], HIGH);
      outputStates[i] = 1;
    } else if (value == 0) {
      digitalWrite(outputs[i], LOW);
      outputStates[i] = 0;
    }
    else if (value == -1) {
      if(isCanDoSerialLog == true)
      {
        SerialUSB.println("readCoil error");
      }
    }
  }

}

// Refresh the display cache from the Modbus coil table, i.e. the COMMANDED
// state. The physical pad level is NOT authoritative: on SAMD21 digitalRead()
// reads PORT.IN (actual pad level), which can differ from what digitalWrite()
// set for NPN / active-low / externally loaded outputs. Using the pad value
// here made outputStates[] oscillate between updateCoil() (command) and the
// web poll (pad), so a permanently-ON output flickered OFF on each GUI poll.
// Physical pad state is still exposed as a diagnostic (pN in /io/state).
void syncOutputStatesFromCoils() {
  for (int i = 0; i < numCoils; i++) {
    int v = modbusTCPServer.coilRead(i);
    if (v == 0 || v == 1) {
      outputStates[i] = (uint8_t)v;
    }
  }
}

void updateDiscreteInput() {
  int value;
  for (int i = 0; i < numDiscreteInputs; i++) {
    if (!digitalRead(inputs[i]) == HIGH) {
      value = modbusTCPServer.discreteInputWrite(i, 1);
    }
    else {
      value = modbusTCPServer.discreteInputWrite(i, 0);
    }
    if (value == 0) {
      if(isCanDoSerialLog == true)
      {
        SerialUSB.println("discreteInputWrite error");
      }
    }
  }
}
