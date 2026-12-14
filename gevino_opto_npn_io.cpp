#include "project.h"

// Board-specific I/O setup and bench test (gevino_opto_npn_io.h holds the macros).

void gevino_io_setup( void ){
	
// Define Output
  pinMode(Out1_name, OUTPUT);       // Set Out1_name digital pin as Output
  pinMode(Out2_name, OUTPUT);
  pinMode(Out3_name, OUTPUT);
  pinMode(Out4_name, OUTPUT);
  pinMode(Out5_name, OUTPUT);
  pinMode(Out6_name, OUTPUT);
  pinMode(LED_BUILTIN, OUTPUT); // Yellow front Led
  pinMode(ETH_RES, OUTPUT);

// Define Input Pullup
  pinMode(In1_name, INPUT_PULLUP); // In01
  pinMode(In2_name, INPUT_PULLUP); // In02
  pinMode(In3_name, INPUT_PULLUP); // In03
  pinMode(In4_name, INPUT_PULLUP); // In04
  pinMode(In5_name, INPUT_PULLUP); // In05
  pinMode(In6_name, INPUT_PULLUP); // In06
  pinMode(In7_name, INPUT_PULLUP); // In07
  pinMode(In8_name, INPUT_PULLUP); // In08
  pinMode(In9_name, INPUT_PULLUP); // In09
  pinMode(In10_name, INPUT_PULLUP);// In10
  pinMode(In11_name, INPUT_PULLUP);// In11
  pinMode(In12_name, INPUT_PULLUP);// In12
  pinMode(Rs485_TxEn, OUTPUT);
  res_Rs485_TxEn;

  resOut1;
  resOut2;
  resOut3;
  resOut4;
  resOut5;
  resOut6;
  
  digitalWrite(ETH_RES, LOW);
  delay(300);    
  digitalWrite(ETH_RES, HIGH);
  delay(300);  
}

void testLeds( void ){       // Accende la maggior parte dei led per le foto
// Define Output
  pinMode(Out1_name, OUTPUT);       // Set Out1_name digital pin as Output
  pinMode(Out2_name, OUTPUT);
  pinMode(Out3_name, OUTPUT);
  pinMode(Out4_name, OUTPUT);
  pinMode(Out5_name, OUTPUT);
  pinMode(LED_BUILTIN, OUTPUT); // Yellow front Led
  pinMode(Out6_name, OUTPUT);

// RS485
  pinMode(Rs485_TxEn, OUTPUT);       // Set Tx Enable
  pinMode(1, OUTPUT);        // Set Tx
  digitalWrite(Rs485_TxEn, HIGH);
  digitalWrite(1, LOW);

// RS485 Tx
  delay(200);
  digitalWrite(1, HIGH);  
  delay(200);
  digitalWrite(1, LOW);

// RS485 TxEn
  digitalWrite(Rs485_TxEn, LOW);  
  delay(200);
  digitalWrite(Rs485_TxEn, HIGH);

  pinMode(26, OUTPUT); // Tx Led
  digitalWrite(26, LOW);
  delay(200);
  digitalWrite(26, HIGH);
 
  pinMode(25, OUTPUT); // Rx Led
  digitalWrite(25, LOW);
  delay(200);
  digitalWrite(25, HIGH);

  pinMode(LED_BUILTIN, OUTPUT); // Led
  digitalWrite(LED_BUILTIN, HIGH);
  delay(200);
  digitalWrite(LED_BUILTIN, LOW);
  
  pinMode(In1_name, OUTPUT); // In01
  digitalWrite(In1_name, LOW);
  delay(200);
  digitalWrite(In1_name, HIGH);

  pinMode(In2_name, OUTPUT); // In02
  digitalWrite(In2_name, LOW);
  delay(200);
  digitalWrite(In2_name, HIGH);

  pinMode(In3_name, OUTPUT);  // In03
  digitalWrite(In3_name, LOW);
  delay(200);
  digitalWrite(In3_name, HIGH);

  pinMode(In4_name, OUTPUT);  // In04
  digitalWrite(In4_name, LOW);
  delay(200);
  digitalWrite(In4_name, HIGH);

  pinMode(In5_name, OUTPUT);  // In05
  digitalWrite(In5_name, LOW);
  delay(200);
  digitalWrite(In5_name, HIGH);

  pinMode(In6_name, OUTPUT);  // In06
  digitalWrite(In6_name, LOW);
  delay(200);
  digitalWrite(In6_name, HIGH);

  pinMode(In7_name, OUTPUT);  // In07
  digitalWrite(In7_name, LOW);
  delay(200);
  digitalWrite(In7_name, HIGH);

  pinMode(In8_name, OUTPUT);  // In08
  digitalWrite(In8_name, LOW);
  delay(200);
  digitalWrite(In8_name, HIGH);

  pinMode(In9_name, OUTPUT);  // In09
  digitalWrite(In9_name, LOW);
  delay(200);
  digitalWrite(In9_name, HIGH);

  pinMode(In10_name, OUTPUT);  // In10
  digitalWrite(In10_name, LOW);
  delay(200);
  digitalWrite(In10_name, HIGH);

  pinMode(In11_name, OUTPUT);  // In11
  digitalWrite(In11_name, LOW);
  delay(200);
  digitalWrite(In11_name, HIGH);

  pinMode(In12_name, OUTPUT);  // In12
  digitalWrite(In12_name, LOW);
  delay(200);
  digitalWrite(In12_name, HIGH);

  pinMode(Out1_name, OUTPUT);       // Set Out1_name digital pin as Output
  setOut1;
  delay(200);
  resOut1;
  
  pinMode(Out2_name, OUTPUT);
  setOut2;
  delay(200);
  resOut2;
  
  pinMode(Out3_name, OUTPUT);
  setOut3;
  delay(200);
  resOut3;
  
  pinMode(Out4, OUTPUT);
  setOut4;
  delay(200);
  resOut4;
   
  pinMode(Out5_name, OUTPUT);
  setOut5;
  delay(200);
  resOut5;
  
  pinMode(Out6_name, OUTPUT);
  setOut6;
  delay(200);
  resOut6;

  delay(200);
// All On
  digitalWrite(1, HIGH);
//  pinMode(26, OUTPUT); // Tx Led
  digitalWrite(26, LOW);
//  pinMode(25, OUTPUT); // Rx Led
  digitalWrite(25, LOW);
  digitalWrite(LED_BUILTIN, HIGH);
  digitalWrite(In1_name, LOW);
  digitalWrite(In2_name, LOW);
  digitalWrite(In3_name, LOW);
  digitalWrite(In4_name, LOW);
  digitalWrite(In5_name, LOW);
  digitalWrite(In6_name, LOW);
  digitalWrite(In7_name, LOW);
  digitalWrite(In8_name, LOW);
  digitalWrite(In9_name, LOW);
  digitalWrite(In10_name, LOW);
  digitalWrite(In11_name, LOW);
  digitalWrite(In12_name, LOW);
  setOut1;
  setOut2;
  setOut3;
  setOut4;
  setOut5; 
  setOut6;

  delay(1000);
// All off
  digitalWrite(1, LOW);
  digitalWrite(26, HIGH);  // Tx
  digitalWrite(25, HIGH);  // Rx
  digitalWrite(LED_BUILTIN, LOW);  // Led
  digitalWrite(In1_name, HIGH);
  digitalWrite(In2_name, HIGH);
  digitalWrite(In3_name, HIGH);
  digitalWrite(In4_name, HIGH);
  digitalWrite(In5_name, HIGH);
  digitalWrite(In6_name, HIGH);
  digitalWrite(In7_name, HIGH);
  digitalWrite(In8_name, HIGH);
  digitalWrite(In9_name, HIGH);
  digitalWrite(In10_name, HIGH);
  digitalWrite(In11_name, HIGH);
  digitalWrite(In12_name, HIGH);
  resOut1;
  resOut2;
  resOut3;
  resOut4;
  resOut5;
  resOut6;
  
}
