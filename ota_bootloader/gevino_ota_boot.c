/*
 * Gevino second-stage OTA bootloader (.sketch_boot)
 *
 * Built as a standalone 16 KB image linked at 0x00002000. The Arduino SAMD
 * BOSSA bootloader jumps here on reset. This image must be entirely
 * self-contained: no Arduino core, no libc, no calls into flash-resident code
 * once the copy starts (the copy erases the region this code lives in).
 *
 * Layout produced by boot.ld:
 *   0x2000  .vectors (SP + Reset_Handler)
 *   0x2008  .text / .rodata (flash, erased during the swap)
 *   RAM     .ramfunc (copied to SRAM by Reset_Handler before use)
 */

#include "samd21g18a.h"

#define NVM_ROW_SIZE    256u
#define NVM_PAGE_SIZE   64u
#define NVM_MEMORY      ((volatile uint16_t *)0x00000000u)

#define SBOOT_BASE      0x00002000u
#define APP_VECTOR      0x00006000u
#define STAGING_BASE    0x00020000u
#define HEADER_SIZE     0x00000100u
#define PAYLOAD_BASE    (STAGING_BASE + HEADER_SIZE)
#define APP_IMAGE_MAX   0x0001E000u
#define OTA_MAGIC       0x31475647u   /* "GEV1" */

extern uint32_t _etext;
extern uint32_t _sramfunc;
extern uint32_t _eramfunc;

#define RAMFUNC __attribute__((long_call, section(".ramfunc"), noinline, used))

typedef void (*app_entry_t)(void);

/* ------------------------------------------------------------------------- */
/* Vector table: BOSSA sets SCB->VTOR = 0x2000 and jumps to 0x2004.          */
/* Provide the full 16 core exception slots so a fault during the bootloader */
/* window cannot branch into raw code bytes (the previous 2-entry table was  */
/* one of the causes of the Code 43 / dead-native-USB failure).              */
/* ------------------------------------------------------------------------- */
static void dummy_handler(void) { for (;;) { } }

__attribute__((section(".vectors"), used))
const uint32_t boot_vectors[16] = {
  0x20008000u,                 /* 0: initial SP, top of 32 KB SRAM */
  (uint32_t)&Reset_Handler,    /* 1: reset */
  (uint32_t)&dummy_handler,    /* 2: NMI */
  (uint32_t)&dummy_handler,    /* 3: HardFault */
  (uint32_t)&dummy_handler, (uint32_t)&dummy_handler,
  (uint32_t)&dummy_handler, (uint32_t)&dummy_handler,
  (uint32_t)&dummy_handler, (uint32_t)&dummy_handler,
  (uint32_t)&dummy_handler,    /* 11: SVC */
  (uint32_t)&dummy_handler, (uint32_t)&dummy_handler,
  (uint32_t)&dummy_handler,    /* 14: PendSV */
  (uint32_t)&dummy_handler     /* 15: SysTick */
};

/* ------------------------------------------------------------------------- */
/* RAM-resident NVM helpers (startup.c sets NVMCTRL->CTRLB.MANW = 1)         */
/* ------------------------------------------------------------------------- */

static RAMFUNC void nvm_ready(void) {
  while ((NVMCTRL->INTFLAG.reg & NVMCTRL_INTFLAG_READY) == 0) { }
}

static RAMFUNC void nvm_erase_row(uint32_t addr) {
  nvm_ready();
  NVMCTRL->STATUS.reg |= NVMCTRL_STATUS_MASK;
  NVMCTRL->ADDR.reg = (uintptr_t)&NVM_MEMORY[addr / 4];
  NVMCTRL->CTRLA.reg = NVMCTRL_CTRLA_CMD_ER | NVMCTRL_CTRLA_CMDEX_KEY;
  nvm_ready();
}

static RAMFUNC void nvm_write_page(uint32_t addr, const uint8_t *data) {
  volatile uint32_t *dst = (volatile uint32_t *)addr;
  const uint32_t *src = (const uint32_t *)data;
  uint8_t i;

  nvm_ready();
  NVMCTRL->CTRLA.reg = NVMCTRL_CTRLA_CMD_PBC | NVMCTRL_CTRLA_CMDEX_KEY;
  nvm_ready();

  for (i = 0; i < NVM_PAGE_SIZE / 4; i++) {
    dst[i] = src[i];
  }

  NVMCTRL->ADDR.reg = (uintptr_t)&NVM_MEMORY[addr / 4];
  NVMCTRL->CTRLA.reg = NVMCTRL_CTRLA_CMD_WP | NVMCTRL_CTRLA_CMDEX_KEY;
  nvm_ready();
}

static RAMFUNC void nvm_write_row(uint32_t addr, const uint8_t *data) {
  uint32_t off;
  nvm_erase_row(addr);
  for (off = 0; off < NVM_ROW_SIZE; off += NVM_PAGE_SIZE) {
    nvm_write_page(addr + off, data + off);
  }
}

static RAMFUNC uint32_t crc32(const uint8_t *p, uint32_t n) {
  uint32_t crc = 0xFFFFFFFFu;
  uint32_t i;
  uint8_t bit;
  for (i = 0; i < n; i++) {
    crc ^= p[i];
    for (bit = 0; bit < 8; bit++) {
      crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
    }
  }
  return crc ^ 0xFFFFFFFFu;
}

/* Clear the header row so this image is applied exactly once. */
static RAMFUNC void clear_header(void) {
  uint8_t row[NVM_ROW_SIZE];
  uint16_t i;
  for (i = 0; i < NVM_ROW_SIZE; i++) row[i] = 0xFF;
  nvm_write_row(STAGING_BASE, row);
}

static RAMFUNC void jump_to_app(void) {
  uint32_t sp = *(volatile uint32_t *)(APP_VECTOR);
  uint32_t pc = *(volatile uint32_t *)(APP_VECTOR + 4);

  /* CRITICAL: BOSSA leaves SCB->VTOR = 0x2000 (the sketch start) and the
     Arduino SAMD core never rebases it. With .sketch_boot at 0x2000 the real
     application vector table is at APP_VECTOR (0x6000), so without this line
     every interrupt vectors into the bootloader image -> HardFault -> the
     native USB port never enumerates (Windows Code 43). */
  SCB->VTOR = APP_VECTOR;

  __set_MSP(sp);
  ((app_entry_t)pc)();
  for (;;) { }
}

/* ------------------------------------------------------------------------- */
/* Boot decision + swap, entirely from RAM                                   */
/* ------------------------------------------------------------------------- */

static RAMFUNC void boot_main(void) {
  const uint8_t *hdr = (const uint8_t *)STAGING_BASE;
  const uint8_t *payload = (const uint8_t *)PAYLOAD_BASE;
  volatile uint32_t *h = (volatile uint32_t *)hdr;
  uint32_t magic = h[0];
  uint32_t length = h[1];
  uint32_t expectedCrc = h[2];
  uint32_t actualCrc;
  uint32_t off;
  uint8_t row[NVM_ROW_SIZE];
  uint16_t i;

  __disable_irq();

  if (magic != OTA_MAGIC || length == 0 || length > APP_IMAGE_MAX) {
    /* No valid staged image: normal boot. Do NOT erase the header here, so a
       failed upload can be inspected after a USB recovery flash. */
    jump_to_app();
  }

  actualCrc = crc32(payload, length);
  if (actualCrc != expectedCrc) {
    clear_header();
    jump_to_app();
  }

  /* Erase + copy in 256-byte rows. Erasing covers this bootloader's own
     flash, hence everything above runs from SRAM. */
  for (off = 0; off < length; off += NVM_ROW_SIZE) {
    for (i = 0; i < NVM_ROW_SIZE; i++) {
      uint32_t src = off + i;
      row[i] = (src < length) ? payload[src] : 0xFF;
    }
    nvm_write_row(SBOOT_BASE + off, row);
  }

  clear_header();
  jump_to_app();
}

void Reset_Handler(void) {
  uint32_t *src = &_etext;
  uint32_t *dst = &_sramfunc;

  /* Copy .ramfunc from its LMA (right after .text) into SRAM. */
  while (dst < &_eramfunc) {
    *dst++ = *src++;
  }

  boot_main();
  for (;;) { }
}
