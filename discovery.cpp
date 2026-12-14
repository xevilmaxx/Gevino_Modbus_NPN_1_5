#include "project.h"

// ---------------------------------------------------------------------------
// Pure UDP discovery (optional, GEVINO_ENABLE_UDP_DISCOVERY)
// ---------------------------------------------------------------------------
// Listens on UDP/65280 for "GEVINO_DISCOVER_V1" during the first
// GEVINO_DISCOVERY_WINDOW_MS after boot (default 5 min), then closes the
// socket and restores full Modbus client capacity.
//
// The reply is UDP only - unicast to the probe sender, plus a limited
// broadcast (255.255.255.255) which needs no ARP. There is deliberately no
// TCP callback: if TCP to the board works, its IP is already known manually,
// so a TCP reply would prove nothing. This requires scanner and board on the
// same broadcast domain with overlapping subnet masks; broadcasts do not
// cross routers.

#if GEVINO_ENABLE_UDP_DISCOVERY

#include <EthernetUdp.h>

#define GEVINO_DISCOVERY_PORT 65280
#define GEVINO_DISCOVER_MAGIC "GEVINO_DISCOVER_V1"

static EthernetUDP discoveryUdp;
static unsigned long discoveryUntilMs = 0;
static bool discoveryActive = false;
static uint32_t discoveryRx = 0;
static uint32_t discoveryTx = 0;
static uint8_t discoveryLastSendOk = 0;
static uint8_t discoveryLastBeginOk = 0;
static uint8_t discoveryLastBcastOk = 0;
static char discoveryLastRemote[40] = "none";

uint8_t discoveryState() { return discoveryActive ? 1 : 2; }
unsigned long discoveryRemainingMs() {
  if (!discoveryActive || millis() > discoveryUntilMs) return 0;
  return discoveryUntilMs - millis();
}
uint32_t discoveryRxCount() { return discoveryRx; }
uint32_t discoveryTxCount() { return discoveryTx; }
uint8_t discoveryLastSendOkValue() { return discoveryLastSendOk; }
uint8_t discoveryLastBeginOkValue() { return discoveryLastBeginOk; }
uint8_t discoveryLastBcastOkValue() { return discoveryLastBcastOk; }
const char* discoveryLastRemoteValue() { return discoveryLastRemote; }

// Collect the identity payload in one buffer. EthernetUDP::write() keeps its
// own _offset while the W5500 driver also advances SnTX_WR, so many small
// Print::print() calls leave gaps in the UDP frame. One write avoids that.
class DiscoveryBuffer : public Print {
 public:
  DiscoveryBuffer() : len(0) { }
  size_t write(uint8_t c) override {
    if (len < sizeof(buf) - 1) buf[len++] = (char)c;
    return 1;
  }
  char buf[256];
  size_t len;
};

void initDiscovery() {
  discoveryUntilMs = millis() + GEVINO_DISCOVERY_WINDOW_MS;
  discoveryActive = true;
  // While the UDP socket is open, reserve one client slot (4 sockets total).
  modbusTCPServer.setActiveLimit(1);
  discoveryUdp.begin(GEVINO_DISCOVERY_PORT);
}

void serviceDiscovery() {
  if (!discoveryActive) {
    return;
  }
  if (millis() > discoveryUntilMs) {
    discoveryUdp.stop();
    discoveryActive = false;
    modbusTCPServer.setActiveLimit(MODBUS_MAX_CLIENTS);
    return;
  }

  int size = discoveryUdp.parsePacket();
  if (size <= 0) {
    return;
  }

  char request[32];
  int len = discoveryUdp.read(request, sizeof(request) - 1);
  if (len < 0) {
    return;
  }
  request[len] = '\0';

  if (strncmp(request, GEVINO_DISCOVER_MAGIC,
              strlen(GEVINO_DISCOVER_MAGIC)) != 0) {
    return;
  }
  discoveryRx++;

  IPAddress remote = discoveryUdp.remoteIP();
  uint16_t rport = discoveryUdp.remotePort();
  char tmp[40];
  snprintf(tmp, sizeof(tmp), "%u.%u.%u.%u:%u",
           remote[0], remote[1], remote[2], remote[3], rport);
  strncpy(discoveryLastRemote, tmp, sizeof(discoveryLastRemote) - 1);
  discoveryLastRemote[sizeof(discoveryLastRemote) - 1] = '\0';

  DiscoveryBuffer payload;
  writeDeviceInfo(payload);
  payload.buf[payload.len] = '\0';

  // Pure UDP reply, broadcast first: 255.255.255.255 needs no ARP and reaches
  // every listener on this broadcast domain even if masks differ, so the
  // scanner hears us immediately instead of after a unicast timeout.
  IPAddress limited(255, 255, 255, 255);
  if (discoveryUdp.beginPacket(limited, rport)) {
    discoveryUdp.write((const uint8_t*)payload.buf, payload.len);
    discoveryLastBcastOk = discoveryUdp.endPacket() ? 1 : 0;
  }

  // Unicast back to the probe sender - only when the sender is on-link.
  // Off-subnet, the W5500 would ARP/time out for ~1-2 s and the frame would
  // go to our gateway anyway; sendOk=2 records "skipped (off-subnet)".
  IPAddress local = Ethernet.localIP();
  IPAddress mask = Ethernet.subnetMask();
  bool onLink = ((remote[0] & mask[0]) == (local[0] & mask[0])) &&
                ((remote[1] & mask[1]) == (local[1] & mask[1])) &&
                ((remote[2] & mask[2]) == (local[2] & mask[2])) &&
                ((remote[3] & mask[3]) == (local[3] & mask[3]));
  if (!onLink) {
    discoveryLastSendOk = 2;
    return;
  }
  discoveryLastBeginOk = discoveryUdp.beginPacket(remote, rport) ? 1 : 0;
  discoveryUdp.write((const uint8_t*)payload.buf, payload.len);
  discoveryTx++;
  discoveryLastSendOk = discoveryUdp.endPacket() ? 1 : 0;
}

#else

void initDiscovery() { }
void serviceDiscovery() { }
uint8_t discoveryState() { return 0; }
unsigned long discoveryRemainingMs() { return 0; }
uint32_t discoveryRxCount() { return 0; }
uint32_t discoveryTxCount() { return 0; }
uint8_t discoveryLastSendOkValue() { return 0; }
uint8_t discoveryLastBeginOkValue() { return 0; }
uint8_t discoveryLastBcastOkValue() { return 0; }
const char* discoveryLastRemoteValue() { return "disabled"; }

#endif
