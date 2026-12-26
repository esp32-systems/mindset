# AI status

**Version 1.1 is released**, and its own files were tried on Linux, Windows (Wine) and the board, where it keeps to full speed (26th December 2026).

Read this first. It is for whoever picks the project up.

## What it is

An emulator of the Mindset for the Olimex ESP32-P4-PC, and for the PC with SDL3. Everything works but what is in `../limits.md`. It follows the reference design, `/aux/systems/common/reference.md`, since 25th December 2026.

## Where things are

| | |
| --- | --- |
| `source/mindset` | The application : options, the ROMs, keys, menu |
| `source/components/mindset` | The machine : `../components/mindset.md` has its files |
| `source/components/cpu80186` | The CPU, its peripherals, and its debugger |
| `source/components/mcs48` | The 8042 and 8749 (`-realroms`, and disassembling) |
| `source/components/clock` | The time : the PC's, or from the network |
| The other components | The COMX-35 emulator's, through Cybervision's. `common` also has a worker on the second core, and fast memory |
| `source/scripts` | `control.py`, `dosdisk.py` (DOS disks), `makecart.py`, `tracecompare.py` (against MAME), `guide_convert.py` (the scanned guide) |
| `source/vision` | VisiOn's mouse driver, and what installs it : `plangui.md` |
| `hardware.md` | What is known of a real one, and from where |
| `plans.md`, `status.md` | The plan it was made to, and how each stage was done. The paths in them are from before the reference design |
| `disks`, `documents/reference` | The disks ; the ROMs, their disassembly and the Developer's Guide. Not committed |

## Working rules

- **The board is shared.** Use it only when the owner says so for that time, and as `/aux/systems/board.md` says. `make compile` is always all right.
- **Commit at the end of each stage, and push it.** It is https://github.com/esp32-systems/mindset : `github.md`.
- Build for the PC and the board, and run `tests.md`, before each commit.
- Change a document in the same commit as what it describes. Take things out of `todo.md` when they are done.
- No code is copied from MAME. FreeGEM's (GPL) may be, for GEM, in a directory of its own with its licence.

## Known traps

- **The drawing is done by the second core** (`video.c`), from a queue. Anything drawing on the frame buffer gets it with `DSPGetFrameBuffer()`, which waits for that (`DSPSetWait`).
- **The queue, the video RAM and the BIOS must be in the chip's own RAM** (`COMFastMemory`). It is slower otherwise, and the log says so.
- **Bits of `machine.c` run at different rates** : a line at a time, the fractions carried.
- **The menu and the debugger stop the Mindset**, and no key held then is seen until all are up (`SUPKeyboardWait`).
