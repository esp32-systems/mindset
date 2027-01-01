# Changes

Newest first.

## 1st January 2027 : version 1.6

- **Ctrl-F11 opens the menu**, and closes it. It was Print Screen, which Windows and Linux use for a picture of the screen. Print Screen is now an ordinary key.
- **The Windows and Linux downloads have `control.py`**, which works the emulator from a script or the command line. It needs Python 3. `control.md` has its commands.
- `install.md` explains the launcher, which keeps several emulators on the board.

## 1st January 2027 : version 1.5

- **On the SD card, everything but the ROMs is in `/software/mindset`**, which was `/mindset`. Move yours, or it won't find them. That is the games, the disks, and the settings. The ROMs stay in `/systems/roms/mindset`.
- **The function keys are the computer's own again** : of those that controlled the emulator only Ctrl-F12 (turbo) is left, and the rest is in the menu (Print Screen).
- **On the PC, a file is started by its name by itself**, as the last thing on the line. `-start` is for one on the storage. `usage.md` has them.
- The parts that the emulators have in common are in one place, https://github.com/esp32-systems/components, as `source/shared`. Nothing is different to use. A `git clone` needs `--recurse-submodules`, or the first `make` fetches it.

## 29th December 2026 : version 1.4

- **On the SD card, the ROMs go in `/systems/roms/mindset`**, which were in `/roms`. **Everything else is in `/mindset`**. Move yours, or it won't find them.
- **A quick tap of Scroll Lock always stops it for the debugger**, and quick taps of the debugger's own keys work too. One that was let go before the debugger looked was missed.
- **The menu's lists start in `/mindset`**, if it is there and nothing has been chosen yet, and not at the top of the card.
- **The lists of files show everything.** What can't be used here is grey, after the rest.

## 28th December 2026 : version 1.3

- **Shift-Pause goes to the launcher's menu**, and so does Ctrl-Alt-AltGr with Shift, on a board that has the launcher.
- **`control.py` is the same in every one of these emulators.** What is only for this one is in `machine.py`, beside it. All the commands are in `documents/control.md`. Some have changed : `uncart 1` is `cart 1 -`, `run` takes its frames in decimal. It can `try` a file from the PC, and `shot` takes PNG or PPM.
- **The debugger's keys are the same in every one of these emulators.** Up and Down move its memory, and Escape runs it. They are all in `documents/usage.md`.
- **The debugger's cycles are those since the frame began**, in decimal.

## 26th December 2026 : version 1.2

- **The RS-232 module**, in the second bay : COM1 to MS-DOS and GW-BASIC. On the board it is the UEXT connector, and on the PC a TCP port, with `-uart`. `usage.md`.

## 26th December 2026 : version 1.1

- **The board's green LED flashes while something loads.**
- **The menu doesn't flash** as the selection moves : only the rows that changed are drawn.
- **In a list of files, a letter goes to the first name that starts with it**, and again to the next.

## 25th December 2026 : version 1.0

- **Version 1.0 is released.**

## 25th December 2026 : the reference design

It follows `/aux/systems/common/reference.md`. Five programs have the same pictures and sound as before (`../validation.md`).

- **The ROMs are files**, in `/roms/mindset` on the SD card, and no longer built in (`../roms.md`).
- **The ROMs, their disassembly, the disks and the Developer's Guide are out of the repository**, as they aren't ours to publish. They are still in the owner's copy.
- **The shared parts** are the COMX-35's. The worker on the second core, and the fast memory, were added to `common`.
- **The PC's display is 1280 x 720**, as the board's always was. It was 640 x 400.
- **The menu** is on Print Screen, as well as F12, and has everything on one page, with the speed and the mouse.
- **The debugger** is on Scroll Lock, where it was F10. So F10 is the Mindset's own F10, which was on Num Lock.
- **PRINT SCREEN and SCROLL LOCK**, the Mindset's, are on the keypad's * and Num Lock.
- **The disks and cartridges are remembered**, in `mindset.cfg`. The board always started with `mindset/disk0.imd`, and `cart1` and `cart2`, before.
- **`-speed`** replaces `-fast`, and **`-frames`** `-seconds`. `-dump` is new.
- **ESC** is the Mindset's. It closed the PC's program before.
- **`control.py`** has `key`, `menu`, `speed`, `run` (frames), `cores` and `roms`. Its old `run` is `dosrun`, and `shot` makes a PNG.
- **`runtests.py`** is new.

## 15th December 2026

It was written, in sixteen stages : `status.md`.
