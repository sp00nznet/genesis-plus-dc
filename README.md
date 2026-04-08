# Genesis Plus DC - Sega Channel Edition

A modified Genesis/Mega Drive emulator for the Sega Dreamcast, extended with **Sega Channel** network support over the Dreamcast's Broadband Adapter (BBA).

## Why This Fork?

This is based on [nextgeniuspro/genesisplus-dc](https://github.com/nextgeniuspro/genesisplus-dc), a port of Genesis Plus to the Dreamcast using KallistiOS. The upstream project is a solid, working Genesis emulator for DC hardware, but it has no networking support.

We forked it to add:

- **Sega Channel adapter emulation** - The Genesis Sega Channel hardware adapter is emulated at the I/O level, allowing Sega Channel ROMs and menu systems to function as they did on original hardware in 1994-1998.
- **BBA networking** - The Dreamcast's Broadband Adapter is used to connect to a Sega Channel server over TCP/IP, replacing the original coaxial cable TV infrastructure with modern networking. KallistiOS provides the full TCP/IP stack.
- **Sega Channel server integration** - Connects to our [Sega Channel revival server](https://github.com/sp00nznet/sega-channel-dreamcast) which serves game menus, ROMs, and metadata in the original Sega Channel protocol format.

## The Vision

Sega Channel was Sega's ahead-of-its-time game streaming service (1994-1998) that delivered Genesis games over cable TV. The Dreamcast was Sega's final console and the first with a built-in modem and optional broadband adapter. 

**This project closes the loop on Sega's legacy** - running the Sega Channel experience on Sega's own final hardware, using the network capabilities Sega pioneered in the console space. It's poetic in a way: the Dreamcast's BBA doing what cable TV infrastructure did in 1994, delivering Genesis games on demand.

The end goal is a self-contained Dreamcast disc (CDI) that boots into a Genesis emulator, connects to a Sega Channel server over BBA, and presents the full Sega Channel menu experience - browse games, download, and play - just like subscribers experienced in the 90s, but running on the Dreamcast.

## Architecture

```
Dreamcast (real HW or Flycast)
  |
  +-- KallistiOS (homebrew OS)
       |
       +-- Genesis Plus (emulator core)
       |     +-- Sega Channel adapter emulation (I/O layer)
       |
       +-- BBA Network Driver (RTL8139C)
             |
             +-- TCP/IP connection to Sega Channel server
```

## Building

Requires the KallistiOS toolchain (sh-elf-gcc cross compiler).

```bash
cd dreamcast-x
make all
```

### Creating a bootable CDI image

```bash
make genplus-x.bin
make 1st_read.bin
make selfboot
```

CDI image will be created in the `disc` directory. Can be burned to CD-R for real hardware or loaded directly in Flycast.

## Testing with Flycast

[Flycast](https://github.com/flyinghead/flycast) has full BBA emulation (RTL8139C over GAPS PCI bridge), which means you can develop and test the BBA networking without physical Dreamcast hardware. Flycast bridges the emulated BBA to your host's real network.

## Upstream

Original Genesis Plus by Charles MacDonald. Dreamcast port by Stuart Dalton (BlackAura). DC packaging by [nextgeniuspro](https://github.com/nextgeniuspro/genesisplus-dc).

## License

MIT License - see [LICENSE](LICENSE) for details.
