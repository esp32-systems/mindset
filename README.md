# mindset

### The Mindset computer, emulated on the ESP32-P4-PC board and on a PC

This is an emulator for the Mindset, the 1984 computer with an 80186, a graphics coprocessor, 16 colours from 512 and six voice sound. It runs the Mindset's own ROMs on the Olimex ESP32-P4-PC (HDMI, USB keyboard and mouse) and, the same code, on a PC. `documents/limits.md` has how close it is.

MS-DOS 2.00 and 2.11, GW-BASIC, Lumena, Designer, PC Paintbrush and the game Vyper run, at full speed on the board.

| | |
| :-: | --- |
| **The machine** | 256K, two floppy drives and the stereo sound module. The BIOS runs its real ROM; the supervisory and keyboard processors are done by what their ROMs do (their ROMs can be run instead). |
| **Disk images, not disks** | ImageDisk files (`.imd`) or plain images (`.img`), from the SD card, or a directory on the PC. What is written to a disk is in its file a couple of seconds later. |
| **Hard disks** | A directory on the SD card is drive C, its files ordinary ones. MS-DOS 2.11 starts from it. |
| **Cartridges** | ROM, and battery backed RAM kept in a file. `makecart.py` makes a ROM cartridge from a program. |
| **The menu** | F12, over the Mindset's screen : choose the disks and the cartridges, or reset. The Mindset stops while it is open. |
| **The clock** | Right from the start : the PC's time, or, on the board with a network cable in, from the internet (NTP). |
| **The settings** | What the Mindset's SYS CONFIG screen sets is kept in a text file, `mindset.cfg`. |
| **Mouse and joysticks** | A USB mouse, and USB gamepads (or the numeric keypad). |

### Debugging, and control from the PC

| | |
| :-: | --- |
| **The debugger** | On the board and the PC : F10 stops the Mindset and shows the 80186's registers, code, interrupts, timers and memory. Step, step over, breakpoint, reset. |
| **The log** | On the board's USB-C port (`make serial`) : how it starts, and every 5 seconds how busy it is. |
| **`control.py`** | Talks to the board through its USB-C port, or to the PC's emulator, while the Mindset runs : copy files to and from the SD card, change disks, copy files on and off DOS disks, type, take a picture of the screen, read and change memory. |
| **Running a program** | `control.py run program.com` puts a program made on the PC on a disk and runs it, with no SD card swapping. |

## Documents

| | |
| --- | --- |
| [install.md](documents/install.md) | Setting up the board, and building it |
| [gettingstarted.md](documents/gettingstarted.md) | Using it : the keys, disks, the menu, the debugger, `control.py` |
| [limits.md](documents/limits.md) | What it doesn't do |
| [hardware.md](documents/hardware.md) | What is known of the Mindset's hardware |
| [developers-guide.pdf](documents/developers-guide.pdf) | Mindset's Software Developer's Guide, cleaned up |
| [disassembly](documents/disassembly) | The four ROMs, disassembled |
| [mame-differences.md](documents/mame-differences.md) | Where this and MAME's Mindset differ |
| [plan.md](documents/plan.md), [status.md](documents/status.md) | What is done, how, and what is to come |
| [software](software/README.md) | The disks |

## Acknowledgements

- Bitsavers, for the manuals and the disks.
- MAME's Mindset driver, which worked out much of the wiring. (None of its code is here.)
