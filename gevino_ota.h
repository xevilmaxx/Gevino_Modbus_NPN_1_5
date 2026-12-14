#pragma once

#include <Arduino.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Gevino OTA + web configuration primitives (SAMD21G18A + W5100/W5500)
// ---------------------------------------------------------------------------
// Flash layout (256 KB, NVMCTRL page 64 B, row 256 B):
//
//   0x00000000 .. 0x00001FFF  BOSSA bootloader (8 KB) - never touched
//   0x00002000 .. 0x00005FFF  .sketch_boot second-stage OTA bootloader (16 KB)
//   0x00006000 .. 0x0001FFFF  application text (.isr_vector at 0x6000)
//   0x00020000 .. 0x0003FEFF  OTA staging area
//   0x0003FF00 .. 0x0003FFFF  config row (password hash)
//
// The Arduino linker script places .sketch_boot at 0x2000 and aligns
// .isr_vector to the next 0x2000 boundary, so an exported .bin begins with
// the 16 KB second-stage bootloader. Its maximum size is APP_IMAGE_MAX;
// anything bigger would overlap staging.

#define GEVINO_NVM_ROW_SIZE      256UL
#define GEVINO_NVM_PAGE_SIZE     64UL

#define GEVINO_SBOOT_SIZE        0x00004000UL
#define GEVINO_BOOT_ADDR         0x00002000UL
#define GEVINO_APP_VECTOR        0x00006000UL
#define GEVINO_APP_IMAGE_BASE    0x00002000UL
#define GEVINO_APP_IMAGE_MAX     0x0001E000UL   // 120 KiB
#define GEVINO_STAGING_BASE      0x00020000UL
#define GEVINO_STAGING_LIMIT     0x0003FF00UL   // exclusive
#define GEVINO_HEADER_SIZE       0x00000100UL
#define GEVINO_PAYLOAD_BASE     (GEVINO_STAGING_BASE + GEVINO_HEADER_SIZE)
#define GEVINO_PAYLOAD_MAX      GEVINO_APP_IMAGE_MAX
#define GEVINO_CONFIG_ROW        0x0003FF00UL

#define GEVINO_OTA_MAGIC         0x31475647UL   // "GEV1" little endian
#define GEVINO_CONFIG_MAGIC      0x32435647UL   // "GVC2"

// Header stored in the first staging row, bytes 0..255.
struct GevinoOtaHeader {
  uint32_t magic;
  uint32_t length;
  uint32_t crc32;
  uint32_t version;
  uint8_t  reserved[GEVINO_HEADER_SIZE - 16];
};

// Config row: a 32-bit hash of the password, not the password itself.
struct GevinoWebConfig {
  uint32_t magic;
  uint32_t passwordHash;
  uint8_t  reserved[GEVINO_NVM_ROW_SIZE - 8];
};

// Network settings are overlaid onto the first bytes of GevinoWebConfig.reserved.
// The old GVC2 magic and passwordHash stay untouched, so existing passwords
// survive a firmware upgrade that adds network configuration.
#define GEVINO_NET_MAGIC 0x4E455431UL   /* "NET1" */

struct GevinoNetCfg {
  uint32_t magic;
  uint8_t  mac[6];
  uint8_t  ip[4];
  uint8_t  mask[4];
  uint8_t  gw[4];
  uint8_t  dns[4];
  uint32_t commit;   /* 0 = staged, 1 = committed/active */
};

static inline GevinoNetCfg gevinoReadNet(const GevinoWebConfig& cfg) {
  GevinoNetCfg net;
  memcpy(&net, cfg.reserved, sizeof(net));
  return net;
}

static inline void gevinoStoreNet(GevinoWebConfig& cfg, const GevinoNetCfg& net) {
  memcpy(cfg.reserved, &net, sizeof(net));
}

static const uint32_t GEVINO_CRC32_POLY = 0xEDB88320UL;

static inline uint32_t gevinoCrc32Update(uint32_t crc, uint8_t b) {
  crc ^= b;
  for (uint8_t i = 0; i < 8; i++) {
    crc = (crc >> 1) ^ ((crc & 1) ? GEVINO_CRC32_POLY : 0);
  }
  return crc;
}

// FNV-1a 32-bit. Not cryptographically strong; this is a "keep casual users
// out" barrier for a plaintext HTTP interface, not real security.
static inline uint32_t gevinoPasswordHash(const char* s) {
  uint32_t h = 2166136261UL;
  while (*s) {
    h ^= (uint8_t)*s++;
    h *= 16777619UL;
  }
  return h;
}

// ---------------------------------------------------------------------------
// RAM-resident NVMCTRL row writer
// ---------------------------------------------------------------------------
// SAMD21 flash is unavailable while an erase/write command is in progress, so
// this routine (and everything it calls) must execute from RAM. The Arduino
// SAMD core uses the same pattern in cores/arduino/Reset.cpp (banzai()).
// startup.c sets NVMCTRL->CTRLB.MANW = 1, so explicit write commands are needed.

#define GEVINO_NVM_MEMORY ((volatile uint16_t*)0x00000000UL)

__attribute__((long_call, section(".ramfunc")))
static void gevinoNvmEraseRow(uint32_t addr) {
  while ((NVMCTRL->INTFLAG.reg & NVMCTRL_INTFLAG_READY) == 0) { }
  NVMCTRL->STATUS.reg |= NVMCTRL_STATUS_MASK;
  NVMCTRL->ADDR.reg = (uintptr_t)&GEVINO_NVM_MEMORY[addr / 4];
  NVMCTRL->CTRLA.reg = NVMCTRL_CTRLA_CMD_ER | NVMCTRL_CTRLA_CMDEX_KEY;
  while ((NVMCTRL->INTFLAG.reg & NVMCTRL_INTFLAG_READY) == 0) { }
}

__attribute__((long_call, section(".ramfunc")))
static void gevinoNvmWritePage(uint32_t addr, const uint8_t* data) {
  volatile uint32_t* dst = (volatile uint32_t*)addr;
  const uint32_t* src = (const uint32_t*)data;

  while ((NVMCTRL->INTFLAG.reg & NVMCTRL_INTFLAG_READY) == 0) { }

  // Clear the page buffer before loading 64 bytes.
  NVMCTRL->CTRLA.reg = NVMCTRL_CTRLA_CMD_PBC | NVMCTRL_CTRLA_CMDEX_KEY;
  while ((NVMCTRL->INTFLAG.reg & NVMCTRL_INTFLAG_READY) == 0) { }

  for (uint8_t i = 0; i < (GEVINO_NVM_PAGE_SIZE / 4); i++) {
    dst[i] = src[i];
  }

  NVMCTRL->ADDR.reg = (uintptr_t)&GEVINO_NVM_MEMORY[addr / 4];
  NVMCTRL->CTRLA.reg = NVMCTRL_CTRLA_CMD_WP | NVMCTRL_CTRLA_CMDEX_KEY;
  while ((NVMCTRL->INTFLAG.reg & NVMCTRL_INTFLAG_READY) == 0) { }
}

// Writes exactly one aligned 256-byte row. Caller supplies a full row buffer.
__attribute__((long_call, section(".ramfunc")))
static void gevinoNvmWriteRow(uint32_t addr, const uint8_t* data) {
  gevinoNvmEraseRow(addr);
  for (uint32_t off = 0; off < GEVINO_NVM_ROW_SIZE; off += GEVINO_NVM_PAGE_SIZE) {
    gevinoNvmWritePage(addr + off, data + off);
  }
}

// RAM-resident wrappers used by the sketch. __disable_irq() around the row
// write keeps the cooperative loop from being interrupted mid-command.
static inline void gevinoFlashWriteRow(uint32_t addr, const uint8_t* data) {
  __disable_irq();
  gevinoNvmWriteRow(addr, data);
  __enable_irq();
}

static inline void gevinoFlashEraseRow(uint32_t addr) {
  __disable_irq();
  gevinoNvmEraseRow(addr);
  __enable_irq();
}

// ---------------------------------------------------------------------------
// Config / password helpers (flash-resident, safe: they call RAM routines)
// ---------------------------------------------------------------------------

static inline GevinoWebConfig gevinoReadConfig() {
  GevinoWebConfig cfg;
  memcpy(&cfg, (const void*)GEVINO_CONFIG_ROW, sizeof(cfg));
  if (cfg.magic != GEVINO_CONFIG_MAGIC) {
    cfg.magic = GEVINO_CONFIG_MAGIC;
    cfg.passwordHash = gevinoPasswordHash("pwd");
    memset(cfg.reserved, 0, sizeof(cfg.reserved));
  }
  return cfg;
}

static inline void gevinoWriteConfig(const GevinoWebConfig& cfg) {
  uint8_t row[GEVINO_NVM_ROW_SIZE];
  memset(row, 0, sizeof(row));
  memcpy(row, &cfg, sizeof(cfg));
  gevinoFlashWriteRow(GEVINO_CONFIG_ROW, row);
}

// ---------------------------------------------------------------------------
// OTA upload state (owned by the sketch's web service)
// ---------------------------------------------------------------------------

struct GevinoOtaUpload {
  bool active;
  uint32_t remaining;      // body bytes left
  uint32_t written;        // container bytes staged so far
  uint32_t crc32;          // CRC of payload only
  uint32_t expectedCrc;    // from ?crc= query (0 = compute/verify in bootloader)
  uint8_t  row[GEVINO_NVM_ROW_SIZE];
  uint16_t rowLen;
  uint32_t rowAddr;
  unsigned long lastByteMs;
};

static inline void gevinoOtaReset(GevinoOtaUpload& u) {
  u.active = false;
  u.remaining = 0;
  u.written = 0;
  u.crc32 = 0xFFFFFFFFUL;
  u.expectedCrc = 0;
  u.rowLen = 0;
  u.rowAddr = GEVINO_STAGING_BASE;
  memset(u.row, 0, sizeof(u.row));
  u.lastByteMs = 0;
}

// Stream container bytes into staging rows. Returns false on overflow.
static inline bool gevinoOtaPush(GevinoOtaUpload& u, uint8_t b) {
  // Payload CRC covers bytes from GEVINO_PAYLOAD_BASE onwards.
  if (u.written >= GEVINO_HEADER_SIZE) {
    u.crc32 = gevinoCrc32Update(u.crc32, b);
  }

  u.row[u.rowLen++] = b;
  u.written++;

  if (u.rowLen == GEVINO_NVM_ROW_SIZE) {
    if (u.rowAddr + GEVINO_NVM_ROW_SIZE > GEVINO_STAGING_LIMIT) {
      return false;
    }
    gevinoFlashWriteRow(u.rowAddr, u.row);
    u.rowAddr += GEVINO_NVM_ROW_SIZE;
    memset(u.row, 0, sizeof(u.row));
    u.rowLen = 0;
  }
  return true;
}

// Flushes the last partial row, then rewrites row 0 with the final header.
// The magic is written LAST, so a power loss can never leave a valid-looking
// header pointing at incomplete payload.
static inline bool gevinoOtaFinalize(GevinoOtaUpload& u, uint32_t version) {
  if (u.rowLen > 0) {
    if (u.rowAddr + GEVINO_NVM_ROW_SIZE > GEVINO_STAGING_LIMIT) {
      return false;
    }
    gevinoFlashWriteRow(u.rowAddr, u.row);
    u.rowAddr += GEVINO_NVM_ROW_SIZE;
    u.rowLen = 0;
  }

  uint32_t payloadLength = (u.written >= GEVINO_HEADER_SIZE)
                           ? (u.written - GEVINO_HEADER_SIZE) : 0;
  uint32_t crc = u.crc32 ^ 0xFFFFFFFFUL;

  if (payloadLength == 0 || payloadLength > GEVINO_PAYLOAD_MAX) {
    return false;
  }
  if (u.expectedCrc != 0 && u.expectedCrc != crc) {
    return false;
  }

  // Clear the header row first so an interrupted write has no magic.
  uint8_t headerRow[GEVINO_NVM_ROW_SIZE];
  memset(headerRow, 0xFF, sizeof(headerRow));
  gevinoFlashWriteRow(GEVINO_STAGING_BASE, headerRow);

  GevinoOtaHeader hdr;
  memset(&hdr, 0, sizeof(hdr));
  hdr.magic = GEVINO_OTA_MAGIC;
  hdr.length = payloadLength;
  hdr.crc32 = crc;
  hdr.version = version;
  memset(headerRow, 0, sizeof(headerRow));
  memcpy(headerRow, &hdr, sizeof(hdr));
  gevinoFlashWriteRow(GEVINO_STAGING_BASE, headerRow);

  return true;
}

static inline void gevinoOtaClearHeader() {
  uint8_t row[GEVINO_NVM_ROW_SIZE];
  memset(row, 0xFF, sizeof(row));
  gevinoFlashWriteRow(GEVINO_STAGING_BASE, row);
}
