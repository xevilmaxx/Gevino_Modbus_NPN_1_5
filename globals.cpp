#include "project.h"

// The .sketch_boot image must be emitted by exactly ONE translation unit.
#include "ota_bootloader/gevino_sboot.h"

// All shared state lives here; project.h exposes it via extern declarations.

// Compiled from __DATE__/__TIME__ at build time. Changing any source/header
// forces a rebuild of this translation unit, so the stamp advances with each
// firmware change. A fully cached (unchanged) build reuses the old stamp.
const char firmwareBuildStamp[] = __DATE__ " " __TIME__;

const int numDiscreteInputs = 12;
const int numCoils = 6;
const int numInputs = 3;
int inputs[] = {In1_name, In2_name, In3_name, In4_name, In5_name, In6_name,
                In7_name, In8_name, In9_name, In10_name, In11_name, In12_name};
int outputs[] = {Out1_name, Out2_name, Out3_name, Out4_name, Out5_name, Out6_name};
uint8_t outputStates[numCoils] = {0};

const unsigned long keepAliveTimeoutMs = 15000;
const unsigned long noTrafficTimeoutMs = 30000;
const unsigned long linkRetryMs = 30000;
unsigned int maxSameKeepAlives = 1000;
unsigned int readDhtSensorEach = 10000;
unsigned int curCycleStep = 0;
unsigned long delayBetweenOps = 5;
unsigned int readEventualNewParamsEach = 10000;
bool isCanDoSerialLog = false;

byte mac[] = {0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED};
IPAddress ip(192, 168, 40, 79);
EthernetServer server(502);
EthernetServer webServer(80);
ModbusTCPMultiServer modbusTCPServer;
DHT dht(DHTPIN, DHTTYPE);
unsigned long linkDownSinceMs = 0;

EthernetClient webClient;
char webRequestLine[256];
unsigned int webRequestLen = 0;
unsigned long webRequestMs = 0;
bool webRequestActive = false;
unsigned long webLastPollMs = 0;
const unsigned long webPollIntervalMs = 50;

GevinoWebConfig webConfig;
uint32_t webSessionToken = 0;
char webCookie[64] = {0};
char webLine[256] = {0};
unsigned int webLineLen = 0;
bool webFirstLine = true;
bool webIsPost = false;
uint32_t webContentLength = 0;
char webBody[192] = {0};
unsigned int webBodyLen = 0;
WebPhase webPhase = WEB_HEADERS;

GevinoOtaUpload otaUpload;
bool otaMaintenance = false;
unsigned long otaRebootMs = 0;

DhtPhase dhtPhase = DHT_IDLE;
bool dhtDue = false;
unsigned long dhtRequestMs = 0;
int8_t dhtStatus = -1;
float lastHumidity = NAN;
float lastTemperature = NAN;
unsigned long lastDhtOkMs = 0;
bool webDhtMonitor = false;
bool webDhtQuery = false;
unsigned long webDhtQueryMs = 0;
unsigned long lastDhtReadMs = 0;
unsigned long lastWebActivityMs = 0;
const unsigned long webDhtMinIntervalMs = 2000;
const unsigned long webDhtSessionTimeoutMs = 5000;
