/****************************************************************************
 *  Genesis Plus DC - Sega Channel Adapter Emulation
 *
 *  Ported from Genesis Plus GX Sega Channel fork for Dreamcast.
 *
 *  The Sega Channel adapter is a cartridge-slot device containing 4MB DRAM.
 *  The Genesis CPU sees it as a normal cartridge ROM. The menu ROM runs from
 *  DRAM, displays a game catalog UI, and when a game is selected, game ROM
 *  data is loaded into DRAM and the Genesis reboots into the game.
 *
 *  DC-specific adaptations:
 *  - No m68k.memory_map[] -- bank switching via sc_translate_addr() inline
 *  - No cart.rom/romsize/mask -- uses flat cart_rom[0x400000] array
 *  - Work RAM writes use WRITE_BYTE() macro (^1 byte swap for LSB_FIRST)
 *  - Network data byte-swapped with bswap() after fetch
 *  - No getenv() -- server config hardcoded or from config file
 *  - Debug output via printf() (KOS routes to dcload serial)
 *
 ****************************************************************************************/

#include "shared.h"
#include "sega_channel.h"
#include "sc_net.h"

/* Forward declarations */
static void sega_channel_init_adapter_state(void);
static void sega_channel_try_fetch_game(uint16 game_id);

/* Adapter state */
sega_channel_t sc_adapter;

/* Saved menu ROM for restore after game play */
static uint8 *sc_saved_menu_rom = NULL;
static uint32 sc_saved_menu_size = 0;

void sega_channel_init(void)
{
  printf("[SEGA CHANNEL] Adapter initialized\n");
  memset(&sc_adapter, 0, sizeof(sc_adapter));

  /* Default bank mapping: linear (bank N = page N) */
  sc_adapter.bank_regs[0] = 0;
  sc_adapter.bank_regs[1] = 1;
  sc_adapter.bank_regs[2] = 2;
  sc_adapter.bank_regs[3] = 3;
  sc_adapter.bank_regs[4] = 4;
  sc_adapter.bank_regs[5] = 5;

  sc_adapter.sram_mode = 0;
  sc_adapter.data_port_addr = 0;
  sc_adapter.status_value = 0;
  sc_adapter.active = 1;
}

void sega_channel_reset(int hard_reset)
{
  /* Reset bank registers to linear mapping */
  sc_adapter.bank_regs[0] = 0;
  sc_adapter.bank_regs[1] = 1;
  sc_adapter.bank_regs[2] = 2;
  sc_adapter.bank_regs[3] = 3;
  sc_adapter.bank_regs[4] = 4;
  sc_adapter.bank_regs[5] = 5;

  sc_adapter.sram_mode = 0;
  sc_adapter.data_port_addr = 0;

  if (hard_reset)
  {
    /* Write adapter state block into 68K work RAM.
     * The real adapter hardware does this before releasing the CPU.
     * Must use WRITE_BYTE() due to ^1 byte swap in macros.h. */
    sega_channel_init_adapter_state();

    /* Patch the game selection check at $5D08 to bypass comm buffer protocol.
     *
     * Original code at $5D08: bne.b $5d1a (6610)
     * We replace with NOP (4E71) so the menu always proceeds as if
     * the comm buffer said "game ready".
     *
     * NOTE: cart_rom[] is word-swapped (LSB_FIRST with bswap()).
     * So byte at 68K addr $5D08 is cart_rom[0x5D09], and
     *    byte at 68K addr $5D09 is cart_rom[0x5D08].
     */
    if (sc_adapter.rom_size > 0x5D1A)
    {
      cart_rom[0x5D09] = 0x4E;  /* NOP high byte (68K addr $5D08) */
      cart_rom[0x5D08] = 0x71;  /* NOP low byte  (68K addr $5D09) */
      printf("[SEGA CHANNEL] Patched game selection at $5D08\n");
    }

    printf("[SEGA CHANNEL] Hard reset - adapter state block at $FF8400\n");
  }
}

/*
 * Write the adapter state block into 68K work RAM ($FF8400-$FF841F).
 *
 * Simulates what the real adapter hardware does before booting:
 * sets up a descriptor block telling the menu ROM where data lives
 * in DRAM, how big it is, etc.
 *
 * CRITICAL: Must use WRITE_BYTE() macro, not direct work_ram[] access,
 * because macros.h defines WRITE_BYTE with ^1 byte swap for LSB_FIRST.
 */
static void sega_channel_init_adapter_state(void)
{
  uint32 rom_data_size;

  rom_data_size = sc_adapter.rom_size;
  if (rom_data_size > 0x400000)
    rom_data_size = 0x400000;

  /* $FF8400: DRAM data pointer - end of loaded data / start of free space */
  WRITE_BYTE(work_ram, 0x8400, (rom_data_size >> 24) & 0xFF);
  WRITE_BYTE(work_ram, 0x8401, (rom_data_size >> 16) & 0xFF);
  WRITE_BYTE(work_ram, 0x8402, (rom_data_size >> 8) & 0xFF);
  WRITE_BYTE(work_ram, 0x8403, rom_data_size & 0xFF);

  /* $FF8404: ROM/data size */
  WRITE_BYTE(work_ram, 0x8404, (rom_data_size >> 24) & 0xFF);
  WRITE_BYTE(work_ram, 0x8405, (rom_data_size >> 16) & 0xFF);
  WRITE_BYTE(work_ram, 0x8406, (rom_data_size >> 8) & 0xFF);
  WRITE_BYTE(work_ram, 0x8407, rom_data_size & 0xFF);

  /* $FF8408: Game data offset - 0 = no game loaded */
  WRITE_BYTE(work_ram, 0x8408, 0);
  WRITE_BYTE(work_ram, 0x8409, 0);
  WRITE_BYTE(work_ram, 0x840A, 0);
  WRITE_BYTE(work_ram, 0x840B, 0);

  /* $FF840C: Block count - 0 for initial boot */
  WRITE_BYTE(work_ram, 0x840C, 0);
  WRITE_BYTE(work_ram, 0x840D, 0);

  /* $FF840E: Expected transfer length - 0 for initial boot */
  WRITE_BYTE(work_ram, 0x840E, 0);
  WRITE_BYTE(work_ram, 0x840F, 0);
  WRITE_BYTE(work_ram, 0x8410, 0);
  WRITE_BYTE(work_ram, 0x8411, 0);

  /* $FF8412: Header source flag - 0 = read from DRAM */
  WRITE_BYTE(work_ram, 0x8412, 0);
  WRITE_BYTE(work_ram, 0x8413, 0);

  /* $FF841A: Game ID - 0 = menu mode */
  WRITE_BYTE(work_ram, 0x841A, 0);
  WRITE_BYTE(work_ram, 0x841B, 0);

  /* $FF841C: SRAM write pending - 0 */
  WRITE_BYTE(work_ram, 0x841C, 0);

  /* $FF841D: SRAM write data - 0 */
  WRITE_BYTE(work_ram, 0x841D, 0);

  /* $FF841E: Adapter mode - 0 = normal */
  WRITE_BYTE(work_ram, 0x841E, 0);
}

/************************************************************
 *  !TIME signal write handler ($A130xx)
 ************************************************************/
void mapper_sega_channel_w(unsigned int address, unsigned int data)
{
  int bank_num;
  int reg;

  /* Bank switching registers: $A130F0-$A130FA */
  if (address >= 0xA130F0 && address <= 0xA130FA)
  {
    bank_num = (address - 0xA130F0) >> 1;

    if (bank_num == 0)
    {
      /* $A130F0: Bank 0 select + SRAM mode control (bit 0) */
      sc_adapter.bank_regs[0] = data & 0xFF;

      if (data & 1)
      {
        sc_adapter.sram_mode = 1;
      }
      else
      {
        sc_adapter.sram_mode = 0;
      }
    }
    else if (bank_num <= 5)
    {
      sc_adapter.bank_regs[bank_num] = data & 0xFF;
    }

    return;
  }

  /* Data transfer port: $A13040 */
  if ((address & 0xFFFFFE) == 0xA13040)
  {
    /* Check if this is the start of a game data transfer */
    if (sc_adapter.data_port_addr == 0)
    {
      uint16 game_id = (READ_BYTE(work_ram, 0x841A) << 8) |
                         READ_BYTE(work_ram, 0x841B);
      if (game_id != 0)
      {
        sega_channel_try_fetch_game(game_id);
      }
    }

    /* Write word to DRAM at current data port position */
    if (sc_adapter.data_port_addr + 1 < 0x400000)
    {
      /* Data port writes are in native 68K big-endian format.
       * We need to write them word-swapped for LSB_FIRST storage. */
      WRITE_BYTE(cart_rom, sc_adapter.data_port_addr,     (data >> 8) & 0xFF);
      WRITE_BYTE(cart_rom, sc_adapter.data_port_addr + 1, data & 0xFF);
      sc_adapter.data_port_addr += 2;

      /* Update running checksum */
      sc_adapter.status_value += data;
    }

    return;
  }

  /* Control registers: $A13000-$A1303F */
  if (address >= 0xA13000 && address < 0xA13040)
  {
    reg = address & 0x3F;
    sc_adapter.ctrl_regs[reg] = data & 0xFF;
    if (reg + 1 < 64)
    {
      sc_adapter.ctrl_regs[reg + 1] = (data >> 8) & 0xFF;
    }
    return;
  }

  /* Unknown registers - accept silently */
}

/************************************************************
 *  !TIME signal read handler ($A130xx)
 ************************************************************/
unsigned int mapper_sega_channel_r(unsigned int address)
{
  int bank_num;

  /* Status/verify register: $A13042 */
  if ((address & 0xFFFFFE) == 0xA13042)
  {
    if (address & 1)
      return sc_adapter.status_value & 0xFF;
    return (sc_adapter.status_value >> 8) & 0xFF;
  }

  /* Data port read: $A13040 */
  if ((address & 0xFFFFFE) == 0xA13040)
  {
    return 0;
  }

  /* Bank switch registers */
  if (address >= 0xA130F0 && address <= 0xA130FA)
  {
    bank_num = (address - 0xA130F0) >> 1;
    if (bank_num <= 5)
      return sc_adapter.bank_regs[bank_num];
  }

  /* Control registers */
  if (address >= 0xA13000 && address < 0xA13040)
  {
    return sc_adapter.ctrl_regs[address & 0x3F];
  }

  return 0xFF;
}

/************************************************************
 *  Network game loading
 *
 *  When the menu ROM selects a game, we intercept via the
 *  data port write handler and fetch from the server.
 ************************************************************/
static void sega_channel_try_fetch_game(uint16 game_id)
{
  uint32 rom_size;
  uint32 load_addr;
  uint32 new_end;

  if (game_id == 0)
    return;

  printf("[SEGA CHANNEL] Fetching game ID %d...\n", game_id);

  /* Load address from adapter state block $FF8400 */
  load_addr = (READ_BYTE(work_ram, 0x8400) << 24) |
              (READ_BYTE(work_ram, 0x8401) << 16) |
              (READ_BYTE(work_ram, 0x8402) << 8) |
               READ_BYTE(work_ram, 0x8403);

  if (load_addr >= 0x400000)
    load_addr = 0x200000;

  /* Fetch ROM from server into cart_rom.
   * Server sends native big-endian data. */
  rom_size = sc_net_fetch_rom(game_id,
                              cart_rom + load_addr,
                              0x400000 - load_addr);

  if (rom_size > 0)
  {
    printf("[SEGA CHANNEL] Fetched %u bytes, byte-swapping...\n", (unsigned int)rom_size);

    /* Byte-swap for LSB_FIRST storage */
    bswap(cart_rom + load_addr, rom_size);

    /* Update adapter state block */
    new_end = load_addr + rom_size;

    /* $FF8400: DRAM pointer */
    WRITE_BYTE(work_ram, 0x8400, (new_end >> 24) & 0xFF);
    WRITE_BYTE(work_ram, 0x8401, (new_end >> 16) & 0xFF);
    WRITE_BYTE(work_ram, 0x8402, (new_end >> 8) & 0xFF);
    WRITE_BYTE(work_ram, 0x8403, new_end & 0xFF);

    /* $FF8404: size */
    WRITE_BYTE(work_ram, 0x8404, (new_end >> 24) & 0xFF);
    WRITE_BYTE(work_ram, 0x8405, (new_end >> 16) & 0xFF);
    WRITE_BYTE(work_ram, 0x8406, (new_end >> 8) & 0xFF);
    WRITE_BYTE(work_ram, 0x8407, new_end & 0xFF);

    /* $FF8408: game data offset */
    WRITE_BYTE(work_ram, 0x8408, (load_addr >> 24) & 0xFF);
    WRITE_BYTE(work_ram, 0x8409, (load_addr >> 16) & 0xFF);
    WRITE_BYTE(work_ram, 0x840A, (load_addr >> 8) & 0xFF);
    WRITE_BYTE(work_ram, 0x840B, load_addr & 0xFF);

    /* $FF840E: game data size */
    WRITE_BYTE(work_ram, 0x840E, (rom_size >> 24) & 0xFF);
    WRITE_BYTE(work_ram, 0x840F, (rom_size >> 16) & 0xFF);
    WRITE_BYTE(work_ram, 0x8410, (rom_size >> 8) & 0xFF);
    WRITE_BYTE(work_ram, 0x8411, rom_size & 0xFF);

    /* $FF841A: game ID */
    WRITE_BYTE(work_ram, 0x841A, (game_id >> 8) & 0xFF);
    WRITE_BYTE(work_ram, 0x841B, game_id & 0xFF);

    printf("[SEGA CHANNEL] Game loaded at $%06X, size $%06X\n",
           (unsigned int)load_addr, (unsigned int)rom_size);
  }
  else
  {
    printf("[SEGA CHANNEL] Failed to fetch game ID %d\n", game_id);
  }
}

/************************************************************
 *  Menu ROM save/restore
 ************************************************************/
void sega_channel_save_menu_rom(void)
{
  if (sc_saved_menu_rom)
  {
    free(sc_saved_menu_rom);
    sc_saved_menu_rom = NULL;
  }

  sc_saved_menu_size = sc_adapter.rom_size;
  sc_saved_menu_rom = (uint8 *)malloc(sc_saved_menu_size);
  if (sc_saved_menu_rom)
  {
    memcpy(sc_saved_menu_rom, cart_rom, sc_saved_menu_size);
    printf("[SEGA CHANNEL] Saved menu ROM (%u bytes)\n", (unsigned int)sc_saved_menu_size);
  }
}

int sega_channel_restore_menu_rom(void)
{
  if (!sc_saved_menu_rom || sc_saved_menu_size == 0)
  {
    printf("[SEGA CHANNEL] No saved menu ROM to restore\n");
    return 0;
  }

  memcpy(cart_rom, sc_saved_menu_rom, sc_saved_menu_size);
  sc_adapter.rom_size = sc_saved_menu_size;
  sc_adapter.active = 1;

  printf("[SEGA CHANNEL] Restored menu ROM (%u bytes)\n", (unsigned int)sc_saved_menu_size);
  return 1;
}
