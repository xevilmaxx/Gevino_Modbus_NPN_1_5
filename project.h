#pragma once

// UDP broadcast discovery is a boot-time service, not a permanent one:
// it listens for the first GEVINO_DISCOVERY_WINDOW_MS (default 5 min), then
// closes the socket and restores the full Modbus client capacity.
// Set GEVINO_ENABLE_UDP_DISCOVERY to 0 to remove it entirely.
#ifndef GEVINO_ENABLE_UDP_DISCOVERY
#define GEVINO_ENABLE_UDP_DISCOVERY 1
#endif
#ifndef GEVINO_DISCOVERY_WINDOW_MS
#define GEVINO_DISCOVERY_WINDOW_MS 300000UL
#endif

// ---------------------------------------------------------------------------
// Umbrella internal header for the Gevino NPN 1.5 firmware.
// The .ino is only an entry point; real modules are .cpp files in this folder.
// ---------------------------------------------------------------------------

#include <ArduinoRS485.h>   // ArduinoModbus depends on ArduinoRS485
#include <ArduinoModbus.h>
#include <Ethernet.h>
#include "gevino_opto_npn_io.h"
#include "modbus_tcp_multi_server.h"
#include "web_pages.h"
#include "gevino_ota.h"
#include "ota_bootloader/gevino_ota_status.h"
#include <DHT.h>
#include <limits.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#define DHTTYPE DHT22
#define DHTPIN 20

// ---------------------------------------------------------------------------
// Fixed register layout
// ---------------------------------------------------------------------------
// Compile-time build stamp, surfaced on the Maintenance page and /io/state
// so an OTA update can be verified ("is this really the new firmware?").
extern const char firmwareBuildStamp[];

extern const int numDiscreteInputs;   // 12
extern const int numCoils;            // 6
extern const int numInputs;           // 3
extern int inputs[12];
extern int outputs[6];
extern uint8_t outputStates[6];       // last state actually driven on the pins

// ---------------------------------------------------------------------------
// Timing / tuning
// ---------------------------------------------------------------------------
extern const unsigned long keepAliveTimeoutMs;
extern const unsigned long noTrafficTimeoutMs;
extern const unsigned long linkRetryMs;
extern unsigned int maxSameKeepAlives;
extern unsigned int readDhtSensorEach;
extern unsigned int curCycleStep;
extern unsigned long delayBetweenOps;
extern unsigned int readEventualNewParamsEach;
extern bool isCanDoSerialLog;

// ---------------------------------------------------------------------------
// Network / Modbus objects
// ---------------------------------------------------------------------------
extern byte mac[6];
extern IPAddress ip;
extern EthernetServer server;      // 502
extern EthernetServer webServer;   // 80
extern ModbusTCPMultiServer modbusTCPServer;
extern DHT dht;
extern unsigned long linkDownSinceMs;

// ---------------------------------------------------------------------------
// Web server state (single user)
// ---------------------------------------------------------------------------
extern EthernetClient webClient;
extern char webRequestLine[256];
extern unsigned int webRequestLen;
extern unsigned long webRequestMs;
extern bool webRequestActive;
extern unsigned long webLastPollMs;
extern const unsigned long webPollIntervalMs;

extern GevinoWebConfig webConfig;
extern uint32_t webSessionToken;
extern char webCookie[64];
extern char webLine[256];
extern unsigned int webLineLen;
extern bool webFirstLine;
extern bool webIsPost;
extern uint32_t webContentLength;
extern char webBody[192];
extern unsigned int webBodyLen;
enum WebPhase { WEB_HEADERS, WEB_SMALL_BODY, WEB_UPLOAD_BODY };
extern WebPhase webPhase;

// ---------------------------------------------------------------------------
// OTA state
// ---------------------------------------------------------------------------
extern GevinoOtaUpload otaUpload;
extern bool otaMaintenance;
extern unsigned long otaRebootMs;

// ---------------------------------------------------------------------------
// DHT state
// ---------------------------------------------------------------------------
enum DhtPhase { DHT_IDLE, DHT_PENDING };
extern DhtPhase dhtPhase;
extern bool dhtDue;
extern unsigned long dhtRequestMs;
extern int8_t dhtStatus;
extern float lastHumidity;
extern float lastTemperature;
extern unsigned long lastDhtOkMs;
extern bool webDhtMonitor;
extern bool webDhtQuery;
extern unsigned long webDhtQueryMs;
extern unsigned long lastDhtReadMs;
extern unsigned long lastWebActivityMs;
extern const unsigned long webDhtMinIntervalMs;
extern const unsigned long webDhtSessionTimeoutMs;

// ---------------------------------------------------------------------------
// Module entry points
// ---------------------------------------------------------------------------

// network.cpp
void serviceLink();
void OpenEthernet();
void SetUpModbusServer();

// board_io.cpp
void updateCoil();
void syncOutputStatesFromCoils();
void updateDiscreteInput();

// web_http.cpp
void resetWebParsing();
void dropWebRequest();
void sendHttpOkHtml();
void webPrint(const char* s);
void sendFirmwareBuildInfo();
void printIp(Print& p, IPAddress a);
void printMac(Print& p, const byte* m);
void writeDeviceInfo(Print& p);

// discovery.cpp
void initDiscovery();
void serviceDiscovery();
uint8_t discoveryState();        // 0 compiled out, 1 active window, 2 expired
unsigned long discoveryRemainingMs();
uint32_t discoveryRxCount();
uint32_t discoveryTxCount();
uint8_t discoveryLastSendOkValue();
uint8_t discoveryLastBeginOkValue();
const char* discoveryLastRemoteValue();
uint8_t discoveryLastBcastOkValue();
void sendHttpRedirect(const char* location, const char* setCookie);
void sendHttpError(int code, const char* reason);
void sendTextHeader();
int queryInt(const char* query, const char* name);
bool bodyValue(const char* name, char* out, size_t outSize);
bool webAuthenticated();
void setWebSessionCookie(char* buf, size_t size);
void sendWebPage();
void sendDhtPage();
void handleWebDht(char* query);
void sendState();
void sendDhtState();
void handleGetInput(char* query);
void handleToggle(char* query);
void handleDhtMon(char* query);
void handleDhtRead();
void handleWebSet(char* query);
void splitWebRequest(char* path, size_t pathSize, char** query);
void handlePasswordChange();
void dispatchWebRequest();
void handleHeaderLine();
void startOtaUpload(char* query);
void onHeadersComplete();
void serviceOtaUpload();
void finishWebRequest();
void serviceWeb();

// dht_monitor.cpp
void startDhtRead();
bool readDhtValues();
void serviceDhtRead();
void serviceWebDht();

// runtime_params.cpp
void SetFirmwareParams();
