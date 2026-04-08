/****************************************************************************
 *  Genesis Plus DC - Sega Channel Adapter Emulation
 *
 *  Ported from Genesis Plus GX Sega Channel fork for Dreamcast.
 *
 *  Emulates the Sega Channel adapter hardware:
 *  - 4MB DRAM mapped into cartridge address space ($000000-$3FFFFF)
 *  - Bank switching registers ($A130F0-$A130FA) - SSF2-style
 *  - Data transfer port ($A13040)
 *  - Status/verify register ($A13042)
 *  - Control registers ($A13010-$A13034)
 *  - SRAM overlay at $200000 when $A130F0 bit 0 = 1
 *
 ****************************************************************************************/

#ifndef _SEGA_CHANNEL_H_
#define _SEGA_CHANNEL_H_

#include "types.h"

/* Sega Channel adapter state */
typedef struct
{
  uint8 bank_regs[6];       /* $A130F0-$A130FA bank select registers */
  uint8 sram_mode;          /* $A130F0 bit 0: 0=ROM, 1=SRAM overlay */
  uint8 ctrl_regs[64];      /* $A13000-$A1303F control registers */
  uint32 data_port_addr;    /* current write position for data port */
  uint32 status_value;      /* value returned by $A13042 status register */
  uint8 sram[0x4000];       /* 16KB SRAM (mapped at $200000 in SRAM mode) */
  uint8 active;             /* 1 = Sega Channel mode active */
  uint32 rom_size;          /* Size of loaded menu ROM data */
} sega_channel_t;

/* Global state */
extern sega_channel_t sc_adapter;

/*
 * Translate a 68K address through the bank switching registers.
 * The SC adapter maps 4MB DRAM in 512KB banks (8 banks, 0-7).
 * Only banks 0-5 are switchable; banks 6-7 pass through.
 *
 * This replaces the GX memory_map[] page table approach with
 * inline address translation in the hot path.
 */
static inline uint32 sc_translate_addr(uint32 address)
{
  uint8 bank = (address >> 19) & 7;  /* which 512KB bank (0-7) */
  if (bank < 6)
  {
    uint8 page = sc_adapter.bank_regs[bank];
    return (page << 19) | (address & 0x7FFFF);
  }
  return address;  /* banks 6-7: pass through */
}

/* Initialization and reset */
extern void sega_channel_init(void);
extern void sega_channel_reset(int hard_reset);

/* !TIME signal handlers ($A130xx) */
extern void mapper_sega_channel_w(unsigned int address, unsigned int data);
extern unsigned int mapper_sega_channel_r(unsigned int address);

/* Save/restore menu ROM for returning to SC menu after game */
extern void sega_channel_save_menu_rom(void);
extern int sega_channel_restore_menu_rom(void);

#endif /* _SEGA_CHANNEL_H_ */
