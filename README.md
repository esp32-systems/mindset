# mindset

### Mindset emulation on the ESP32-P4-PC board

This is an emulator for the Mindset, the 1984 computer with an 80186, a graphics coprocessor, 16 colours from 512 and six voice sound. It runs on the Olimex ESP32-P4-PC (HDMI, USB keyboard, mouse and gamepads, SD card) and, with the same code, on a PC.

Its ROMs and disks aren't here : `documents/roms.md` says what they are, and where they go. `documents/limits.md` says how close it is to a real one.

| | |
| :-: | --- |
| **The machine** | 256K, two floppy drives and the stereo sound module. |
| **What runs** | MS-DOS 2.00 and 2.11, GW-BASIC, Lumena, Designer, PC Paintbrush and the game Vyper. |
| **Disks** | ImageDisk files (`.imd`) or plain images (`.img`). What is written is in the file a couple of seconds later. |
| **Hard disks** | A directory on the SD card is drive C, its files ordinary ones. MS-DOS 2.11 starts from it. |
| **Cartridges** | ROM, and battery backed RAM kept in a file. `makecart.py` makes a ROM cartridge from a program. |
| **The menu (Print Screen)** | The disks and cartridges, resetting, and the speed. |
| **The debugger (Scroll Lock)** | The registers, code disassembled, interrupts, timers and memory. Step, step over, run to a breakpoint, reset. |
| **Your own programs** | `control.py dosrun program.com` runs a program made on the PC. |

```
make -C source/mindset run ARGS="-disk0 msdos-2.11.imd"       on the PC
make -C source/mindset upload                                 on the board
```

## Documents

| In `documents/` | |
| --- | --- |
| `install.md` | Putting a ready made version on the board, or on Windows |
| `roms.md` | The ROMs it needs, and where they go |
| `usage.md` | How to build it and use it, the options, the disks, the keys, and `control.py` |
| `limits.md` | What isn't emulated, or isn't exactly |
| `enhancements.md` | What it has that a real one doesn't |
| `validation.md` | Programs that were tried |
| `todo.md` | What is left to do |
| `components/` | A page for each part |
| `development/` | For working on it. Start with `aistatus.md` |

It is under the MIT licence (`LICENSE`), with some parts by others (`NOTICE`). Bitsavers has the manuals and disks. MAME's Mindset driver worked out much of the wiring, though none of its code is here.
