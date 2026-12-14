# Gevino Modbus NPN 1.5

![Platform](https://img.shields.io/badge/platform-Arduino-00979D?logo=arduino&logoColor=white)
![Language](https://img.shields.io/badge/language-C%2B%2B-00599C?logo=cplusplus&logoColor=white)
![Protocol](https://img.shields.io/badge/protocol-Modbus%20TCP-orange)
![Transport](https://img.shields.io/badge/transport-Ethernet-2E7D32)
![I/O](https://img.shields.io/badge/I%2FO-12%20DI%20%2F%206%20DO-blue)
![Sensor](https://img.shields.io/badge/sensor-DHT22-8E24AA)

> **Firmware for the GEVINO Opto NPN v1.5 Ethernet I/O board.**
>
> `GevinoModbus_NPN_1.5.ino` turns the board into a Modbus TCP server: 12 opto inputs are published as discrete inputs, 6 outputs are driven from coils, a DHT22 is exposed as input registers, and six holding registers form a small control plane for keep-alive and runtime tuning.

---

## At a glance

| Aspect | Value |
| --- | --- |
| **Firmware artifact** | `GevinoModbus_NPN_1.5.ino` (thin entry point; logic in `*.cpp` modules) |
| **Hardware target** | GEVINO Opto NPN v1.5, SAMD21G18A + W5100/W5500 |
| **Pin map** | `gevino_opto_npn_io.h` |
| **Modbus role** | TCP server, port **502** |
| **Network defaults** | Static IP **192.168.40.79**, MAC **DE:AD:BE:EF:FE:ED** |
| **Modbus data model** | 6 coils, 12 discrete inputs, 3 input registers, 6 holding registers |
| **Field I/O** | 12 active-low opto inputs, 6 digital outputs |
| **Sensor** | DHT22 on pin **20** |
| **Client model** | Up to **2** Modbus TCP clients by default (socket permitting), sharing one register map; a third replaces the least-recently-active session |
| **Keep-alive** | Per client: write holding register `0`; **15 s** timeout |
| **Traffic guard** | Per client: dropped after **30 s** without a Modbus request |
| **Runtime tuning** | Holding registers `1..5`, shared by all clients |
| **Modbus flood guard** | Minimum **100 ms** between identical requests (same FC + address + quantity) from the same client; `MODBUS_MIN_REQUEST_INTERVAL_MS`, runtime-settable |
| **Web UI** | HTTP on port **80**, single user, static-password login (default `pwd`), changeable password; no polling by default |
| **OTA** | HTTP `POST /update` staging in internal flash + `.sketch_boot` second-stage bootloader; no SD card required |
| **Update verification** | Compile-time `__DATE__ __TIME__` stamp shown on the I/O and Maintenance pages, plus `build=` in `/io/state` |
| **Vendored libraries** | ArduinoModbus `1.0.9`, ArduinoRS485 `1.1.0`, DHT sensor library `1.4.6`, Adafruit Unified Sensor `1.1.14` |
| **Not vendored** | `Ethernet.h` / Ethernet library for the target board |

---

## Table of contents

- [Overview](#overview)
- [Capabilities](#capabilities)
- [Hardware profile](#hardware-profile)
  - [Opto inputs](#opto-inputs)
  - [Digital outputs](#digital-outputs)
  - [Auxiliary pins](#auxiliary-pins)
- [Architecture](#architecture)
  - [Runtime model](#runtime-model)
  - [Design decisions](#design-decisions)
- [Boot sequence](#boot-sequence)
- [Main loop](#main-loop)
- [Modbus interface](#modbus-interface)
  - [Address model](#address-model)
  - [Register map](#register-map)
  - [Data encoding](#data-encoding)
  - [Function codes](#function-codes)
  - [Holding-register control plane](#holding-register-control-plane)
- [Web interface](#web-interface)
- [Web authentication](#web-authentication)
- [LAN discovery](#lan-discovery)
- [Firmware OTA](#firmware-ota)
  - [Flash layout](#flash-layout)
  - [OTA container format](#ota-container-format)
  - [Second-stage bootloader](#second-stage-bootloader)
  - [Update workflow](#update-workflow)
  - [Remote network configuration](#remote-network-configuration)
  - [Step-by-step: prepare a binary and upload through the web UI](#step-by-step-prepare-a-binary-and-upload-through-the-web-ui)
  - [`Build-GevinoOta.ps1` parameters](#build-gevinootaps1-parameters)
  - [Recovery and limits](#recovery-and-limits)
- [Session lifecycle](#session-lifecycle)
  - [Keep-alive contract](#keep-alive-contract)
  - [Drop conditions](#drop-conditions)
  - [What is reset per session](#what-is-reset-per-session)
  - [Multiple Modbus clients](#multiple-modbus-clients)
- [DHT22 pipeline](#dht22-pipeline)
- [Timing model](#timing-model)
- [Source layout](#source-layout)
- [Libraries and toolchain](#libraries-and-toolchain)
- [Build, flash and bring-up](#build-flash-and-bring-up)
  - [Prerequisites](#prerequisites)
  - [Compile and upload](#compile-and-upload)
  - [First boot](#first-boot)
  - [Client checklist](#client-checklist)
  - [Decoding values](#decoding-values)
- [Recovery: dead native USB (Code 43)](#recovery-dead-native-usb-code-43)
- [Troubleshooting](#troubleshooting)
- [Security and deployment](#security-and-deployment)
- [Known quirks and limitations](#known-quirks-and-limitations)
- [Extending the firmware](#extending-the-firmware)
- [References](#references)
- [Document scope](#document-scope)

---

## Overview

This is a single-file Arduino firmware for a Gevino Opto NPN v1.5 board. It implements a **Modbus TCP server** on top of an Ethernet shield and maps the board's field I/O into the Modbus data model:

- **Discrete inputs `0..11`** mirror the 12 opto inputs.
- **Coils `0..5`** drive the 6 digital outputs.
- **Input registers `0..1`** carry DHT22 humidity and temperature, scaled by 100.
- **Input register `2`** is reserved; it is allocated but never written.
- **Holding register `0`** is the application-level keep-alive.
- **Holding registers `1..5`** tune loop delay, DHT cadence, parameter-refresh cadence, a deprecated keep-alive count and serial logging.
- **A minimal web UI on port `80`** shows input/output states, has a DHT page and lets you switch coils. It is not a second Modbus client; it reads and writes the same register table.

The firmware is deliberately defensive about the network sessions: it accepts clients on every loop, services up to `MODBUS_MAX_CLIENTS` masters (default two) sharing one register map, enforces per-client wall-clock keep-alives, watches for completely silent connections, and re-initializes Ethernet after link loss. A 100 ms per-register request floor protects against flooding masters. The web UI yields whenever Modbus traffic is pending and is protected by a minimal static password. It is not a hardened PLC runtime: no TLS, no signed firmware, no watchdog and no output safe-state on disconnect.

> [!IMPORTANT]
> Field-I/O refresh happens **while a Modbus client is connected**, and **on demand** when the web UI serves a page or writes an output. With neither path active, the sketch still supervises the Ethernet link, but it does not update coils, sample inputs or read the DHT. Outputs retain their last state.

---

## Capabilities

| Capability | Status | Implementation notes |
| --- | --- | --- |
| Modbus TCP server | ✅ | `ModbusTCPServer` on `EthernetServer(502)` |
| Multiple simultaneous clients | ✅ | `ModbusTCPMultiServer`, 2 slots by default, shared register map |
| 12 digital inputs | ✅ | `INPUT_PULLUP`, active-low, mapped to discrete inputs |
| 6 digital outputs | ✅ | Coil value `1` drives the pin `HIGH` |
| DHT22 humidity / temperature | ✅ | Unconditional; `/dht` page shows presence and last values; reads fail gracefully if absent |
| Per-client keep-alive | ✅ | HR0 writes are attributed to the sending client; 15 s wall-clock timeout |
| Half-open connection detection | ✅ | Per-client keep-alive plus 30 s no-traffic timeout |
| Ethernet link supervision | ✅ | Drops all sessions on link loss; retries init every 30 s |
| Runtime parameter tuning | ✅ | Holding registers `1..5`, shared and applied lazily |
| Modbus flood guard | ✅ | 100 ms minimum between identical requests from the same client; excess frames consumed and skipped, not queued |
| Serial logging without USB host | ⚠️ | Opt-in via HR5; can block if no USB host is attached |
| Built-in web UI | ✅ | HTTP on port `80`: monitor inputs, switch outputs, DHT page; no polling by default, opt-in JS polling (default 1 s, 100 ms floor); single web user; yields to Modbus |
| Web login / password change | ✅ | Single static password (default `pwd`), FNV-1a hash persisted in the last flash row; cookie session in RAM |
| LAN discovery | ✅ | Pure UDP broadcast (`tools/Find-Gevino.ps1`) during first 5 min after boot; no TCP discovery by design |
| Remote network config | ✅ | `GET/POST /api/network` with stage → commit, validation, flash persistence and reboot |
| OTA update | ✅ | `POST /update` stages a `GEV1` container in internal flash; `.sketch_boot` bootloader validates CRC32 and swaps on reset |
| Firmware build stamp | ✅ | `__DATE__ __TIME__` at compile time, displayed in the UI and in `/io/state` as `build=` |
| Password / config persistence | ✅ | Password hash survives reboot and OTA; Modbus register state is still RAM-only |
| DHCP / mDNS | ❌ | Static IP only; no discovery |
| TLS / Modbus ACL | ❌ | HTTP and Modbus are plaintext; only the web UI has the minimal login barrier |
| Watchdog / output safe state | ❌ | External supervision and fail-safe wiring are required |
| RS-485 / Modbus RTU transport | ❌ | ArduinoRS485 is a build dependency only; TX enable is held low |
| SD card | ❌ | `SD_CS` is defined but unused; OTA uses internal flash instead |

---

## Hardware profile

The board-specific definitions live in [`gevino_opto_npn_io.h`](gevino_opto_npn_io.h). The header is explicitly labelled **“For GEVINO opto NPN v1.5”** and notes that A0/A1 changed for this revision.

### Opto inputs

All inputs are configured as `INPUT_PULLUP` and read through an inversion macro (`InN = !digitalRead(InN_name)`), so an asserted input (pin pulled low) appears as logical `1`.

| Modbus DI | Header macro | Arduino pin | Pin mode | Logical meaning |
| ---: | --- | ---: | --- | --- |
| 0 | `In1` | A5 | `INPUT_PULLUP` | `1` = input active |
| 1 | `In2` | 38 | `INPUT_PULLUP` | `1` = input active |
| 2 | `In3` | 2 | `INPUT_PULLUP` | `1` = input active |
| 3 | `In4` | 3 | `INPUT_PULLUP` | `1` = input active |
| 4 | `In5` | 4 | `INPUT_PULLUP` | `1` = input active |
| 5 | `In6` | 5 | `INPUT_PULLUP` | `1` = input active |
| 6 | `In7` | 6 | `INPUT_PULLUP` | `1` = input active |
| 7 | `In8` | 7 | `INPUT_PULLUP` | `1` = input active |
| 8 | `In9` | 8 | `INPUT_PULLUP` | `1` = input active |
| 9 | `In10` | 9 | `INPUT_PULLUP` | `1` = input active |
| 10 | `In11` | 45 | `INPUT_PULLUP` | `1` = input active |
| 11 | `In12` | 44 | `INPUT_PULLUP` | `1` = input active |

### Digital outputs

Outputs are configured as `OUTPUT` and initialized `LOW` by `gevino_io_setup()`.

| Modbus coil | Header macro | Arduino pin | Pin mode | Logic |
| ---: | --- | ---: | --- | --- |
| 0 | `Out1` | A0 | `OUTPUT` | Coil `1` → `HIGH` |
| 1 | `Out2` | A2 | `OUTPUT` | Coil `1` → `HIGH` |
| 2 | `Out3` | A3 | `OUTPUT` | Coil `1` → `HIGH` |
| 3 | `Out4` | A4 | `OUTPUT` | Coil `1` → `HIGH` |
| 4 | `Out5` | 42 | `OUTPUT` | Coil `1` → `HIGH` |
| 5 | `Out6` | 27 | `OUTPUT` | Coil `1` → `HIGH` |

> The firmware's logical ON is pin `HIGH`, matching the header's `setOutN` macros. If the output stage is electrically active-low, the web/Modbus state will look inverted relative to the relay or LED; invert in hardware or add a polarity flag.

### Auxiliary pins

| Signal | Pin | Direction | Used by the sketch |
| --- | ---: | --- | --- |
| DHT22 data | 20 | Bidirectional | `dht.begin()`, `readHumidity()`, `readTemperature()` |
| RS-485 TX enable | A1 | Output | Driven `LOW`; no RS-485 transport is implemented |
| SD card chip select | 12 | — | Defined only; SD support is absent |
| Ethernet reset | 11 | Output | Pulsed `LOW` 300 ms, then `HIGH` 300 ms in setup |
| RX LED | 25 | Output in bench test only | Not driven during normal operation |
| TX LED | 26 | Output in bench test only | Not driven during normal operation |
| Front yellow LED | `LED_BUILTIN` | Output | Configured in setup; only exercised by `testLeds()` |

> [!NOTE]
> In the header, `InN` and `OutN` are **value macros** (`!digitalRead(...)` and `digitalRead(...)`), not pin numbers. Use the `InN_name` / `OutN_name` aliases when calling `pinMode()` or `digitalWrite()`.

> [!NOTE]
> The header also defines `testLeds()`, a long blocking bench routine that drives every input/output and LED for inspection. It is **not called** by the sketch. It reconfigures input pins as outputs and uses pin `1` (serial TX) as an RS-485 driver, so re-run setup or reboot after using it. It also contains a latent typo: `pinMode(Out4, OUTPUT)` passes the read macro `Out4` instead of `Out4_name`.

---

## Architecture

```mermaid
flowchart LR
    subgraph HW["Gevino Opto NPN v1.5"]
        DI["12 opto inputs<br/>active-low"]
        DO["6 digital outputs"]
        DHT["DHT22<br/>pin 20"]
    end

    subgraph FW["GevinoModbus_NPN_1.5"]
        LOOP["loop()<br/>cooperative scheduler"]
        MB["ModbusTCPServer<br/>6 CO · 12 DI · 3 IR · 6 HR"]
        LINK["serviceLink()<br/>Ethernet supervision"]
        SESS["multi-client<br/>Modbus sessions"]
        DHT_SM["DHT state machine<br/>IDLE → PENDING"]
        WEB["webServer :80<br/>minimal HTTP UI"]
    end

    CLIENT["Modbus TCP client"]
    BROWSER["Browser"]

    DI --> LOOP
    LOOP --> MB
    MB --> DO
    LOOP --> DHT_SM
    DHT --> DHT_SM
    DHT_SM --> MB
    CLIENT -->|request| SESS
    SESS -->|response| CLIENT
    SESS --- MB
    BROWSER -->|HTTP| WEB
    WEB -->|HTML| BROWSER
    WEB --- MB
    LOOP --> WEB
    LINK --> SESS
    LOOP --> LINK
```

### Runtime model

- **Cooperative, single-threaded.** There is no RTOS, no explicit interrupt handler and no background task in the sketch. `loop()` calls every subsystem in turn.
- **Polled Modbus.** `modbusTCPServer.poll()` processes at most one pending request per connected client per pass.
- **Multi-client Modbus.** Up to `MODBUS_MAX_CLIENTS` (default **2**) masters are connected at once. Each has its own libmodbus context, while all share one coil/discrete-input/input-register/holding-register mapping. When full, the least-recently-active session is replaced.
- **Separate HTTP server.** `webServer` listens on port `80`, serves one web user at a time, and lets a new connection replace the old one. It shares the Modbus register table rather than opening a second Modbus session, and it does no HTTP work while any Modbus master has bytes pending.
- **Deferred DHT work.** A two-phase state machine (`DHT_IDLE`, `DHT_PENDING`) waits at least 250 ms before reading the sensor. The actual DHT read itself is still synchronous inside the DHT library.
- **Supervised link.** `serviceLink()` checks `Ethernet.linkStatus()` and can reinitialize Ethernet after cable/switch recovery.
- **Cycle-counted sensor cadence.** DHT reads and parameter refreshes are scheduled by `curCycleStep`, not by `millis()`.

### Design decisions

| Decision | Implementation | Why it matters |
| --- | --- | --- |
| Wall-clock keep-alive | `keepAliveTimeoutMs = 15000` per slot | Loop speed, DHT reads and parameter updates cannot silently extend how long a dead client is tolerated |
| Accept a client on every pass | `server.accept()` runs every pass; slots are free or LRU-replaced | Each connected socket is handed over exactly once, so a busy poller cannot be mistaken for a new connection |
| Multi-client shared map | `ModbusTCPMultiServer` with one libmodbus context per slot | Two masters can exchange data through the same coils/registers without duplicating the mapping |
| Deferred DHT read | `dhtPhase` + `dhtRequestMs` | `poll()` can keep running while the DHT22 settles |
| Web UI shares the register table | `webServer` + direct `coilWrite` / `coilRead` / `discreteInputRead` | Adds monitoring and output control without a second Modbus client or a second source of truth |
| Web yields to Modbus | `serviceWeb()` exits when `hasPendingBytes()` is true | Browser latency is preferable to Modbus latency |
| Web is pull-only by default | No meta-refresh; Start/Stop buttons drive `fetch()` | No HTTP load unless the user asks for polling |
| Web DHT defers to Modbus | `serviceWebDht()` returns while `clientCount() > 0`; 2 s minimum interval | Web monitoring cannot add a blocking DHT read to a Modbus session |
| Serial logging opt-in | `isCanDoSerialLog = false` | Blocking USB writes can stall the Modbus loop on a board with no USB host |
| Link supervision | `serviceLink()` + `linkRetryMs = 30000` | Recovers from cable/switch loss instead of staying stuck on a dead interface |
| Cycle-based tuning | HR2 and HR3 | Avoids extra timers, but makes the intervals dependent on loop speed |
| No persistence | Modbus mapping and tunables live in RAM | A reboot returns the board to compiled defaults |

---

## Boot sequence

`setup()` runs once:

1. **Start USB serial** at `9600` baud.
   The “wait for serial port” loop is commented out, so boot does not block on a USB host.
2. **Initialize the DHT22** with `dht.begin()`.
3. **Initialize board I/O** with `gevino_io_setup()`:
   - output pins → `OUTPUT`, driven `LOW`;
   - input pins → `INPUT_PULLUP`;
   - RS-485 TX enable → `OUTPUT`, driven `LOW`;
   - Ethernet reset → `LOW` for 300 ms, then `HIGH` for 300 ms.
4. **Initialize Ethernet** with `OpenEthernet()`:
   - `Ethernet.begin(mac, ip)`;
   - if `Ethernet.hardwareStatus() == EthernetNoHardware`, log and hang forever;
   - `server.begin()` for Modbus on port `502`;
   - `webServer.begin()` for HTTP on port `80`.
5. **Initialize the Modbus server** with `SetUpModbusServer()`:
   - `modbusTCPServer.begin()`; on failure, log and hang forever;
   - allocate `MODBUS_MAX_CLIENTS` libmodbus contexts (default **2**);
   - configure 6 coils at `0`;
   - configure 12 discrete inputs at `0`;
   - configure 3 input registers at `0`;
   - configure 6 holding registers at `0`.

> [!WARNING]
> Both hardware-init failures are fatal blocking loops (`while (true)` / `while (1)`). A board with no Ethernet hardware or a failed Modbus server never reaches the main loop.

---

## Main loop

Simplified control flow:

```text
loop():
    serviceLink()

    newClient = server.accept()
    if newClient:
        if accept(newClient):              # free slot, or replace LRU slot
            if this was the first client:
                reset cycle counter and DHT state
        else:
            newClient.stop()

    if clientCount() > 0:
        poll every connected client      # at most one request each
        mirror coils -> outputs
        sample inputs -> discrete inputs
        maybe trigger / service DHT read
        maybe refresh firmware parameters
        enforce per-client timeouts      # HR0 keep-alive + traffic idle
        if any client remains: cycle counter++
        else: reset DHT state

    serviceWebDht()  # /dht only; skipped while any Modbus client is connected
    serviceWeb()     # secondary; does nothing while Modbus bytes are pending
    delay(delayBetweenOps)
```

| Stage | Function | What it does | Blocking behavior |
| --- | --- | --- | --- |
| Link supervision | `serviceLink()` | Detects link loss, drops all sessions, retries Ethernet init | `OpenEthernet()` may block or hang |
| Accept | `server.accept()` | Promotes a newly established connection into a free slot or replaces the LRU slot; rejects sockets already owned by a slot | Non-blocking |
| Modbus service | `modbusTCPServer.poll()` | Handles up to one pending request per connected client and updates the shared mapping | Waits only for a complete request already in the socket |
| Output refresh | `updateCoil()` | Reads coils `0..5` and drives the output pins | Short |
| Input sampling | `updateDiscreteInput()` | Reads pins and writes discrete inputs `0..11` | Short |
| DHT scheduling | `startDhtRead()` / `serviceDhtRead()` | Defers, then reads humidity/temperature | The settle wait is non-blocking; the DHT read itself is not |
| Parameter refresh | `SetFirmwareParams()` | Samples HR1..HR5 and applies them | Short, every N cycles |
| Session guards | `ModbusTCPMultiServer::enforceTimeouts()` | Enforces per-client 15 s keep-alive and 30 s traffic timeout | Short |
| Web DHT | `serviceWebDht()` | Reads the DHT for `/dht` when no Modbus client is connected, at most every 2 s | Blocking DHT read; never added to a Modbus session |
| Web UI | `serviceWeb()` | Serves one HTTP request from `webServer.accept()` | Secondary: skipped while Modbus bytes are pending; one request at a time |
| Pacing | `delay(delayBetweenOps)` | Yields between stages and at loop end | Blocks for HR1 milliseconds |

The `delayBetweenOps` delay is applied after polling, after output refresh, after input sampling, after DHT service, after parameter refresh (when it runs) and once at the end of `loop()`.

---

## Modbus interface

### Address model

All addresses in this document are **zero-based Modbus PDU addresses**, exactly as used by the ArduinoModbus API. Do not add the conventional `00001` / `10001` / `30001` / `40001` display offsets.

The server exposes one global mapping shared by every Modbus client. Each client has its own libmodbus context, but there is no per-client or per-unit register table: a write from one master is visible to all the others.

### Register map

| Area | Address range | Client access | Firmware use |
| --- | --- | --- | --- |
| Coils | `0..5` | Read / write | `updateCoil()` reads each coil and drives the corresponding output pin |
| Discrete inputs | `0..11` | Read only | `updateDiscreteInput()` samples the opto inputs |
| Input registers | `0..2` | Read only | DHT22 humidity, temperature, reserved |
| Holding registers | `0..5` | Read / write | Keep-alive and runtime configuration |

Detailed map:

| Area | Address | Meaning | Written by |
| --- | ---: | --- | --- |
| Coil | 0..5 | Output state; `1` = pin `HIGH` | Modbus client |
| Discrete input | 0..11 | Opto input state; `1` = input active | Firmware |
| Input register | 0 | Humidity × 100 | Firmware, DHT read |
| Input register | 1 | Temperature °C × 100 | Firmware, DHT read |
| Input register | 2 | Reserved | Never written; heat-index write is commented out |
| Holding register | 0 | Keep-alive word | Modbus client |
| Holding register | 1 | `delayBetweenOps` (ms) | Modbus client |
| Holding register | 2 | `readDhtSensorEach` (loop cycles) | Modbus client |
| Holding register | 3 | `readEventualNewParamsEach` (loop cycles) | Modbus client |
| Holding register | 4 | `maxSameKeepAlives` (deprecated) | Modbus client |
| Holding register | 5 | `isCanDoSerialLog` (`0` / `1`) | Modbus client |

All four tables are zero-initialized at boot by the ArduinoModbus mapping setup.

### Data encoding

| Value | Encoding |
| --- | --- |
| Coil / discrete input | `0` or `1` |
| Discrete input `1` | Physical input asserted, i.e. pin reads `LOW` with pull-up |
| Coil `1` | Output pin driven `HIGH` |
| Input register 0 | `(int)(humidity_percent × 100)`, truncated toward zero |
| Input register 1 | `(int)(temperature_celsius × 100)`, truncated toward zero, stored in a `uint16_t` |
| Input register 2 | Always `0` in this firmware |
| Holding register | 16-bit Modbus word; firmware casts to `long`, `unsigned long` or `unsigned int` as needed |

> [!NOTE]
> Negative temperatures are written as a signed integer into an unsigned 16-bit register. Interpret IR1 as `int16_t` on the client side. For example, a register value of `65036` represents `-500`, i.e. **−5.00 °C**.

### Function codes

The mapping is served by ArduinoModbus / libmodbus. The following standard functions apply to the exposed tables:

| FC | Function | Applies to | Notes |
| ---: | --- | --- | --- |
| 01 | Read Coils | Coils `0..5` | |
| 02 | Read Discrete Inputs | Discrete inputs `0..11` | |
| 03 | Read Holding Registers | Holding registers `0..5` | |
| 04 | Read Input Registers | Input registers `0..2` | |
| 05 | Write Single Coil | Coils `0..5` | |
| 06 | Write Single Register | Holding registers `0..5` | |
| 15 | Write Multiple Coils | Coils `0..5` | Handled by the server stack |
| 16 | Write Multiple Registers | Holding registers `0..5` | Handled by the server stack |

`modbusTCPServer.begin()` is called without an explicit unit id, so the ArduinoModbus default (`0xFF`) is used. Modbus TCP routes by IP and port; most clients can use their usual unit id.

### Holding-register control plane

There are two distinct sets of “defaults”:

- the **internal firmware variables** initialized in the sketch;
- the **Modbus register values**, which are all `0` at boot.

This distinction matters because HR1..HR4 treat `0` as “ignore”.

| HR | Firmware symbol | Internal default | Register at boot | Accepted values | Effect |
| ---: | --- | ---: | ---: | --- | --- |
| 0 | keep-alive word | — | 0 | Any 16-bit value | A write to HR0 (FC6/16/22/23) resets the sending client's 15 s timer |
| 1 | `delayBetweenOps` | 5 ms | 0 | `> 0` | Delay between loop stages and at loop end |
| 2 | `readDhtSensorEach` | 10,000 cycles | 0 | `> 0` | Trigger a DHT read when `curCycleStep % value == 0` |
| 3 | `readEventualNewParamsEach` | 10,000 cycles | 0 | `> 0` | Refresh HR1..HR5 when `curCycleStep % value == 0` (and cycle > 0) |
| 4 | `maxSameKeepAlives` | 1,000 | 0 | `> 0` | Deprecated; stored but no longer controls the session |
| 5 | `isCanDoSerialLog` | `false` | 0 | `0` or `1` | Enable/disable serial logging |

Key behaviors:

- **HR0 is a per-client keep-alive.** A write to HR0 through FC6, FC16, FC22 or FC23 resets the timer of the client that sent it. The value does not have to change.
- **`0` is ignored for HR1..HR4.** A client cannot set the delay or cadence to zero.
- **HR4 is compatibility-only.** It is still read and stored, but `enforceTimeouts()` uses the 15 s wall-clock keep-alive instead.
- **HR5 accepts only `0` or `1`.** Other values are ignored.
- **Changes are applied lazily.** HR1..HR5 are sampled by `SetFirmwareParams()` only once every `readEventualNewParamsEach` cycles. A write does not take effect immediately.
- **The refresh interval is self-referential.** HR3 controls how often HR3 itself is read.
- **Nothing persists.** A board reset restores the internal defaults and zeroes the Modbus registers.

> [!TIP]
> With the default cadence, HR1..HR5 are applied after 10,000 loop cycles. If you need faster runtime reconfiguration, plan for that latency or change the compiled defaults.

---

## Web interface

The sketch runs a deliberately small HTTP server on port `80` alongside the Modbus server on port `502`.

| Item | Value |
| --- | --- |
| URL | `http://192.168.40.79/` (or the configured board IP) |
| Server | `EthernetServer webServer(80)` |
| Endpoints | `GET /api/info` (discovery, unauthenticated), `GET /login`, `POST /login`, `GET /logout`, `POST /password`, `GET /update`, `POST /update?crc=HEX`, `GET /`, `GET /index.html`, `GET /io/state`, `GET /getinput?i=N`, `GET /toggle?i=N[&raw=1]`, `GET /set?i=N&v=0\|1`, `GET /dht`, `GET /dht/state`, `GET /dht/read`, `GET /dht/mon?on=0\|1`, `GET /dht?read=1` |
| Page content | I/O page with per-input GET and per-output Toggle; DHT page with Get now / Start-Stop polling; Maintenance page with file upload and password change |
| Refresh | **No polling by default.** JavaScript Start/Stop polling refreshes state without a page reload; interval selectable from **100 ms to 2 s**, default **1 s** |
| State source | The same Modbus register mapping used on port `502` |
| Client model | Single web user: one HTTP request at a time; a new connection takes the slot from the old one; listening socket checked every 50 ms |
| Priority | No HTTP work while any Modbus master has bytes pending; OTA staging temporarily takes Modbus offline |
| DHT read policy | Web DHT reads only when no Modbus client is connected, at most once per 2 s |
| Request-line buffer | 128 bytes; header lines 160 bytes; small form body 192 bytes |
| Request timeout | 1,000 ms for headers; 5,000 ms stall timeout for the OTA body |
| Authentication | Static password (default `pwd`) + session cookie; see [Web authentication](#web-authentication) |

How a request is handled:

1. `serviceWeb()` checks whether any Modbus client has pending bytes. If so, it does no HTTP work this pass.
2. Otherwise it accepts at most one web client (a new connection replaces the old one), reads the full header block, and extracts `Cookie:` and `Content-Length:`.
3. `dispatchWebRequest()` redirects unauthenticated requests to `/login`; `/login` with the correct password sets the session cookie.
4. `POST` forms with a small body are read into `webBody`; `POST /update` switches to streaming mode and writes flash rows incrementally.
5. `GET /` renders the I/O page from the last sampled state. There is no automatic refresh until **Start polling** is pressed.
6. `GET /io/state` returns compact text lines:

| Key | Meaning |
| --- | --- |
| `iN` | Physical digital input `N` (sampled on each request) |
| `oN` | **Commanded** output `N` (from the Modbus coil table) — bound to the GUI |
| `cN` | Commanded coil value (diagnostic / backwards compatibility) |
| `pN` | Physical pad readback via `digitalRead()` — informational only |
| `sN` | Skipped (rate-limited) request count per Modbus slot |
| `rate=` | Active minimum request interval (ms) |
| `build=` | Firmware compile stamp |

Only `iN` and `oN` are consumed by the page's polling loop and GET buttons; all other keys are ignored by the JS parser.
7. `GET /getinput?i=N` samples the inputs and redirects to `/`. `GET /toggle?i=N` flips coil `N` and redirects; `&raw=1` returns `oN=value` for the no-reload Toggle button.
8. `GET /set?i=N&v=0|1` remains available for explicit coil writes.
9. `GET /dht` renders the DHT page. `GET /dht/read` requests one read, `GET /dht/mon?on=1|0` starts/stops server monitoring, and `GET /dht/state` returns text state for the page's polling loop. `GET /dht?read=1` is the no-JavaScript fallback.
10. `GET /update` renders the Maintenance page; `POST /password` changes the password; `POST /update` stages the firmware.
11. Every response uses `Connection: close`; the pages contain only small inline JavaScript and no static assets.

The I/O page shows the number of connected Modbus clients, each input as `IN1..IN12` with its own **GET** button, and each output as `OUT1..OUT6` with a **Toggle** button plus its current state. Nothing is polled by default: the page shows the last sampled values. **Start polling** refreshes `/io/state` at the selected interval (default **1 s**, floor **100 ms**) and updates the page in place; **Stop polling** ends it. The per-input GET and per-output Toggle buttons also update without a reload when JavaScript is available, and fall back to a redirect when it is not.

Polling is read-only: it samples inputs and returns the last driven output state, but it never re-applies the coil table. Outputs change only on a Modbus coil write, a web **Toggle**, or an explicit `/set` write.

The DHT page shows sensor presence, the last humidity/temperature values, the age of the last good read, and **Get now** / **Start polling** / **Stop polling** controls. Get now requests a single read. Start polling refreshes `/dht/state` every 1 s in place; the server-side monitor stops when you leave the page or after 5 s without web requests, so closing the tab is enough. Polling is never on by default.

A web DHT read is performed only when no Modbus client is connected, and at most once per 2 s, so web monitoring never adds a blocking sensor read to a Modbus session. The web server is single-user by design: a new browser connection takes the slot from the previous one. With two polling tabs, the tabs take turns.

The default is 1 s, with a hard floor of 100 ms. Even 100 ms means ten HTTP requests per second; 1 ms polling is not feasible over HTTP and would starve the board. Sub-100 ms updates would need a persistent protocol such as WebSocket or SSE, which costs an Ethernet socket and much more code. The page also skips a tick while the previous request is still in flight, so a short interval cannot pile up overlapping requests. Lower intervals increase web load, but Modbus still takes priority. Browser latency is acceptable; Modbus latency is not.

On link loss or Ethernet re-initialization, `dropWebRequest()` closes an in-flight HTTP request and `OpenEthernet()` re-begins both the Modbus and web listeners.

> [!NOTE]
> The web UI is not a second Modbus client. It bypasses the Modbus protocol and reads/writes the same register table directly. Modbus and HTTP requests are serviced cooperatively in the same loop. Coil writes from either path share one table: the last write wins, with no transaction or interlock.

> [!WARNING]
> The login barrier is minimal: plaintext HTTP, a 32-bit FNV-1a password hash, a RAM session cookie and no CSRF protection. It keeps casual users out; it is **not** authentication suitable for an untrusted network. Keep port `80` on an isolated VLAN.

> [!WARNING]
> Each `EthernetServer` and each accepted client consumes an Ethernet socket. On 4-socket hardware with the default 2 Modbus slots: Modbus listener + web listener + 2 Modbus clients = 4, with no web request active. While a web request is active, only 1 Modbus client fits. Raise the socket budget, lower `MODBUS_MAX_CLIENTS`, or omit the web UI if connections start failing.

---

## Web authentication

Bare-minimum single-user access, no permission model:

| Item | Behavior |
| --- | --- |
| Default password | `pwd` |
| Storage | FNV-1a 32-bit **hash** in the last flash row (`0x3FF00`), via `gevinoWriteConfig()` |
| Scope | Every endpoint except `/login` (GET/POST) and `/logout` |
| Session | `gevino=<8 hex digits>` cookie, `HttpOnly`, `SameSite=Strict`; token generated from `millis()`/`micros()` and kept only in RAM |
| Logout | `/logout` clears the token and the cookie |
| Change password | `POST /password` with form fields `old` and `new`; verifies the current hash, writes the new hash to flash, then forces a fresh login |
| Concurrency | One web user; a new connection takes the slot from the previous request |

The hash survives **reboot** and **OTA updates**, because the OTA swap only writes `0x2000 .. 0x2000 + image length` (max `0x20000`) and the config row is at `0x3FF00`. A USB reflash with `bossac -e` typically erases the whole flash, so the password returns to `pwd` after a physical USB flash — that is the only reset path.

---

## LAN discovery

> [!IMPORTANT]
> **Discovery is enabled only for the first 5 minutes after every boot.** The UDP responder opens at boot, listens for `GEVINO_DISCOVERY_WINDOW_MS` (**300000 ms / 5 min**), then automatically disables itself: the UDP socket is closed, Modbus regains its full 2 client slots, and discovery stays **off until the next reboot**. To discover a board again, reboot it (power cycle, RESET, OTA or network-commit reboot all count) and run the scanner within those 5 minutes. You can check the state any time via `GET /api/info`: `discovery=1:<seconds_remaining>:...` while the window is open, `discovery=2:0:...` after it has closed.

A PowerShell scanner can find Gevino boards by **pure UDP** and print a bordered table of their identity and network configuration. Discovery is UDP only by design: if a board answers TCP you already know its IP manually, so a TCP scan would prove nothing. (HTTP is still used afterwards — only to change network settings on boards UDP just found.) The firmware responder holds one W5500 socket, but only during the first 5 minutes after boot (see [UDP broadcast discovery](#udp-broadcast-discovery-boot-time-only)). `GET /api/info` serves the same identity payload over HTTP for the case where the IP is already known manually.

### Firmware side: `GET /api/info`

The firmware exposes an **unauthenticated** identity endpoint:

```text
GET /api/info HTTP/1.0
```

Response (`text/plain`, `Connection: close`):

```text
name=GevinoModbus_NPN_1.5
mac=DE:AD:BE:EF:FE:ED
ip=192.168.40.79
mask=255.255.255.0
gw=192.168.40.1
dns=192.168.40.1
build=Dec 10 2026 12:49:06
ota=1
clients=0
uptime=14
discovery=1:285:2:0:2:0:192.168.10.7:59102:1
```

It is deliberately unauthenticated so a scanner with no password can enumerate boards. It exposes **identity/network metadata only** — no control endpoint, no configuration write. Keep the boards on a trusted VLAN.

Diagnostics fields (`uptime`, `discovery`) are for debugging discovery:

- `uptime=<s>` — seconds since boot.
- `discovery=state:remaining_s:rx:tx:sendOk:beginOk:remote:bcastOk` — `state` is `1` while the boot window is open, `2` after it closes; `rx` counts probes received, `tx` counts unicast reply attempts; `sendOk` is `1` = unicast sent, `0` = failed, `2` = skipped because the sender is off-subnet (broadcast reply still sent); `bcastOk` shows whether the limited-broadcast reply was sent.

### PC side: `Find-Gevino.ps1`

**Pure UDP only.** There is no TCP scan, no known-host cache and no TCP callback — if a board answers TCP you already know its IP manually, so TCP discovery would prove nothing. The probe is a single `GEVINO_DISCOVER_V1` datagram; the reply is the same identity payload, over UDP.

```powershell
# UDP broadcast discovery (default)
powershell -ExecutionPolicy Bypass -File tools\Find-Gevino.ps1
powershell -ExecutionPolicy Bypass -File tools\Find-Gevino.ps1 -Broadcast 192.168.40.255
powershell -ExecutionPolicy Bypass -File tools\Find-Gevino.ps1 -ListenMs 5000 -Json

# UDP unicast probe to one known IP (diagnostic, still pure UDP)
powershell -ExecutionPolicy Bypass -File tools\Find-Gevino.ps1 -TargetIp 192.168.40.79
```

The `.bat` wrapper works the same way:

```bat
tools\Find-Gevino.bat
tools\Find-Gevino.bat -Broadcast 192.168.40.255
tools\Find-Gevino.bat -TargetIp 192.168.40.79
```

How it works:

How it works (pure UDP):

1. Enumerates **every** IPv4 adapter/address except loopback (wired, Wi-Fi, docks, host-only, APIPA…), gateway-owning NICs first. The board only has to be reachable on one segment — no guessing which NIC is "best".
2. From a socket bound to **each** adapter's IP (all sharing one reply port via `SO_REUSEADDR`), sends `GEVINO_DISCOVER_V1` to UDP/65280: limited broadcast `255.255.255.255` plus that adapter's directed broadcast (or `-Broadcast`). A shared any-address receiver on the same port catches broadcast replies — Windows does not reliably deliver those to a socket bound to one unicast NIC address — while unicast replies land on the sending adapter's socket. With `-TargetIp` the same probe is sent as a UDP unicast to that one IP.
   Adapters whose address cannot be bound (e.g. disconnected Wi-Fi Direct virtual adapters) are logged and skipped; the remaining adapters are still probed.
3. Listens `-ListenMs` (default 3000) for UDP replies, parses the `key=value` payload, and prints a **bordered ASCII table** (`IP`, `MAC`, `Subnet mask`, `Gateway`, `Firmware build`, `OTA`, `Clients`) or JSON with `-Json`.

The board replies twice: unicast to the probe sender, and limited-broadcast `255.255.255.255` (which needs no ARP). Either reply is accepted; duplicates are de-duplicated by IP in the table.

A successful discovery looks like (bordered table):

```text
+---------------+-------------------+---------------+--------------+----------------------+---------+---------+
| IP            | MAC               | Subnet mask   | Gateway      | Firmware build       | OTA     | Clients |
+---------------+-------------------+---------------+--------------+----------------------+---------+---------+
| 192.168.40.79 | DE:AD:BE:EF:FE:ED | 255.255.255.0 | 192.168.40.1 | Dec 10 2026 12:49:06 | enabled | 0       |
+---------------+-------------------+---------------+--------------+----------------------+---------+---------+
Found 1 Gevino board(s) via UDP.
```

> [!NOTE]
> Discovery requires the current firmware (with the UDP responder) to be flashed onto the board, and the board must still be inside its 5-minute boot window. A board running older firmware will not answer UDP/65280 even though it answers HTTP.

### UDP broadcast discovery (boot-time only)

`GEVINO_ENABLE_UDP_DISCOVERY` defaults to `1`. The UDP responder is **enabled only for the first 5 minutes after boot** (`GEVINO_DISCOVERY_WINDOW_MS` = `300000` ms): it listens on port **65280** for `GEVINO_DISCOVER_V1` and answers with the same identity payload as `/api/info`, then disables itself until the next reboot:

```powershell
powershell -ExecutionPolicy Bypass -File tools\Find-Gevino.ps1
powershell -ExecutionPolicy Bypass -File tools\Find-Gevino.ps1 -Broadcast 192.168.40.255
```

It is deliberately **not permanent**:

- `initDiscovery()` records `discoveryUntilMs = millis() + GEVINO_DISCOVERY_WINDOW_MS` (default **300000 ms / 5 min**).
- During the window, `modbusTCPServer.setActiveLimit(1)` reserves a client slot for UDP: Modbus listener + web listener + 1 Modbus client + UDP = 4 sockets.
- When the window expires, `serviceDiscovery()` calls `discoveryUdp.stop()` and restores `setActiveLimit(MODBUS_MAX_CLIENTS)` (**2**). No UDP socket, full multi-client Modbus.

Discovery is useful for first-time setup and then gets out of the way until the next reboot — **rebooting the board restarts the 5-minute window** (power cycle, RESET button, OTA update and network-commit reboot all count). While the window is open, `GET /api/info` reports `discovery=1:<seconds_remaining>:...`; after it closes, `discovery=2:0:...` and UDP probes get no answer. Set `GEVINO_ENABLE_UDP_DISCOVERY 0` to remove discovery entirely and keep 2 Modbus clients from boot, or change `GEVINO_DISCOVERY_WINDOW_MS` in `project.h` to a different window length.

> [!IMPORTANT]
> **UDP broadcast does not cross routers.** `255.255.255.255` and directed broadcasts like `192.168.40.255` are confined to the local broadcast domain. Pure UDP discovery therefore only answers "same LAN, don't know the IP" — which is exactly its job. If the IP is already known (e.g. from the DHCP lease table, `curl http://<ip>/api/info`, or `-TargetIp`), use that IP directly; there is no cross-subnet discovery by design.

#### Measured behaviour (this development setup)

PC with Wi-Fi `192.168.10.7/16`, VirtualBox host-only `192.168.56.1/24`, Hyper-V `172.30.96.1/20` (plus two unbindable Wi-Fi Direct APIPA addresses, attempted and skipped), board on wired `192.168.40.79/24`. The AP here bridges broadcasts between Wi-Fi and wired segments; a routed/isolated segment would not:

| Pure-UDP path | Result |
| --- | --- |
| All-adapter broadcast probe (default run) | ✅ board found within a 1200 ms listen window, bordered table printed |
| Unicast UDP probe PC → `192.168.40.79` (`-TargetIp`) | ✅ board found even with an 800 ms listen window |
| Board limited-broadcast reply | ✅ `bcastOk=1` — sent first, this is the reply the PC receives |
| Board unicast reply | ⏭️ `sendOk=2` — correctly **skipped**: the PC is off-subnet for the board's /24 mask, so the W5500 would only time out via its gateway (~1–2 × s stall measured previously) |

Two practical consequences:

- Broadcast discovery needs the board on **one of the probed adapters' broadcast domains** (all-adapter probing removes the guessing; a router or AP client-isolation between PC and board still blocks broadcasts), with the board inside its 5-minute boot window.
- Mismatched masks no longer matter for the reply: the board sends the limited-broadcast reply first and skips the unicast attempt entirely when the sender is off-subnet (`sendOk=2`), so there is no gateway timeout stall before the PC hears it.

### Remote network configuration

`GET /api/network` (authenticated) returns current and stored settings:

```text
ip=192.168.40.79
mask=255.255.255.0
gw=192.168.40.1
dns=192.168.40.1
mac=DE:AD:BE:EF:FE:ED
stored=1
```

`POST /api/network` is a **two-phase commit**:

| Query | Action |
| --- | --- |
| `?stage=1&ip=…&mask=…&gw=…&dns=…&mac=…` | Validate strict dotted-quad / hex MAC, persist with `commit=0`, do **not** apply yet |
| `?commit=1` | Apply staged settings, persist `commit=1`, reboot |
| `?revert=1` | Clear stored config, reboot to compiled defaults |

All IP octets must be `0..255`; MAC must be 6 hex byte pairs separated by `:` or `-`. Invalid values return `400` and nothing is written. Settings live in `GevinoWebConfig.reserved` (the old password hash and its `GVC2` magic are untouched), so they survive reboot and OTA. `OpenEthernet()` uses them only when `magic == GEVINO_NET_MAGIC && commit == 1`.

With the discovery script — **interactively** (just run it with no `-New*` parameters; after the bordered table it prompts you to pick board(s) and edit fields):

```text
--- Alter a discovered board ---
  1) 192.168.40.79  MAC DE:AD:BE:EF:FE:ED
Enter board number(s) to alter (e.g. 1, or 1,3, or all); press Enter to finish without changes: 1

Board 1: 192.168.40.79 (MAC DE:AD:BE:EF:FE:ED) - press Enter on a field to keep its current value.
IP address [192.168.40.79] (Enter = keep):            <- Enter keeps the original
Subnet mask [255.255.255.0] (Enter = keep): 999.1.1.1  <- invalid: warned and re-prompted
WARNING: Invalid Subnet mask '999.1.1.1' - enter a valid value, or press Enter to keep 255.255.255.0.
Subnet mask [255.255.255.0] (Enter = keep):            <- Enter keeps the original
Gateway [192.168.40.1] (Enter = keep): 192.168.40.254   <- the only change
DNS server [192.168.40.1] (Enter = keep):
MAC address [DE:AD:BE:EF:FE:ED] (Enter = keep):

--- Summary ---
  192.168.40.79:
    IP address: 192.168.40.79 (unchanged)
    Gateway: 192.168.40.1 -> 192.168.40.254
    ...
Commit and reboot now? Enter 'y' to commit, anything else = stage only [N]:
```

Interactive rules: selection is board numbers (`1`, `1,3`) or `all`; **empty input on any field keeps that field's original value** (the firmware stage call always sends the full set, unchanged fields sent back as-is); IP fields are validated client-side (strict dotted-quad) and MAC as 6 hex pairs, invalid input re-prompts; boards with no changed fields are skipped; staging happens only after the summary, and commit (reboot) only if you answer `y`. The prompt is skipped with `-Json`, when any `-New*`/`-Apply` parameter is given, and in non-interactive shells (`$env:GEVINO_FORCE_INTERACTIVE='1'` overrides the last one, e.g. for piped answers).

Non-interactively (`-TargetIp` is a UDP unicast probe, so the board must still be inside its 5-minute boot window; fields not given keep their current values):

```powershell
# Stage only - safe, nothing changes yet
powershell -ExecutionPolicy Bypass -File tools\Find-Gevino.ps1 `
    -TargetIp 192.168.40.79 -NewIp 192.168.50.10 `
    -NewMask 255.255.255.0 -NewGateway 192.168.50.1 -Password pwd

# Commit - board reboots onto the new address
powershell -ExecutionPolicy Bypass -File tools\Find-Gevino.ps1 `
    -TargetIp 192.168.40.79 -NewIp 192.168.50.10 `
    -NewMask 255.255.255.0 -NewGateway 192.168.50.1 -Password pwd -Apply
```

> [!WARNING]
> Without `-Apply`, settings are staged only. With `-Apply`, the board reboots onto the new address — a bad IP makes it unreachable and requires double-tap RESET / USB recovery or `?revert=1` from a reachable state. There is no automatic rollback; keep a known-good binary and a documented fallback address.

---

## Firmware OTA

Updates are pushed over Ethernet to `POST /update`, staged in spare internal flash, and applied by a custom second-stage bootloader. No SD card and no SWD programmer are needed at runtime.

### Flash layout

```text
0x00000000 .. 0x00001FFF   BOSSA bootloader (8 KB) - never touched
0x00002000 .. 0x00005FFF   .sketch_boot second-stage OTA bootloader (16 KB)
0x00006000 .. 0x0001FFFF   application text (.isr_vector at 0x6000)
0x00020000 .. 0x0003FEFF   OTA staging area
0x0003FF00 .. 0x0003FFFF   config row (password hash)
```

SAMD21G18A: 256 KB flash, 32 KB SRAM, NVMCTRL page 64 B, **row 256 B** (erase granularity). The Arduino SAMD linker script places `.sketch_boot` at `0x2000` and aligns `.isr_vector` to the next `0x2000` boundary, so an exported `.bin` already contains the second-stage bootloader. `GEVINO_APP_IMAGE_MAX = 0x1E000` (120 KiB) caps the image so it never overlaps staging.

### OTA container format

`tools/Build-GevinoOta.ps1` wraps the Arduino-exported `.bin` in a 256-byte header:

| Offset | Type | Meaning |
| --- | --- | --- |
| `0x00` | `uint32 LE` | magic `0x31475647` (`GEV1`) |
| `0x04` | `uint32 LE` | payload length |
| `0x08` | `uint32 LE` | CRC32 of payload (reflected, poly `0xEDB88320`, init/xor `0xFFFFFFFF`) |
| `0x0C` | `uint32 LE` | version / build token |
| `0x10..0xFF` | — | reserved, zero |
| `0x100` | bytes | raw Arduino `.bin` |

`/update?crc=<8 hex digits>` streams the container into staging rows via a `.ramfunc` NVMCTRL writer, computing the payload CRC as it goes. On completion the header row is cleared then rewritten with the magic **last**, so a power loss can never leave a valid header over an incomplete payload.

### Second-stage bootloader

`ota_bootloader/gevino_ota_boot.c` is a standalone 16 KB image linked with `ota_bootloader/boot.ld`:

1. BOSSA jumps to `0x2004`; the bootloader copies its `.ramfunc` code into SRAM.
2. It reads the `GEV1` header at `0x20000`.
3. No valid magic / bad length → jump to the application vector at `0x6000`.
4. CRC mismatch → clear header, jump to app.
5. Valid → erase + copy the payload to `0x2000` in 256-byte rows, clear the header, jump to the app.

Steps 4–5 run entirely from RAM because the copy erases the flash region containing the bootloader itself. This mirrors the SAMD core's own pattern in `cores/arduino/Reset.cpp` (`banzai()`, `__attribute__((long_call, section(".ramfunc")))`).

> [!IMPORTANT]
> `Build-Bootloader.ps1` generates two files: `gevino_sboot.h` (the 16 KB array, included by **`globals.cpp` only**) and `gevino_ota_status.h` (the `GEVINO_OTA_SBOOT_AVAILABLE` flag, included by `project.h`). Splitting them is essential: if `gevino_sboot.h` is included from the umbrella header, every `.cpp` emits its own 16 KB `.sketch_boot` copy and the binary balloons to ~200 KB, breaking the flash layout.
>
> **Current state: OTA enabled by default.** `gevino_sboot.h` contains the generated 16 KB image and `GEVINO_OTA_SBOOT_AVAILABLE` is `1`, so the app vector table sits at `0x6000` behind the second-stage bootloader.
>
> The earlier Code 43 failure had a specific root cause that is now fixed: BOSSA sets `SCB->VTOR = 0x2000` and the Arduino SAMD core **never rebases it**. With `.sketch_boot` at `0x2000` and the app vectors at `0x6000`, every interrupt went into the bootloader image → HardFault before native USB initialised. `jump_to_app()` now sets `SCB->VTOR = APP_VECTOR` before branching, and `boot_vectors` has all 16 core exception slots with a dummy handler. Verified in disassembly: `str r3, [r0, #8]` with `r0 = 0xE000ED00`, `r3 = 0x6000`.
>
> Still **not hardware-validated**. Flash this build over USB once with double-tap RESET recovery available (see [Recovery](#recovery-dead-native-usb-code-43)).

> If `gevino_sboot.h` is ever reverted to the safe placeholder (`GEVINO_OTA_SBOOT_AVAILABLE 0`), `GET /update` shows a **"Firmware OTA is disabled"** page (password change still available; no upload control), and `POST /update` returns **503** with `OTA disabled: .sketch_boot bootloader not generated`. Nothing is silently ignored.

### Verifying an update really happened

`firmwareBuildStamp` in `globals.cpp` is `__DATE__ " " __TIME__` at compile time, exposed via `project.h`. It appears:

- as a **"Firmware build"** section on the I/O page (`/`) and the Maintenance page (`/update`), together with the OTA bootloader state (enabled/disabled);
- as `build=<date> <time>` in the plain-text `/io/state` endpoint.

So after an OTA push, refresh the page (or `curl -H "Cookie: gevino=<token>" http://192.168.40.79/io/state | findstr build`) and compare the stamp with the previous one. A new stamp means the new image is actually running.

```powershell
# Quick programmatic check after an update
curl.exe -s -H "Cookie: gevino=<token>" http://192.168.40.79/io/state | Select-String '^build='
```

> [!NOTE]
> The stamp reflects when `globals.cpp` was compiled. Any source/header change forces a rebuild of that translation unit, so it advances with each firmware change. A completely unchanged, fully cached build reuses the previous stamp — that's correct, because the image is byte-identical.

### Update workflow

```powershell
# 1) One-time (only after changing the bootloader source):
powershell -ExecutionPolicy Bypass -File ota_bootloader\Build-Bootloader.ps1
#    -> writes ota_bootloader/gevino_sboot.h (16 KB array)
#    -> compile + flash GevinoModbus_NPN_1.5.ino over USB one last time

# 2) One command does a fresh --clean compile and builds the container:
powershell -ExecutionPolicy Bypass -File tools\Build-GevinoOta.ps1

# 3) Or build AND push over Ethernet in one step:
powershell -ExecutionPolicy Bypass -File tools\Build-GevinoOta.ps1 `
    -Upload -BoardIp 192.168.40.79 -Password pwd

# 4) Or build AND flash the raw .bin directly over USB (no OTA container needed):
powershell -ExecutionPolicy Bypass -File tools\Build-GevinoOta.ps1 -Flash -Port COM4

# Full help / explicit binary / .bat wrapper:
powershell -ExecutionPolicy Bypass -File tools\Build-GevinoOta.ps1 -Help
powershell -ExecutionPolicy Bypass -File tools\Build-GevinoOta.ps1 -NoRebuild -Binary ".\fw.bin"
tools\Build-GevinoOta.bat -Upload -BoardIp 192.168.40.79
```

### Step-by-step: prepare a binary and upload through the web UI

This is the normal workflow for deploying a firmware change without a USB cable. It uses the **Maintenance** page and the `.ota` container produced by `Build-GevinoOta.ps1`.

> [!IMPORTANT]
> The board must be running a build with `.sketch_boot` generated and `GEVINO_OTA_SBOOT_AVAILABLE 1`. If the Maintenance page shows **"Firmware OTA is disabled"**, see [Recovery and limits](#recovery-and-limits) — you must flash once over USB first.

#### Step 1 — Prepare the source and confirm the toolchain

- Edit the firmware sources in this sketch folder.
- Arduino IDE must be installed (the script uses its bundled `arduino-cli`).
- Confirm the FQBN is `arduino:samd:arduino_zero_native` (Arduino Zero Native USB) — that's the default in the script; override with `-Fqbn` if your board differs.
- Confirm the board is reachable at its static IP (`192.168.40.79` by default) and that you know the web password (`pwd` unless you changed it).
- Keep double-tap RESET recovery available in case the first OTA image is bad.

#### Step 2 — Compile fresh and build the container

Open PowerShell in the sketch folder and run:

```powershell
powershell -ExecutionPolicy Bypass -File tools\Build-GevinoOta.ps1
```

With **no arguments** the script deliberately does **not** upload anything. It performs:

1. `arduino-cli compile --fqbn arduino:samd:arduino_zero_native --libraries ... --build-path ... --clean <sketch-folder>`
   - `--clean` discards the cached build, so the `.bin` is always freshly compiled — even if no source file changed.
   - This also advances the `__DATE__ __TIME__` build stamp embedded in the firmware.
2. Reads the resulting `GevinoModbus_NPN_1.5.ino.bin` from `%LOCALAPPDATA%\arduino\sketches\GevinoOtaBuild`.
3. Rejects an empty/tiny binary or one larger than `0x1E000` (120 KiB).
4. Computes standard CRC32 over the payload.
5. Writes a 256-byte `GEV1` header (magic, length, CRC32, version) followed by the raw `.bin`.
6. Prints a summary and the exact upload URL.

Example output:

```text
Recompiling (arduino:samd:arduino_zero_native) with --clean ...
Sketch uses 90664 bytes (34%) of program storage space.
Global variables use 5852 bytes (17%) of dynamic memory.
Fresh binary: ...\GevinoOtaBuild\GevinoModbus_NPN_1.5.ino.bin

GEVINO OTA package
  Input     : ...\GevinoOtaBuild\GevinoModbus_NPN_1.5.ino.bin
  Payload   : 90664 bytes
  CRC32     : 0x98063BA2
  Version   : 0
  Output    : ...\GevinoModbus_NPN_1.5\GevinoModbus_NPN_1.5.ino.bin.ota (90920 bytes)
  Upload URL: http://192.168.40.79/update?crc=98063BA2
```

#### Step 3 — Find the artifact

The ready-to-upload file is written into the **sketch folder**, named after the binary with a `.ota` suffix:

```text
GevinoModbus_NPN_1.5.ino.bin.ota
```

That single file is the complete firmware image. It is **not a zip** — there is no decompressor on the MCU. It is header + raw binary.

#### Step 4 — Log in to the board

Open a browser:

```text
http://192.168.40.79/
```

Enter the password (`pwd` by default) and press **Login**. You land on the I/O page. Note the **Firmware build** stamp shown near the bottom — that's the "before" value.

#### Step 5 — Open the Maintenance page

Click **Maintenance** in the navigation bar, or open:

```text
http://192.168.40.79/update
```

You should see **Firmware update** with a file input and an **Upload & apply** button, plus the current build stamp and **Change password** form.

#### Step 6 — Select the file

Click **Choose File** and select `GevinoModbus_NPN_1.5.ino.bin.ota` from the sketch folder.

The page accepts either of two inputs:

| What you select | What the page does |
| --- | --- |
| `.ota` container from `Build-GevinoOta.ps1` | Detects the `GEV1` magic and uploads the bytes **unchanged**, taking CRC from the header |
| raw `.bin` from Arduino IDE (`Sketch → Export compiled Binary`) | Computes CRC32 in JavaScript, prepends the 256-byte `GEV1` header, then uploads |

Do **not** select a zip — nothing on the board can unpack it.

#### Step 7 — Click Upload & apply

The status line moves through:

```text
Reading 90920 bytes...
Uploading container... (CRC 0x98063BA2)
Update staged. Rebooting - checking in 29 s (refresh manually any time)...
```

What the firmware does during staging:

- parks all outputs to a known state;
- disconnects all Modbus clients and refuses new ones for the duration;
- streams at most 512 bytes per loop pass (non-blocking);
- validates magic, length and CRC32;
- sends the HTTP response, then `NVIC_SystemReset()`;
- the `.sketch_boot` bootloader verifies the image again and copies it into flash.

The 30-second countdown probes `/io/state` every 2 s. As soon as `build=` changes, it shows `New firmware detected (<stamp>). Reloading...` and refreshes immediately. If 30 s elapse, it auto-refreshes anyway. You can refresh manually at any time.

Because the session token lives only in RAM, after the reboot you will usually land on the **login** page again.

#### Step 8 — Verify the update

Log in again and compare the **Firmware build** stamp with the value from Step 4. It must differ.

Programmatic check:

```powershell
$base = "http://192.168.40.79"
$login = curl.exe -s -i -X POST `
    -H "Content-Type: application/x-www-form-urlencoded" `
    --data "pwd=pwd" "$base/login"
$token = ($login | Select-String 'Set-Cookie: gevino=([0-9A-F]+)').Matches.Groups[1].Value
curl.exe -s -H "Cookie: gevino=$token" "$base/io/state" | Select-String '^build='
```

If the stamp did **not** change, the image was not applied — check the upload status text and the troubleshooting section below.

#### Alternative A — one command from CLI (no browser)

```powershell
powershell -ExecutionPolicy Bypass -File tools\Build-GevinoOta.ps1 `
    -Upload -BoardIp 192.168.40.79 -Password pwd
```

This performs steps 2–7 automatically: fresh compile, package, login, POST, then the board reboots. Verify with Step 8.

#### Alternative B — direct USB flash (no OTA, no Ethernet)

```powershell
powershell -ExecutionPolicy Bypass -File tools\Build-GevinoOta.ps1 -Flash -Port COM4
```

`-Flash` is **off by default**. It runs `bossac -U true -i -e -w -v <raw .bin> -R` against the given COM port (auto-detected if omitted). Use this when the board is not reachable over Ethernet or after a failed OTA.

#### Troubleshooting the upload

| Status / symptom | Cause | Action |
| --- | --- | --- |
| Page says "Firmware OTA is disabled" | `GEVINO_OTA_SBOOT_AVAILABLE 0` / placeholder `gevino_sboot.h` | Flash once over USB after running `ota_bootloader/Build-Bootloader.ps1` |
| `POST /update` returns 503 | OTA disabled | Same as above |
| `POST /update` returns 413 | Image too large (> 120 KiB) or too small | Rebuild with the current script; check the printed payload size |
| `POST /update` returns 408 | 5 s stall while streaming | Check network/cable; retry |
| `POST /update` returns 400 | CRC mismatch or bad header | Regenerate the `.ota` with `Build-GevinoOta.ps1`; do not edit the file by hand |
| Status stays `Idle`, button does nothing | Old firmware truncated the HTML at 2048 bytes, so `upload()` never existed | Flash the current build (`webPrint()` chunking) |
| GUI polls all values as OFF | Old firmware's `parse()` kept a trailing `\r` from CRLF lines | Flash the current build (`line.trim()`) |
| Login always returns to `/login` | Wrong password, or another user changed it | Use the current password; password change forces a fresh login |
| Stamp unchanged after countdown | Image not applied, or identical rebuild | Check upload status; if identical, the binary was byte-for-byte the same |

#### Safety notes

- Modbus is paused while staging; outputs are parked. Do this during a maintenance window.
- There is **no automatic rollback**. A power loss during the bootloader copy requires USB `bossac` or double-tap RESET recovery.
- Keep a known-good `.bin` exported before experimenting (`Sketch → Export compiled Binary`).
- Keep the login password on a trusted VLAN only; HTTP is plaintext.

### `Build-GevinoOta.ps1` parameters

| Flag | Default | Meaning |
| --- | --- | --- |
| *(none)* | — | Fresh `arduino-cli compile --clean` then package; **no upload** |
| `-Upload` | off | Log in and POST the `.ota` to `/update` over Ethernet |
| `-Flash` | off | Write the raw `.bin` straight to a COM port via `bossac` over USB |
| `-Port` | auto-detect | COM port for `-Flash` |
| `-BoardIp` | `192.168.40.79` | Target for `-Upload` and the printed URL |
| `-Password` | `pwd` | Web UI password for `-Upload` |
| `-Binary` | auto | Explicit `.bin`; skips compilation |
| `-Output` | `<binary>.ota` | Package path |
| `-NoRebuild` | off | Skip the `--clean` compile, use existing/auto-detected `.bin` |
| `-Cli` | Arduino IDE bundled CLI | Path to `arduino-cli.exe` |
| `-Fqbn` | `arduino:samd:arduino_zero_native` | Board for the fresh compile |
| `-BuildPath` | `%LOCALAPPDATA%\arduino\sketches\GevinoOtaBuild` | Dedicated build folder |
| `-Bossac` | core bundled tool | Path to `bossac.exe` for `-Flash` |
| `-Version` | `0` | Cosmetic version word in the GEV1 header |
| `-Help` | off | Comment-based help and exit |

`-Flash` is a second, independent delivery path, deliberately **off by default**. It runs:

```text
bossac -i -d --port <COM> -U true -i -e -w -v <raw .bin> -R
```

It writes at flash offset `0x2000` (BOSSA bootloader protected by `BOOTPROT`), needs no Ethernet and no OTA container. Auto-detects `Arduino Zero (COMx)` / `Arduino Zero bootloader (COMx)`; double-tap RESET if neither appears.

Auto-detection order for `-NoRebuild`: `$BuildPath\GevinoModbus_NPN_1.5.ino.bin`, then `*.ino.bin` / `*.bin` in the sketch folder, then `%LOCALAPPDATA%\arduino\sketches\*\GevinoModbus_NPN_1.5.ino.bin`, then any `*.ino.bin` in the cache — newest wins. The `.ota` file is written to the sketch folder as `<binary-name>.ota`. If `-Binary` is given but missing, the script lists the candidates it found instead of failing blindly.

The browser equivalent is the **Maintenance** page (`/update`). Its file picker accepts **either** input:

- a ready **`.ota`** container from `Build-GevinoOta.ps1` → uploaded unchanged, CRC taken from the header;
- a raw Arduino **`.bin`** → the page computes CRC32 in JavaScript, builds the 256-byte `GEV1` header and POSTs the container.

On a successful POST the page starts a **30-second countdown**: it probes `/io/state` every 2 s and reloads as soon as `build=` changes (new firmware detected), otherwise auto-reloads at 0 s. The user can refresh manually at any time. The web session token is RAM-only, so after the reboot expect to land on `/login` and log in again — which is also where the new **Firmware build** stamp confirms the update.

The 30 s value is a conservative window covering: 250 ms reboot delay, BOSSA double-tap wait (~500 ms), `.sketch_boot` CRC check + flash copy of ~90 KB, and USB re-enumeration. `webPrint()` chunking is required here: `WEB_UPDATE_PAGE` is now 4446 bytes, far above the 2048-byte single-write Ethernet cap.

> [!NOTE]
> `EthernetClient::write()` in Ethernet 2.0.x caps a single `socketSend()` at `W5100.SSIZE` (2048 bytes) but returns the full requested length, so `Print::print()` silently truncated `WEB_UPDATE_PAGE` (2782 → now 3400 bytes) mid-JavaScript. All page constants are emitted through `webPrint()` in 512-byte chunks. Without this, the Upload button has no handler and the status stays `Idle`.

During staging the firmware:
- parks all outputs to a known state;
- disconnects all Modbus clients and refuses new ones (`otaMaintenance`);
- streams at most 512 bytes per loop pass;
- aborts on a 5 s stall, on CRC mismatch, or on staging overflow;
- sends the HTTP response, waits 250 ms, then `NVIC_SystemReset()`.

So Modbus is briefly paused for the upload itself, never during normal operation, and the web service still yields to Modbus bytes at all other times.

### Recovery and limits

- Bad/truncated upload → CRC fails → old application continues, header cleared.
- Power loss **during the swap** → app region half-written. The BOSSA bootloader at `0x0000` is intact, so recovery is `bossac` over USB — physical access needed. There is **no automatic rollback**.
- No zip support: no inflater fits comfortably in 32 KB SRAM. Use the raw `.bin` plus the `GEV1` header.
- The upload endpoint requires the session cookie, but there is no TLS, no signed images and no CSRF token. Anyone with the password (or on the same VLAN sniffing it) can flash arbitrary firmware.
- Staging area and config row are outside the app image limit, so an oversized `.bin` is rejected by `Build-GevinoOta.ps1` and by `/update`.

---

## Session lifecycle

```mermaid
stateDiagram-v2
    [*] --> LinkUp
    LinkUp --> Idle: no clients
    Idle --> Active: first client
    Active --> Active: poll / refresh I/O / DHT / params
    Active --> Active: client added or LRU-replaced
    Active --> Active: one client times out, others remain
    Active --> Idle: all clients dropped
    Active --> LinkDown: link lost
    Idle --> LinkDown: link lost
    LinkDown --> LinkUp: link restored + Ethernet re-init
```

### Keep-alive contract

Each client must **write** holding register `0` periodically. Because every master has its own libmodbus context, the server can attribute the write to the sender. The value does not have to change; rewriting the same value still proves that client is alive. Simply reading registers does not satisfy the keep-alive.

A minimal keep-alive is a timestamp or counter written every few seconds:

```text
seq = 0
while connected:
    write_single_register(0, seq & 0xFFFF)
    seq += 1
    sleep(1 second)
```

The firmware:

1. On accept, seeds that slot's `lastKeepAlive` and `lastTraffic` with `millis()`.
2. Parses each request. A write to HR0 through FC6, FC16, FC22 or FC23 resets that slot's keep-alive.
3. Resets that slot's traffic timer on any request.
4. Drops the client when its keep-alive is older than 15 s or its traffic is older than 30 s.

### Drop conditions

| Trigger | What happens |
| --- | --- |
| TCP client disconnected | That slot is closed and freed |
| No HR0 write from that client for more than 15 s | That client is dropped |
| No Modbus request from that client for more than 30 s | That client is dropped |
| New client arrives with all slots full | The least-recently-active session is replaced |
| Ethernet link lost | All Modbus and web sessions are dropped; link init is retried |

Only actual Modbus requests update the traffic timer. TCP acknowledgements and an open socket do not.

### What is reset per session

On accept, per slot:

- `lastKeepAlive` ← `millis()`;
- `lastTraffic` ← `millis()`;
- the slot's libmodbus context is attached to the new `EthernetClient`.

When the **first** client arrives after an idle period, the sketch also resets:

- `curCycleStep` ← `0`;
- `dhtPhase` ← `DHT_IDLE`;
- `dhtDue` ← `false`.

Additional clients do not reset the sensor cadence.

On drop:

- that slot's TCP client is stopped;
- the slot is marked free;
- DHT state is reset only when the last client leaves.

**Not reset:** the Modbus register mapping. Coils, holding registers, input registers and discrete inputs persist across client sessions until the board reboots. A new client inherits the previous clients' coil and holding-register values.

> [!WARNING]
> Dropping a session does **not** drive outputs to a safe state. The physical outputs hold their last value after a keep-alive loss, link loss or client disconnect. Use external fail-safe wiring or a supervisory controller if that matters.

### Multiple Modbus clients

`ModbusTCPMultiServer` (in `modbus_tcp_multi_server.h`) adds real multi-client service without duplicating the register map:

- `MODBUS_MAX_CLIENTS` defaults to **2** and is compile-time configurable (define it before including the header, or edit the header).
- Each slot owns one `EthernetClient` and one small libmodbus context.
- All slots share the single `modbus_mapping_t` inherited from `ModbusServer`.
- `poll()` services up to `MODBUS_MAX_FRAMES_PER_SLOT` (default 4) complete requests per client per loop, in slot order.
- Each slot has its own 260-byte receive buffer. `poll()` drains the socket, assembles MBAP frames by their length field, and passes only complete frames to `modbus_reply()`. Fragmented frames wait; pipelined frames are served up to `MODBUS_MAX_FRAMES_PER_SLOT` (default 4) per pass. A partial frame older than 250 ms is discarded to resync rather than stalling the loop.
- `server.accept()` is used instead of `server.available()`. In the Arduino Ethernet library, `available()` returns **any** established socket with pending bytes, not just new connections. Using it made the firmware accept the same live client repeatedly into a second slot, then LRU-drop the original session — that was the continuous disconnect/reconnect loop. `accept()` clears `server_port[i]` so a socket is handed over once.
- `EthernetClient::stop()` can block up to 1 s waiting for a graceful FIN. Accepted Modbus/web clients call `setConnectionTimeout(10)` so a drop cannot stall the Modbus loop for a second.
- A write from one master is immediately visible to the others: shared state, last write wins.
- When every slot is busy, a new connection replaces the least-recently-active session.
- Keep-alive and idle timeouts are tracked per slot.
- **Per-request floor:** `MODBUS_MIN_REQUEST_INTERVAL_MS` (default **100 ms**) is the minimum interval between two *identical* requests — same function code, start address and quantity — from the same slot. A master hammering one register at 1 ms gets one answer per interval; the extra frames are consumed and **skipped** (no response, no queue, stream stays aligned). Different registers are not throttled, so a normal poll burst of DI/coil/IR reads is unaffected.

This is intentionally not per-client isolation. There is no unit-id routing, no per-master register table and no transaction lock. Because the loop is cooperative, only one request is processed at a time, so shared-register updates cannot interleave mid-request.

Costs and limits:

- Each slot costs an Ethernet socket and a small libmodbus context.
- The default 2 slots plus the Modbus listener and web listener already fill 4-socket hardware.
- Raising `MODBUS_MAX_CLIENTS` needs spare sockets and a little more RAM.
- A flooding master gets at most `MODBUS_MAX_FRAMES_PER_SLOT` frames processed per pass, so the others still make progress.
- Skipped frames are **dropped, not delayed**. A strict request/response client cannot flood in the first place; a pipelining client that ignores the floor will see timeouts on its excess requests. That is intentional: protecting the device takes priority over a misconfigured poller.
- `/io/state` exposes `s0`, `s1` (skipped counts) and `rate=<ms>` for diagnostics.

Tuning the floor:

```cpp
// compile time (e.g. arduino-cli --build-property)
-DMODBUS_MIN_REQUEST_INTERVAL_MS=250

// runtime, from firmware code (e.g. future holding-register handler)
modbusTCPServer.setMinRequestIntervalMs(250);
```

There is no HR register wired to it yet — `setMinRequestIntervalMs()` is the extension point for making it firmware-changeable without redesigning the server.

The web UI is a separate HTTP path, not a Modbus client.

---

## DHT22 pipeline

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Pending: cycle trigger + no pending Modbus bytes
    Pending --> Pending: elapsed < 250 ms
    Pending --> Pending: Modbus bytes arrived (restart settle timer)
    Pending --> Idle: read OK → IR0 / IR1 updated
    Pending --> Idle: read failed (NaN) → keep old registers
```

The DHT path is a small state machine:

1. Every `readDhtSensorEach` cycles, `dhtDue` is set.
2. If the phase is `IDLE` and no Modbus bytes are pending, `startDhtRead()` sets `DHT_PENDING` and records `dhtRequestMs`.
3. `serviceDhtRead()` waits at least **250 ms** for the DHT22 conversion.
4. If Modbus bytes arrive from any client while waiting, the settle timer restarts, so Modbus traffic has priority.
5. When ready, `readHumidity()` and `readTemperature()` are called.
6. Valid values are written to input registers `0` and `1`; invalid values are discarded.

Important details:

- The DHT interval is **loop cycles**, not milliseconds. Changing HR1 or the amount of work per loop changes the wall-clock sensor period.
- An initial DHT sample is taken in `setup()` before any Modbus client; the cycle-based schedule skips cycle `0`, so a reconnect does not immediately inject a blocking read.
- If either read returns `NaN`, the firmware clears `dhtDue`, logs only when serial logging is enabled, and keeps the previous register values. There is no error register.
- Input register `2` is reserved. The heat-index write is commented out.
- The actual DHT library read is synchronous and can take hundreds of milliseconds (the datasheet allows up to ~2 s). Modbus responses wait during that time.
- Continuous Modbus traffic can postpone the DHT indefinitely because each pending byte restarts the 250 ms settle timer.
- Web-requested DHT reads are stricter: they run only when `clientCount() == 0`, at most once per 2 s. A web monitor therefore cannot add a blocking DHT read to an active Modbus session. A conversion already in progress can still delay acceptance of a brand-new Modbus connection by up to one DHT read.
- Sensor presence on the web page is inferred from the last read (`OK`, `failed`, or `unknown`), not from a hardware ID.

---

## Timing model

| Constant | Value | Scope |
| --- | ---: | --- |
| `keepAliveTimeoutMs` | 15,000 ms | Wall clock, per Modbus client |
| `noTrafficTimeoutMs` | 30,000 ms | Wall clock, per Modbus client |
| `linkRetryMs` | 30,000 ms | Wall clock |
| DHT settle before read | 250 ms | Wall clock |
| HTTP request-line timeout | 1,000 ms | Wall clock, web service |
| Web listening-socket poll | 50 ms | Wall clock, web service |
| Web polling interval (JS) | 1,000 ms default, 100 ms floor | Opt-in, selectable, can be stopped |
| Web DHT minimum interval | 2,000 ms | Wall clock, web DHT reads only |
| Web DHT monitor/query timeout | 5,000 ms | Wall clock, stops monitor after tab closes and expires a blocked query |
| Ethernet reset pulse | 300 ms low + 300 ms high | Wall clock, setup only |
| `readDhtSensorEach` | 10,000 cycles | Cycle counter |
| `readEventualNewParamsEach` | 10,000 cycles | Cycle counter |
| `delayBetweenOps` | 5 ms | Per delay call |
| Serial baud | 9,600 | SerialUSB |

There are effectively two clocks:

- **Wall clock** guards (`millis()`): per-client keep-alive, per-client no-traffic timeout, link retry, DHT settle, web request timeout.
- **Loop-cycle** cadence (`curCycleStep`): DHT trigger and parameter refresh.

At the default 5 ms delay, a normal client-connected loop performs five delay calls (poll, coils, inputs, DHT service, end of loop), i.e. roughly 25 ms of deliberate delay per pass plus execution and any DHT read time. That makes 10,000 cycles a matter of **minutes**, not seconds. The exact wall-clock interval depends on `delayBetweenOps`, DHT blocking and Modbus work.

`curCycleStep` is an `unsigned int` and is reset at `UINT_MAX - 1` to avoid overflow in the modulo comparisons. It also resets when the first client arrives after an idle period.

The web UI is deliberately lower priority than Modbus. `serviceWeb()` returns immediately while any Modbus client has bytes pending, checks the listening socket at most every 50 ms, and serves one HTTP request at a time. Rendering a page performs an on-demand I/O refresh; a slow HTTP client can extend a pass, but the page is kept small and polling is opt-in (default 1 s, 100 ms floor).

---

## Source layout

The Arduino IDE compiles every `.ino`, `.cpp` and `.c` file in the sketch folder. **Only one `.ino` is used** (as the entry point); all other logic is in `.cpp` modules so the Arduino preprocessor's alphabetical concatenation and prototype injection cannot cause surprises. `project.h` is the single umbrella header; `globals.cpp` owns all shared state.

```text
GevinoModbus_NPN_1.5/
├── GevinoModbus_NPN_1.5.ino      # entry point: setup() + loop() only (~125 lines)
├── project.h                     # umbrella header: includes, externs, all prototypes
├── globals.cpp                   # single definition point for shared state
├── network.cpp                   # serviceLink(), OpenEthernet(), SetUpModbusServer()
├── board_io.cpp                  # updateCoil(), syncOutputStatesFromCoils(), updateDiscreteInput()
├── web_http.cpp                  # HTTP state machine, auth, pages, endpoints, OTA upload
├── dht_monitor.cpp               # DHT22 state machine + web-driven sensor reads
├── runtime_params.cpp            # SetFirmwareParams() (HR1..HR5)
├── web_pages.h                   # static HTML/CSS/JS page assets (raw string literals)
├── gevino_ota.h                  # flash layout, CRC32, .ramfunc NVM writer, OTA state
├── modbus_tcp_multi_server.h     # multi-client Modbus TCP server (header-only)
├── gevino_opto_npn_io.h          # NPN v1.5 pin aliases + macros + declarations only
├── gevino_opto_npn_io.cpp        # gevino_io_setup(), testLeds() (one definition each)
├── ota_bootloader/
│   ├── gevino_ota_boot.c         # standalone second-stage bootloader source
│   ├── boot.ld                   # linker script (0x2000, 16 KB, .ramfunc)
│   ├── Build-Bootloader.ps1      # builds it and emits both headers below
│   ├── gevino_ota_status.h       # generated: GEVINO_OTA_SBOOT_AVAILABLE flag
│   └── gevino_sboot.h            # generated 16 KB array (included in globals.cpp ONLY)
├── tools/
│   ├── Build-GevinoOta.ps1       # packs .ota container, optional HTTP push
│   ├── Build-GevinoOta.bat       # .bat wrapper
│   ├── Find-Gevino.ps1           # LAN scanner using GET /api/info
│   ├── Find-Gevino.bat           # .bat wrapper
│   └── Recover-GevinoUsb.ps1     # rescue a board with Code 43 / dead native USB
├── README.md
└── libraries/                    # vendored Arduino libraries
```

| File | Responsibility |
| --- | --- |
| `GevinoModbus_NPN_1.5.ino` | `setup()` and `loop()` only: boot order, accept loop, scheduler, OTA reboot |
| `project.h` / `globals.cpp` | Shared declarations/definitions; keeps module boundaries explicit |
| `network.cpp` | Link supervision, Ethernet init, Modbus register-map configuration |
| `board_io.cpp` | Physical output/input refresh and `outputStates[]` cache |
| `web_http.cpp` | Header/body parsing, cookie auth, all HTTP endpoints, OTA streaming |
| `dht_monitor.cpp` | Non-blocking DHT scheduling, last-value cache, `/dht/state` |
| `runtime_params.cpp` | Firmware parameter refresh from holding registers |
| `web_pages.h` | Static HTML/CSS/JS as C++ raw string literals |
| `gevino_ota.h` | OTA constants, CRC32, RAM-resident flash writer, config/password helpers |
| `modbus_tcp_multi_server.h` | Per-slot libmodbus contexts, MBAP assembler, shared mapping, LRU replacement |
| `gevino_opto_npn_io.cpp` | Implementation of `gevino_io_setup()` and `testLeds()`; the header is macros + declarations only (ODR-safe across modules) |
| `ota_bootloader/` | Second-stage bootloader project, generated image and availability flag |
| `tools/` | Host-side packaging/upload scripts |
| `libraries/*` | Vendored ArduinoModbus `1.0.9`, ArduinoRS485 `1.1.0`, DHT `1.4.6`, Adafruit Unified Sensor `1.1.14` |

To add a feature, put its logic in the matching `.cpp`, declare its entry point in `project.h`, and add any shared state to `globals.cpp`. Keep `setup()`/`loop()` as orchestration only.

---

## Libraries and toolchain

| Dependency | Version | Role | Notes |
| --- | ---: | --- | --- |
| Arduino core | Target-specific | `SerialUSB`, `millis`, `delay`, `pinMode`, `digitalRead/Write`, `INPUT_PULLUP` | Must provide `SerialUSB` and the pin aliases used by the header |
| Ethernet | Not vendored | TCP/IP stack and `EthernetServer` / `EthernetClient` | Install a version compatible with the board core |
| ArduinoModbus | 1.0.9 | Modbus server base class and register mapping | Bundles libmodbus; depends on ArduinoRS485 |
| libmodbus | Bundled with ArduinoModbus | Per-client Modbus TCP contexts | Used directly by `modbus_tcp_multi_server.h` |
| ArduinoRS485 | 1.1.1 | Build dependency of ArduinoModbus | Included but not used for the application transport |
| DHT sensor library | 1.4.7 | DHT22 humidity/temperature | Adafruit |
| Adafruit Unified Sensor | 1.1.15 | Sensor abstraction required by DHT library | Adafruit |
| SPI | 1.0 | Ethernet/W5500 transport | From the SAMD core |

The `libraries/` folder contains older vendored snapshots (ArduinoModbus `1.0.9`, ArduinoRS485 `1.1.0`, DHT `1.4.6`, Adafruit Unified Sensor `1.1.14`). The versions above are the ones actually resolved by the Arduino IDE from `Documents\Arduino\libraries` and `%LOCALAPPDATA%\Arduino15\libraries`. Core: `arduino:samd 1.8.14`.
| `limits.h` | Toolchain | `UINT_MAX` for cycle overflow guard | Standard C header |
| `string.h` / `stdlib.h` | Toolchain | HTTP request parsing (`strstr`, `strcmp`, `atoi`) | Standard C headers |
| `math.h` | Toolchain | `NAN` / `isnan` for DHT values | Standard C header |

The sketch is C++ compiled by the Arduino toolchain. There is no `platformio.ini`, `CMakeLists.txt` or other build manifest in this folder.

### Verified build

Compiled with the Arduino IDE's bundled CLI on this machine:

```powershell
$cli = "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
& $cli compile --fqbn arduino:samd:arduino_zero_native `
    --libraries "$env:LOCALAPPDATA\Arduino15\libraries" .
```

Current (OTA enabled + build stamp + reboot countdown + CRLF-safe polling + `/api/info` + pure-UDP boot-window discovery): **94,304 bytes (35%) flash**, **6,200 bytes (18%) RAM**, `exception_table` at `0x6000`. With OTA disabled it was 70,096 bytes (26%) and `exception_table` at `0x2000`. Symbol layout confirmed with `arm-none-eabi-nm` / `objdump`:

```text
0x00002000  gevinoSboot      (.sketch_boot image)
0x00006000  exception_table  (application vector table)
0x00017638  __etext          (end of .text, below the 0x20000 staging area)
```

The bootloader ELF has `.vectors` at `0x2000`, `Reset_Handler` at `0x2008`, `.ramfunc` VMA `0x20000000` (SRAM) with LMA `0x2034`.

> [!NOTE]
> If the IDE reports `can't create ... DHT.cpp.o: No such file or directory`, its per-sketch build cache is stale (often after a CLI build in parallel). Delete `%LOCALAPPDATA%\arduino\sketches\<sketch-hash>` and compile again; the IDE recreates it.

---

## Recovery: dead native USB (Code 43)

> [!CAUTION]
> This happened once with an early `.sketch_boot` build (missing `SCB->VTOR` rebase). The fix is in place, but keep this verified recovery procedure handy whenever flashing a new first-stage bootloader.

### Symptoms

- Device Manager: `Unknown USB Device (Device Descriptor Request Failed)` under *Universal Serial Bus controllers*, with a yellow warning icon.
- Windows: *"Windows has stopped this device because it has reported problems. (Code 43)"*, *"A request for the USB device descriptor failed."*
- No `Arduino Zero (COMx)` port, so the IDE cannot upload.
- Other Gevino boards on the same PC still enumerate normally → not a driver or Windows problem.

### Why it happens

The flashed image put a second-stage bootloader at `0x2000` that hangs before the SAMD21's native USB is initialised. BOSSA jumps there on power-up, so Windows sees `VID_0000&PID_0002` and cannot read the USB descriptor. The 8 KB BOSSA bootloader at `0x0000` is **untouched** and contains a 500 ms double-tap RESET window (`BOOT_DOUBLE_TAP_DATA = 0x07738135` in `bootloaders/zero/main.c` of the SAMD core), so no external programmer is needed.

### Verified recovery steps

1. **Double-tap RESET** on the affected board — press the reset button twice within ~500 ms.
2. Device Manager should now show **`Arduino Zero bootloader (COM4)`** (`VID_2341&PID_004D`) under *Ports (COM & LPT)*. The `Unknown USB Device` error entry disappears or becomes harmless.
3. Flash the **safe** sketch (the current repo state, with `GEVINO_OTA_SBOOT_AVAILABLE 0`):
   - easiest: run the recovery script
   - or: Arduino IDE → select the `Arduino Zero bootloader` COM port → Upload.
4. The board resets itself (`-R`) and re-enumerates as **`Arduino Zero (COMx)`** (`VID_2341&PID_804D`). The normal port is back.

```powershell
# From the sketch folder. Double-tap RESET first.
powershell -ExecutionPolicy Bypass -File tools\Recover-GevinoUsb.ps1

# Or with explicit binary / port:
powershell -ExecutionPolicy Bypass -File tools\Recover-GevinoUsb.ps1 `
    -Binary "C:\path\GevinoModbus_NPN_1.5.ino.bin" -Port COM4
```

The script defaults to the safe binary in the Arduino IDE build cache (`%LOCALAPPDATA%\arduino\sketches\<hash>\GevinoModbus_NPN_1.5.ino.bin`), waits up to 60 s for the bootloader port, then runs:

```text
bossac -i -d --port <COM> -U true -i -e -w -v <binary> -R
```

`-e` erases the application region only; the BOSSA bootloader is protected by the `BOOTPROT` fuse.

### If the bootloader COM port never appears

Escalate in this order:

1. **Unplug and replug USB**, then double-tap RESET again. A fresh power-on reset clears the double-tap word (`PM->RCAUSE.bit.POR` in the bootloader).
2. **Use the other USB connector** (Programming Port): Tools → Board → `Arduino Zero (Programming Port)`. That path uses EDBG/openocd (`VID_03EB&PID_2157`), independent of native USB. Tools → Burn Bootloader restores `bootloaders/zero/samd21_sam_ba.bin` from the SAMD core.
3. **SWD debugger** (Atmel-ICE / J-Link) with openocd to reflash bootloader and application.

Windows-side cleanup — uninstalling the `Error` device, removing phantom `Arduino Zero (COM3/5/6)` entries — is optional and will **not** fix a hung MCU on its own.

### Prevention

- Keep `ota_bootloader/gevino_sboot.h` as the safe placeholder and `GEVINO_OTA_SBOOT_AVAILABLE` at `0` unless you have an SWD programmer connected and have validated the second-stage bootloader on hardware.
- Never flash an unvalidated first-stage bootloader to the only board you have.
- A known-good `.bin` should be exported before experimenting (`Sketch → Export compiled Binary`), so recovery always has a safe payload.
- Prefer the PC-side `bossac` updater agent over board-side OTA if you cannot afford a physical recovery visit.

---

## Build, flash and bring-up

### Prerequisites

- An Arduino-compatible board core that provides `SerialUSB` and the pins referenced in `gevino_opto_npn_io.h`.
- The Ethernet library for that board.
- The vendored libraries installed into the Arduino libraries directory (or otherwise made visible to the build).
- A GEVINO Opto NPN v1.5 board, Ethernet connection and a Modbus TCP client.
- A browser on the same network if you want to use the web UI.
- A unique MAC address and a free IP address on the target network.

> [!IMPORTANT]
> The sketch ships with a placeholder MAC (`DE:AD:BE:EF:FE:ED`) and a fixed IP (`192.168.40.79` in the current build). Edit both in `globals.cpp` before deploying more than one board. MAC is kept static by design.

### Compile and upload

With the Arduino IDE:

1. Open `GevinoModbus_NPN_1.5.ino`. Keep the folder name matching the sketch name.
2. Confirm the IDE shows all `.cpp`/`.h` files as tabs (they are compiled automatically).
3. Select the board and port.
4. Install `Ethernet` and the vendored libraries if they are not already available.
5. Compile and upload.

For OTA, run `ota_bootloader/Build-Bootloader.ps1` first so `gevino_sboot.h` contains the real bootloader image; then flash this sketch over USB one final time. See [Update workflow](#update-workflow).

With `arduino-cli`, substitute your board FQBN and port:

```powershell
arduino-cli compile --fqbn <board-fqbn> .
arduino-cli upload --fqbn <board-fqbn> --port <serial-port> .
```

The board and FQBN are intentionally left as placeholders: the source does not declare an MCU, and the correct core depends on the actual GEVINO hardware revision.

### First boot

1. Connect Ethernet.
2. Open SerialUSB at `9600` baud if you want startup output. Normal operation logs nothing unless HR5 enables logging or a fatal init error occurs.
3. Confirm the board answers on `192.168.40.79` (or your configured address).
4. Open `http://192.168.40.79/` in a browser; log in with `pwd`, then check the I/O page.
5. With no Modbus client connected, open `/dht` and use Get now to check sensor presence and values.
6. Connect a Modbus TCP client to port `502`.
7. Read 12 discrete inputs, 6 coils, 3 input registers and 6 holding registers to verify the mapping.
8. Write a coil and observe the corresponding output.
9. Start writing HR0 well inside the 15 s window (the value may repeat).

### Client checklist

- [ ] Use Modbus TCP, not Modbus RTU.
- [ ] Connect to the board IP and port `502`.
- [ ] Treat addresses as zero-based.
- [ ] Write HR0 at least every 15 s; the value may repeat.
- [ ] Expect up to 2 Modbus clients sharing one table; a third connection replaces the least-recently-active one.
- [ ] Do not rely on outputs turning off when the link drops.
- [ ] Re-read all registers after reconnect; the table persists across sessions.
- [ ] For local control, open `http://<board-ip>/`, log in with `pwd` (or your changed password); GET/Toggle use the same register table that Modbus reads.
- [ ] Change the default password at `/update` after the first login.
- [ ] Web polling is off by default; use Start/Stop polling if needed. The default is 1 s; 100 ms is the floor, not a recommended production setting.
- [ ] For OTA, use `tools/Build-GevinoOta.ps1` (or the Maintenance page). Modbus is paused only while the image is staged.
- [ ] For web DHT reads, use `/dht` while no Modbus client is connected; polling runs at 1 s and reads the sensor at most every 2 s.
- [ ] If you need serial logs, write HR5 = `1` and allow for the lazy parameter refresh.

### Decoding values

```text
humidity_percent = IR0 / 100.0

temperature_raw  = (int16_t)IR1      # signed 16-bit
temperature_c    = temperature_raw / 100.0
```

Example: `IR0 = 4825` → `48.25 %`; `IR1 = 2367` → `23.67 °C`; `IR1 = 65036` → `−5.00 °C`.

---

## Troubleshooting

| Symptom | Likely cause | What to check |
| --- | --- | --- |
| Cannot ping the board | Wrong IP/subnet, duplicate IP, link down, MAC conflict | Verify `ip[]`, network mask/gateway, cable and switch; ensure MACs are unique |
| TCP connects but drops after ~15 s | Client has not written HR0 | Write HR0 at least every 15 s |
| TCP connects but drops after ~30 s | No Modbus requests are being handled | Check the client actually polls/writes, not just holds the socket open |
| A third client replaces one of two | Expected LRU policy | `MODBUS_MAX_CLIENTS` is 2 by default |
| A second client cannot connect | No free Ethernet socket | On 4-socket hardware the web listener may already consume one; close web sessions, lower `MODBUS_MAX_CLIENTS`, or omit the web UI |
| Web page does not load | Port 80 blocked, no free Ethernet socket, wrong IP or a stuck HTTP request | Check firewall/VLAN and board IP; close idle connections; remember only one HTTP request is served at a time |
| Web page lags or times out under Modbus load | Intentional priority: HTTP pauses while Modbus bytes are pending | Stop web polling or accept the lag |
| DHT page shows `--` | No successful read yet, or sensor absent/failed | Use Get now with no Modbus client connected; check DHT wiring on pin 20 |
| DHT page does not update while Modbus is connected | Intentional: web DHT reads are deferred during Modbus sessions | Disconnect the Modbus master or use the Modbus DHT register path |
| Two browser tabs fight over the page | Single web user: the newest connection wins | Stop polling in one tab |
| Connection drops every ~1.2 s regardless of `PollingFreq` | Old firmware used `server.available()`, re-accepting the same live socket into a second slot and LRU-dropping the original | Flash the fixed firmware (`server.accept()` + per-slot MBAP assembler + 10 ms close timeout) |
| A poller sending the same request at 1 ms sees timeouts | Intentional 100 ms floor on identical requests; excess frames are skipped | Raise the poller interval, or change `MODBUS_MIN_REQUEST_INTERVAL_MS` / `setMinRequestIntervalMs()` |
| `s0`/`s1` grow in `/io/state` | Count of rate-limited requests per slot | Informational; indicates a misconfigured or flooding master |
| Web Toggle does nothing | Invalid output index, coil not mapped, or output hardware issue | Use the OUT1..OUT6 Toggle links; read the coil over Modbus; check `OutN` mapping |
| GUI shows OFF while the output is ON after polling starts | Older builds bound `oN` to pad readback, or `parse()` did not trim CRLF so `'1\r' !== '1'` → every polled value became OFF | Flash the current build (`oN` from coil table, `line.trim()` in both `parse()` and `parseDht()`) |
| `pN` differs from `oN` | NPN / active-low / externally loaded output stage | Normal: `pN` is a pad-level diagnostic, `oN` is the command |
| Web request hangs or times out | Slow HTTP client, or no free Ethernet socket for a new connection | Wait for the 1 s request timeout; close the old tab; reset if needed |
| Output does not change | No Modbus client or web action, wrong output index, pin mapping, or hardware fault | Confirm a Modbus client or web action is active; check `OUTn` mapping and `outputStates[]` |
| Input reads inverted | Active-low input convention | `1` means the opto input is asserted (pin low) |
| IR0/IR1 stay at `0` or old values | DHT absent/failed, no Modbus client and no web DHT request, or read postponed | Check DHT wiring on pin 20; use `/dht` Get now with no Modbus client; enable serial logs |
| Temperature looks like a huge positive number | IR1 is a signed value in a `uint16_t` | Cast to `int16_t` before dividing by 100 |
| DHT updates are very slow | Interval is 10,000 **cycles**, not milliseconds | Reduce HR2 or `delayBetweenOps`, understanding the trade-offs |
| HR changes seem ignored | Parameters refresh only every 10,000 cycles by default | Wait for the refresh or adjust HR3/compiled defaults |
| HR5 = 1 produces no logs | Logging is applied lazily; or no USB host | Wait for the parameter refresh; check SerialUSB connection |
| Board hangs at boot | No Ethernet hardware or Modbus server init failed | Check the Ethernet shield and serial fatal message |
| Windows shows `Unknown USB Device (Device Descriptor Request Failed)` / Code 43, no COM port | Bad code at `0x2000` hangs before native USB init | Follow [Recovery: dead native USB (Code 43)](#recovery-dead-native-usb-code-43): double-tap RESET, then flash a safe binary |
| Serial is silent | Logging is off by default | Set HR5 = 1 or change `isCanDoSerialLog` at compile time |
| Config disappears after reboot | No persistence | Expected for holding registers; the web password hash is persisted |
| Login always redirects to `/login` | Wrong password, or session token lost after reboot | Use `pwd` (or your changed password); log in again after every restart |
| Changed password reverted to `pwd` | The board was flashed over USB with `bossac -e` | Expected: a full USB erase wipes the config row; OTA updates keep it |
| Maintenance page says "Firmware OTA is disabled" / `POST /update` returns 503 | `gevino_sboot.h` is still the placeholder | Run `ota_bootloader/Build-Bootloader.ps1` and flash once over USB (only with SWD/double-tap recovery available) |
| Clicking "Upload & apply" does nothing, status stays `Idle` | Old firmware truncated the 2048+ byte HTML page, so `upload()` never existed (or OTA disabled / wrong password) | Flash the current build (`webPrint()` chunking); check the Maintenance page banner; log in with the current password |
| Selected a `.ota` and got a bad result | Older page JS wrapped it in a second `GEV1` header | Current page detects the `GEV1` magic and uploads the container unchanged; recompile/reflash |
| Upload returns 413 / 408 / 400 | Image too large, 5 s stall, or CRC mismatch | Rebuild with `Build-GevinoOta.ps1`; check `Content-Length` and the `?crc=` value |
| Board does not boot after OTA | Power loss during the swap, or a bad image | BOSSA bootloader is intact; recover with `bossac` over USB |
| RS-485 does not work | No RS-485 transport is implemented | Use Modbus TCP over Ethernet |
| SD card does not work | No SD support in the sketch | `SD_CS` is only a pin definition; OTA uses internal flash |

---

## Security and deployment

Modbus TCP has no authentication, authorization or encryption: anyone who can reach port `502` can read inputs, write coils and change the runtime parameters. The web UI adds a **minimal static-password barrier** on port `80`, but HTTP is still plaintext.

- **Never expose ports `502` or `80` to the Internet.** Put the board on an isolated OT VLAN or a network with strict allow-listing.
- **The login is not real security.** Plaintext HTTP, 32-bit FNV-1a password hash, RAM session cookie, no CSRF protection, no rate limiting. Change the default `pwd` immediately.
- **OTA is the highest-risk endpoint.** `/update` requires the cookie, but there are no signed images; anyone with the password can flash arbitrary firmware.
- **The web UI changes outputs through `GET` links.** A malicious page on the same network could trigger a coil change.
- **Assume any reachable Modbus client can replace a session when slots are full** by opening a new TCP connection.
- **All Modbus clients share one register table.** There is no per-master isolation: one client can overwrite another's coils or holding registers.
- **Assume any reachable client can write outputs.** There are no interlocks in firmware.
- **HR1 can be used to degrade the loop.** The firmware only checks `> 0`; it does not clamp the delay.
- **HR5 can enable serial logging.** On a board without a USB host, that can block the loop.
- **Outputs retain state on communication loss.** Use external safety relays, interlocks or a watchdog controller where failure matters.
- **There is no firmware watchdog.** A hung loop leaves outputs at their last state.
- **MAC and IP are placeholders.** Duplicate addresses can disrupt the whole network segment.
- **The DHT and Modbus registers are not safety-rated.** Do not use them for safety functions.

A reasonable deployment baseline: unique MAC/IP per board, dedicated VLAN, firewall rules that allow only the intended Modbus masters and web operator, external output supervision, and a documented recovery procedure for reflashing.

---

## Known quirks and limitations

- **I/O refresh is on demand.** With no Modbus client and no web request, there is no coil refresh, input sampling or DHT read. A web page render samples inputs/outputs; `/set` applies a coil immediately.
- **The web UI is minimal and lightly protected.** One HTTP request at a time, static password + cookie, `GET` changes outputs, polling is opt-in (default 1 s, 100 ms floor), no CSRF protection and no TLS.
- **Password hash is persistent, session is not.** Changing the password writes the last flash row; rebooting/OTA keeps it, but the cookie token is lost, so a new login is needed after every restart.
- **The web UI is single-user.** A new browser connection takes the web slot from the previous request; with two polling tabs they take turns.
- **Web polling is client-side JavaScript.** Closing the page stops I/O polling immediately; the DHT monitor also stops server-side after 5 s without web requests.
- **The polling floor is 100 ms.** 1 ms polling is not feasible over HTTP; the page clamps the interval to 100 ms and skips overlapping requests.
- **Read-only polling does not touch outputs.** `/io/state` samples physical inputs (`iN`) and the commanded coil table (`oN`), never the physical pad as the displayed output state. Only `updateCoil()`, Modbus writes, Toggle, and `/set` change outputs; `syncOutputStatesFromCoils()` only refreshes the display cache from the coil table.
- **Toggle flips the commanded state.** It reads `coilRead(index)`, writes the inverse, then calls `updateCoil()`. An external Modbus write lands in the coil table and is applied by `updateCoil()` on the next loop pass (~25 ms), so the GUI reflects it without flicker.
- **Why outputs flickered with polling (two independent bugs):**
  1. `outputStates[]` had two writers — `updateCoil()` (command) and `syncOutputStatesFromPins()` (physical pad via `digitalRead()`). On SAMD21, `digitalRead()` reads `PORT.IN` (actual pad level, not `OUT`), which can differ from the command for NPN / active-low / loaded outputs. The coil table is now the single source of truth; pad level is `pN` diagnostics only.
  2. `Print::println()` on the SAMD core emits **CRLF**, and the browser `parse()` split only on `\n`, leaving a trailing `\r`. `'1\r' === '1'` is false, so **every** polled value was rendered OFF — including the raw `/toggle` response, which made a physical ON output look OFF immediately after toggling. Both `parse()` (I/O page) and `parseDht()` (DHT page) now call `line.trim()` per line.
- External Modbus coil writes are authoritative: `modbus_reply()` updates the coil table, `updateCoil()` applies it to the pin and refreshes `outputStates[]` on the next loop pass (~25 ms), so polling sees the change without flicker.
- **HTTP handling is intentionally shallow.** It parses the request line plus `Cookie:`/`Content-Length:` headers, supports `GET` and small `POST` forms, streams the OTA body, and closes the connection after one response. No chunked encoding, no multipart, no keep-alive.
- **The web UI is secondary.** It does no HTTP work while Modbus bytes are pending, polls its listening socket at most every 50 ms and drops a half-read request after 1 s. A slow HTTP client can still extend a pass while its page is being written.
- **Web DHT reads are deferred.** The `/dht` page reads the sensor only when no Modbus client is connected, at most once per 2 s. Presence is inferred from the last read, not detected electrically. The monitor stops when leaving the page or after 5 s without web requests; a pending query expires after 5 s.
- **The web UI consumes an Ethernet socket.** It can compete with Modbus clients on socket-limited hardware.
- **No output safe-state.** Dropping a session stops that TCP client; outputs stay latched.
- **Register state survives reconnects.** A new client inherits coils, holding registers and sensor values from the previous clients.
- **Keep-alive is per client, not value-change based.** Any HR0 write from a client resets its timer, even if the value repeats.
- **A read-only client still needs to write HR0.** It is dropped after 15 s even if it keeps reading.
- **DHT scheduling is cycle-based.** The wall-clock period depends on `delayBetweenOps` and loop work.
- **The DHT read itself is blocking.** Only the 250 ms settle wait is deferred.
- **DHT reads can starve.** Continuous Modbus traffic restarts the settle timer.
- **DHT failures are silent in the register map.** Old values remain; no error bit is exposed.
- **IR2 is allocated but unused.** It always reads `0`.
- **Negative temperatures require signed interpretation.** The register is written through `uint16_t`.
- **HR1..HR5 are applied lazily.** With defaults, the first refresh is after 10,000 cycles.
- **HR4 is deprecated.** It no longer affects connection lifetime.
- **Modbus register state is RAM-only.** Reboot clears coils/holding/input registers; only the web password hash persists in flash.
- **No debouncing or filtering of digital inputs.** Each loop samples the raw pin.
- **`testLeds()` is a bench helper, not production code.** It reconfigures inputs as outputs and uses pin `1` for RS-485.
- **The header's `set_ETH_RES` / `res_ETH_RES` macros target `Rs485_TxEn`, not `ETH_RES`.** They are unused; setup writes `ETH_RES` directly.
- **`SD_CS` is unused.** There is no SD card implementation.
- **RS-485 is unused.** ArduinoRS485 is present only because ArduinoModbus depends on it.
- **MAC is not unique by default.** Change it per board.
- **Static IP only.** No DHCP, DNS or mDNS. `Ethernet.begin(mac, ip)` is called with only MAC and IP; the gateway/subnet lines are commented out.
- **Link status is treated optimistically.** `Ethernet.linkStatus() != LinkOFF` means `LinkON` and `Unknown` both count as “up”.
- **Multi-client is shared-state, not isolated.** `MODBUS_MAX_CLIENTS` is 2 by default; all clients see one coil/holding map, and a full server replaces the least-recently-active session. There is no connection queue and no per-master table.
- **Never use `server.available()` for accepting new sessions.** In this Ethernet library it returns any established socket with pending bytes. That is fine for polling a known client, wrong for accepting new ones; it caused the ~1.2 s disconnect/reconnect loop before `server.accept()` was adopted.
- **No watchdog, TLS or signed firmware.** OTA authenticity rests on the network and the static password only.
- **OTA has no automatic rollback.** A power loss during the swap requires USB `bossac` recovery; see [Recovery and limits](#recovery-and-limits).
- **`/update` is disabled until `ota_bootloader/Build-Bootloader.ps1` has generated `gevino_sboot.h`.**
- **Configure calls are not checked for allocation failure.** Very low memory could leave a partial mapping.

---

## Extending the firmware

Useful directions if this firmware becomes a product platform:

1. **Add a safe-state policy.** On client loss, drive outputs to configured safe values instead of leaving them latched.
2. **Add persistence.** Store HR1..HR5 and maybe coil safe states in EEPROM/flash, with explicit commit semantics.
3. **Add a hardware watchdog.** Reset on a stuck loop or blocked Ethernet stack.
4. **Clamp runtime parameters.** Bound HR1..HR4 to ranges that cannot starve Modbus or trip the timeouts.
5. **Separate sensor timing from loop cycles.** Use `millis()` for DHT cadence so loop tuning does not change sensor period.
6. **Use a non-blocking DHT driver or a timer.** Avoid long synchronous sensor reads in the Modbus service loop.
7. **Add a proper session/connection API.** Expose drop counters, last drop reason and uptime as input or holding registers.
8. **Add authentication at the network edge.** Keep Modbus TCP plaintext but isolate it behind a gateway/VPN.
9. **Harden the web UI.** Use `POST` for output changes, add CSRF protection and authentication, and consider a small JSON endpoint for monitoring.
10. **Add per-board identity.** Unique MAC from a hardware ID, a serial register and a hostname.
11. **Add tests.** Host-side unit tests for register encoding and a hardware-in-the-loop Modbus test would cover the tricky parts (negative temperatures, per-client keep-alive, LRU replacement).
12. **Raise `MODBUS_MAX_CLIENTS` only with a socket/RAM budget.** More masters also compete with the web listener and each other.
13. **Keep the pin map versioned.** The NPN v1.5 header is board-revision-specific; do not share it blindly with other Gevino revisions.

The static web markup and JavaScript live in `web_pages.h` as C++ raw string literals (`R"PAGE(...)PAGE"`, `R"JS(...)JS"`, `R"DHT(...)DHT"`), so HTML/JS can be edited as normal text without escaping every quote. `web_http.cpp` emits the dynamic rows and values. Prefer `.cpp`/`.h` over extra `.ino` files: Arduino concatenates `.ino` files alphabetically and injects prototypes, which is fragile for a multi-thousand-line project. If the pages grow further, split `web_pages.h` into `web_io.h` and `web_dht.h`, or move to an HTML asset with a tiny placeholder renderer; a full web framework would add dependencies and memory cost that this board does not need.

When changing the Modbus layout, update `numCoils`, `numDiscreteInputs`, `numInputs`, the `configure*()` calls and the `inputs[]` / `outputs[]` arrays together. Register counts and pin arrays must stay consistent.

---

## References

- [LibGevino device-driver README](../README.md)
- [Older Gevino firmware (`GevinoModbus_1.2_1.3`)](../GevinoModbus_1.2_1.3/)
- [ArduinoModbus documentation](https://www.arduino.cc/en/ArduinoModbus) and local [`docs/api.md`](libraries/ArduinoModbus/docs/api.md)
- [ArduinoRS485 reference](https://www.arduino.cc/en/Reference/ArduinoRS485)
- [Adafruit DHT sensor library](https://github.com/adafruit/DHT-sensor-library)
- [Adafruit Unified Sensor](https://github.com/adafruit/Adafruit_Sensor)
- [Arduino Ethernet library](https://www.arduino.cc/reference/en/libraries/ethernet/)
- [Modbus specifications](https://modbus.org/specs.php)
- [Arduino library installation guide](https://www.arduino.cc/en/Guide/Libraries)

---

## Document scope

This README describes the firmware as implemented in this folder, derived from `GevinoModbus_NPN_1.5.ino`, `gevino_opto_npn_io.h`, `modbus_tcp_multi_server.h`, `web_pages.h` and the vendored library metadata. It is not a hardware schematic, a safety certification or a Modbus conformance report. Multi-client mode shares one register map and is not a security boundary. The web UI is a minimal diagnostic/control page, not a hardened management interface. Verify pin assignments, electrical characteristics and network behavior against your actual GEVINO board revision before connecting field equipment.
