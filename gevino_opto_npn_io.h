#pragma once

// For GEVINO opto NPN v1.5
// Define version Changelog
// A0 <--> A1 for GEVINO Opto NPN v1.5

#define In1_name  A5
#define In2_name  38
#define In3_name  2
#define In4_name  3
#define In5_name  4
#define In6_name  5
#define In7_name  6
#define In8_name  7
#define In9_name  8
#define In10_name 9
#define In11_name 45
#define In12_name 44
#define Rs485_TxEn  A1
#define SD_CS 12
#define ETH_RES 11

#define In1  !digitalRead(In1_name)
#define In2  !digitalRead(In2_name)
#define In3  !digitalRead(In3_name)
#define In4  !digitalRead(In4_name)
#define In5  !digitalRead(In5_name)
#define In6  !digitalRead(In6_name)
#define In7  !digitalRead(In7_name)
#define In8  !digitalRead(In8_name)
#define In9  !digitalRead(In9_name)
#define In10 !digitalRead(In10_name)
#define In11 !digitalRead(In11_name)
#define In12 !digitalRead(In12_name)
#define Out1_name A0
#define Out2_name A2
#define Out3_name A3
#define Out4_name A4
#define Out5_name 42
#define Out6_name 27
#define LedRx_name  25
#define LedTx_name  26
#define Out1 digitalRead(Out1_name)
#define Out2 digitalRead(Out2_name)
#define Out3 digitalRead(Out3_name)
#define Out4 digitalRead(Out4_name)
#define Out5 digitalRead(Out5_name)
#define Out6 digitalRead(Out6_name)
#define setOut1 digitalWrite(Out1_name, HIGH)
#define resOut1 digitalWrite(Out1_name, LOW)
#define setOut2 digitalWrite(Out2_name, HIGH)
#define resOut2 digitalWrite(Out2_name, LOW)
#define setOut3 digitalWrite(Out3_name, HIGH)
#define resOut3 digitalWrite(Out3_name, LOW)
#define setOut4 digitalWrite(Out4_name, HIGH)
#define resOut4 digitalWrite(Out4_name, LOW)
#define setOut5 digitalWrite(Out5_name, HIGH)
#define resOut5 digitalWrite(Out5_name, LOW)
#define setOut6 digitalWrite(Out6_name, HIGH)
#define resOut6 digitalWrite(Out6_name, LOW)
#define setLed  digitalWrite(LED_BUILTIN, HIGH) // Yellow front Led
#define resLed  digitalWrite(LED_BUILTIN, LOW)  // Yellow front Led
#define setLedRx        digitalWrite(LedRx_name, LOW)
#define resLedRx        digitalWrite(LedRx_name, HIGH)
#define setLedTx        digitalWrite(LedTx_name, LOW)
#define resLedTx        digitalWrite(LedTx_name, HIGH)
#define set_Rs485_TxEn  digitalWrite(Rs485_TxEn, HIGH)
#define res_Rs485_TxEn  digitalWrite(Rs485_TxEn, LOW)
#define set_ETH_RES     digitalWrite(Rs485_TxEn, LOW)
#define res_ETH_RES     digitalWrite(Rs485_TxEn, HIGH)

// Implementations live in gevino_opto_npn_io.cpp (one definition per program).
void gevino_io_setup(void);
void testLeds(void);
