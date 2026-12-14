#ifndef MODBUS_TCP_MULTI_SERVER_H
#define MODBUS_TCP_MULTI_SERVER_H

#include <Arduino.h>
#include <Ethernet.h>
#include <ArduinoModbus.h>

extern "C" {
#include "libmodbus/modbus.h"
#include "libmodbus/modbus-tcp.h"
}

// How many Modbus TCP masters can be serviced at once.
// Each slot costs one Ethernet socket and one small libmodbus context.
#ifndef MODBUS_MAX_CLIENTS
#define MODBUS_MAX_CLIENTS 2
#endif

#if MODBUS_MAX_CLIENTS < 1
#error MODBUS_MAX_CLIENTS must be at least 1
#endif

// Cap how many pipelined requests one client gets per loop pass. Modbus is
// the primary task, so this is generous; the cap only prevents one flooding
// master from owning the whole loop forever.
#ifndef MODBUS_MAX_FRAMES_PER_SLOT
#define MODBUS_MAX_FRAMES_PER_SLOT 4
#endif

// Minimum interval between two identical requests (same function, address and
// quantity) from the SAME client. A master polling one register at 1 ms gets
// one answer per interval; extra frames are consumed and discarded so the TCP
// stream stays aligned and the cooperative loop is not flooded.
// Compile-time override: -DMODBUS_MIN_REQUEST_INTERVAL_MS=<ms>
// Runtime override: setMinRequestIntervalMs(), e.g. from a future HR register.
#ifndef MODBUS_MIN_REQUEST_INTERVAL_MS
#define MODBUS_MIN_REQUEST_INTERVAL_MS 100
#endif

// A small multi-client Modbus TCP server.
//
// It reuses ModbusServer's single register mapping, but gives every accepted
// client its own libmodbus context. Requests are assembled from each socket
// into a per-slot buffer, so TCP fragmentation and request pipelining are
// handled without ever blocking the cooperative loop. Complete frames are
// passed to modbus_reply(); writes from any master are visible to all.
class ModbusTCPMultiServer : public ModbusServer {
public:
  ModbusTCPMultiServer()
      : _id(0xff), _minRequestIntervalMs(MODBUS_MIN_REQUEST_INTERVAL_MS),
        _activeLimit(MODBUS_MAX_CLIENTS) {
    for (int i = 0; i < MODBUS_MAX_CLIENTS; i++) {
      _slots[i].ctx = NULL;
      _slots[i].used = false;
      _slots[i].lastTraffic = 0;
      _slots[i].lastKeepAlive = 0;
      _slots[i].rxLen = 0;
      _slots[i].rxMs = 0;
      _slots[i].lastServedMs = 0;
      _slots[i].lastFunction = 0;
      _slots[i].lastAddress = 0xFFFF;
      _slots[i].lastQuantity = 0;
      _slots[i].skipped = 0;
    }
  }

  ~ModbusTCPMultiServer() {
    for (int i = 0; i < MODBUS_MAX_CLIENTS; i++) {
      if (_slots[i].used) {
        _drop(i);
      }
      if (_slots[i].ctx != NULL) {
        modbus_free(_slots[i].ctx);
        _slots[i].ctx = NULL;
      }
    }
  }

  // Allocates one libmodbus context per slot. Call once in setup().
  int begin(int id = 0xff) {
    _id = id;
    for (int i = 0; i < MODBUS_MAX_CLIENTS; i++) {
      if (_slots[i].ctx == NULL) {
        _slots[i].ctx = modbus_new_tcp(NULL, IPAddress(0, 0, 0, 0), 0);
        if (_slots[i].ctx == NULL) {
          return 0;
        }
        modbus_set_slave(_slots[i].ctx, _id);
      }
    }
    return 1;
  }

  // Takes a client returned by EthernetServer::accept(), not available().
  // accept() marks the socket as handed over; available() would keep
  // returning the same connected socket whenever it has pending bytes.
  // When all slots are busy, the least-recently-active session is replaced.
  bool accept(EthernetClient& client) {
    if (_alreadyAccepted(client)) {
      return false;
    }
    if (clientCount() >= _activeLimit) {
      return false;
    }

    int slot = _findSlot();
    if (slot < 0) {
      return false;
    }

    if (_slots[slot].used) {
      _drop(slot);
    }

    _clients[slot] = client;
    // EthernetClient::stop() otherwise waits up to 1 s for a graceful FIN.
    _clients[slot].setConnectionTimeout(10);
    if (modbus_tcp_accept(_slots[slot].ctx, &_clients[slot]) != 0) {
      _clients[slot].stop();
      return false;
    }

    _slots[slot].used = true;
    _slots[slot].lastTraffic = millis();
    _slots[slot].lastKeepAlive = millis();
    _slots[slot].rxLen = 0;
    _slots[slot].rxMs = 0;
    _slots[slot].lastServedMs = 0;
    _slots[slot].lastFunction = 0;
    _slots[slot].lastAddress = 0xFFFF;
    _slots[slot].lastQuantity = 0;
    _slots[slot].skipped = 0;
    return true;
  }

  // Services complete requests from every connected client. Never blocks:
  // partial frames stay in the per-slot buffer until the rest arrives.
  int poll() {
    int served = 0;
    unsigned long now = millis();

    for (int i = 0; i < MODBUS_MAX_CLIENTS; i++) {
      if (!_slots[i].used) {
        continue;
      }
      if (!_clients[i].connected()) {
        _drop(i);
        continue;
      }

      // Drain the socket into our own buffer. Answering ASAP is fine;
      // stalling the loop for a partial frame is not.
      int pending = _clients[i].available();
      while (pending > 0 && _slots[i].rxLen < MODBUS_TCP_MAX_ADU_LENGTH) {
        int room = MODBUS_TCP_MAX_ADU_LENGTH - _slots[i].rxLen;
        int want = pending < room ? pending : room;
        int got = _clients[i].read(_slots[i].rx + _slots[i].rxLen, want);
        if (got <= 0) {
          break;
        }
        if (_slots[i].rxLen == 0) {
          _slots[i].rxMs = now;
        }
        _slots[i].rxLen += got;
        pending = _clients[i].available();
      }

      int frames = 0;
      while (_slots[i].rxLen >= 6 && frames < MODBUS_MAX_FRAMES_PER_SLOT) {
        // MBAP length counts the unit id + PDU; ADU = 6 + length.
        int aduLen = 6 + (((uint16_t)_slots[i].rx[4] << 8) | _slots[i].rx[5]);
        if (aduLen < 8 || aduLen > MODBUS_TCP_MAX_ADU_LENGTH) {
          // Bad length: resync instead of poisoning the stream.
          _slots[i].rxLen = 0;
          _slots[i].rxMs = 0;
          break;
        }
        if (_slots[i].rxLen < aduLen) {
          break; // fragmented frame, try again next pass
        }

        uint8_t request[MODBUS_TCP_MAX_ADU_LENGTH];
        memcpy(request, _slots[i].rx, aduLen);
        int rest = _slots[i].rxLen - aduLen;
        if (rest > 0) {
          memmove(_slots[i].rx, _slots[i].rx + aduLen, rest);
        }
        _slots[i].rxLen = rest;
        _slots[i].rxMs = rest > 0 ? now : 0;

        // Rate limit applies to the SAME function/address/quantity from the
        // SAME client. Different registers can still be polled immediately,
        // so a normal 4-request poll burst is unaffected.
        uint8_t fc = request[7];
        uint16_t addr = ((uint16_t)request[8] << 8) | request[9];
        uint16_t qty = ((uint16_t)request[10] << 8) | request[11];

        _slots[i].lastTraffic = now;
        bool sameRequest = (_slots[i].lastFunction == fc &&
                            _slots[i].lastAddress == addr &&
                            _slots[i].lastQuantity == qty);
        bool tooSoon = sameRequest &&
                       ((now - _slots[i].lastServedMs) < _minRequestIntervalMs);

        if (tooSoon) {
          // Consume and drop the frame (no response), keeping the stream
          // aligned and the loop free. A flooding master sees one answer per
          // interval; a request/response client cannot flood in the first place.
          _slots[i].skipped++;
        } else {
          _slots[i].lastServedMs = now;
          _slots[i].lastFunction = fc;
          _slots[i].lastAddress = addr;
          _slots[i].lastQuantity = qty;
          _noteRequest(i, request, aduLen);
          modbus_reply(_slots[i].ctx, request, aduLen, &_mbMapping);
          served++;
        }
        frames++;
      }

      // A frame that never completes must not occupy the buffer forever.
      if (_slots[i].rxLen > 0 && _slots[i].rxMs != 0 &&
          (now - _slots[i].rxMs) > 250) {
        _slots[i].rxLen = 0;
        _slots[i].rxMs = 0;
      }
    }

    return served;
  }

  int clientCount() const {
    int count = 0;
    for (int i = 0; i < MODBUS_MAX_CLIENTS; i++) {
      if (_slots[i].used) {
        count++;
      }
    }
    return count;
  }

  // True when any Modbus client still has unread bytes or a partial frame.
  // The web UI uses this to yield before doing HTTP work.
  bool hasPendingBytes() {
    for (int i = 0; i < MODBUS_MAX_CLIENTS; i++) {
      if (_slots[i].used &&
          (_slots[i].rxLen > 0 || _clients[i].available() > 0)) {
        return true;
      }
    }
    return false;
  }

  // Drops clients that stopped writing HR0 or stopped sending requests.
  int enforceTimeouts(unsigned long keepAliveTimeoutMs, unsigned long trafficTimeoutMs) {
    int dropped = 0;
    unsigned long now = millis();

    for (int i = 0; i < MODBUS_MAX_CLIENTS; i++) {
      if (!_slots[i].used) {
        continue;
      }
      if ((now - _slots[i].lastKeepAlive) > keepAliveTimeoutMs ||
          (now - _slots[i].lastTraffic) > trafficTimeoutMs) {
        _drop(i);
        dropped++;
      }
    }

    return dropped;
  }

  void dropAll() {
    for (int i = 0; i < MODBUS_MAX_CLIENTS; i++) {
      if (_slots[i].used) {
        _drop(i);
      }
    }
  }

  bool isSlotUsed(int slot) const {
    return slot >= 0 && slot < MODBUS_MAX_CLIENTS && _slots[slot].used;
  }

  // Rate-limit control. Keep this setter so the floor can later be driven by
  // a firmware/holding-register parameter without redesigning the server.
  unsigned long minRequestIntervalMs() const { return _minRequestIntervalMs; }
  void setMinRequestIntervalMs(unsigned long ms) { _minRequestIntervalMs = ms; }

  // Runtime cap on simultaneously connected clients. Used by discovery: while
  // the UDP socket is open, only one Modbus client fits in the 4-socket chip.
  uint8_t activeLimit() const { return _activeLimit; }
  void setActiveLimit(uint8_t n) {
    if (n < 1) n = 1;
    if (n > MODBUS_MAX_CLIENTS) n = MODBUS_MAX_CLIENTS;
    _activeLimit = n;
  }

  uint32_t skippedRequests(int slot) const {
    if (slot < 0 || slot >= MODBUS_MAX_CLIENTS) {
      return 0;
    }
    return _slots[slot].skipped;
  }

  unsigned long lastTrafficMs(int slot) const {
    if (slot < 0 || slot >= MODBUS_MAX_CLIENTS) {
      return 0;
    }
    return _slots[slot].lastTraffic;
  }

private:
  struct Slot {
    modbus_t* ctx;
    bool used;
    unsigned long lastTraffic;
    unsigned long lastKeepAlive;
    uint8_t rx[MODBUS_TCP_MAX_ADU_LENGTH];
    int rxLen;
    unsigned long rxMs;
    unsigned long lastServedMs;
    uint8_t lastFunction;
    uint16_t lastAddress;
    uint16_t lastQuantity;
    uint32_t skipped;
  };

  EthernetClient _clients[MODBUS_MAX_CLIENTS];
  Slot _slots[MODBUS_MAX_CLIENTS];
  int _id;
  unsigned long _minRequestIntervalMs;
  uint8_t _activeLimit;

  bool _alreadyAccepted(EthernetClient& client) {
    for (int i = 0; i < MODBUS_MAX_CLIENTS; i++) {
      if (_slots[i].used && (_clients[i] == client)) {
        return true;
      }
    }
    return false;
  }

  int _findSlot() {
    for (int i = 0; i < MODBUS_MAX_CLIENTS; i++) {
      if (!_slots[i].used) {
        return i;
      }
    }

    // Full: replace the least-recently-active session.
    int oldest = 0;
    for (int i = 1; i < MODBUS_MAX_CLIENTS; i++) {
      if (_slots[i].lastTraffic < _slots[oldest].lastTraffic) {
        oldest = i;
      }
    }
    return oldest;
  }

  void _drop(int slot) {
    if (_slots[slot].used) {
      if (_slots[slot].ctx != NULL) {
        // modbus_close() also stops the Ethernet client.
        modbus_close(_slots[slot].ctx);
      }
      _slots[slot].used = false;
    }
    _slots[slot].rxLen = 0;
    _slots[slot].rxMs = 0;
    _slots[slot].lastServedMs = 0;
    _slots[slot].lastFunction = 0;
    _slots[slot].lastAddress = 0xFFFF;
    _slots[slot].lastQuantity = 0;
    _clients[slot].stop();
  }

  // Attribute a write to HR0 to the client that sent it, so each master has
  // its own keep-alive timer even though the register table is shared.
  void _noteRequest(int slot, const uint8_t* request, int length) {
    unsigned long now = millis();
    _slots[slot].lastTraffic = now;

    if (length < 12) {
      return;
    }

    uint8_t function = request[7];
    uint16_t address = ((uint16_t)request[8] << 8) | request[9];
    uint16_t quantity = ((uint16_t)request[10] << 8) | request[11];

    if (function == 6 && address == 0) {
      _slots[slot].lastKeepAlive = now;
    } else if (function == 16 && address == 0 && quantity >= 1) {
      _slots[slot].lastKeepAlive = now;
    } else if (function == 22 && address == 0) {
      _slots[slot].lastKeepAlive = now;
    } else if (function == 23 && length >= 16) {
      uint16_t writeAddress = ((uint16_t)request[12] << 8) | request[13];
      uint16_t writeQuantity = ((uint16_t)request[14] << 8) | request[15];
      if (writeAddress == 0 && writeQuantity >= 1) {
        _slots[slot].lastKeepAlive = now;
      }
    }
  }
};

#endif
