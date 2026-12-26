# Limits of the emulation

What the emulator doesn't do, or does differently from a real Mindset. There was none here to compare it with : it is made from Mindset's manuals, the ROMs, and what others have found out. [hardware.md](development/hardware.md) lists what isn't known, and [mame-differences.md](development/mame-differences.md) where MAME has it differently.

## The machine

- **256K of RAM**, two floppy drives, the stereo sound module and one RS-232 module : no other size, and none of the other modules (parallel, modem).
- **The RS-232 module has only its two data lines**, as the board's connector has. The inputs that say the other end is there (CTS, DSR, carrier) always do.
- **The hard drive** isn't the Mindset's : its controller isn't there, only what DOS asks of it (below).
- **Cartridges** do what the BIOS expects of them, but no real one has been copied, so none has been tried. The wait state some need is not counted.
- **The IBM trap** is there (a program using an IBM PC's ports has them caught, and the Mindset's BIOS does what it can with them), so IBM programs run as far as they did on a Mindset, which is not all of them.
- **Speed** : on the board, DOS takes about 55-60% of one of the two cores, and Vyper's busiest scenes 70%, the display being drawn by the other core (Lumena took 77% before stage 16, which saved about 17% of a core). Something much heavier than Vyper could run slow.
- **The supervisory and keyboard processors** are done by function, not by running their ROMs (`-realroms` runs them, on the PC). The 80186 sees the same bytes, in the same order, within a millisecond of the same times, but for one thing : the real supervisory processor loses a key or mouse byte that comes while it is answering a run of the 80186's commands, and this never loses one.

## The 80186

- Whole instructions, with the times in Intel's data sheet. Waiting for memory is not counted.
- The interrupt controller's slave and cascade modes, the timers' external inputs, and moving the peripherals into memory are not done. Nothing tried uses them.

## The display

- **A line at a time** : a change part way along a line shows from the next one.
- **The border is black**, not the colour the Mindset sets, and the screen's position (SYS CONFIG) is kept but doesn't move the picture.
- **The raster's exact timing** isn't known : where the vertical blank starts is a guess.
- **A monitor or a television** : the colours are right for either, but a television's blurring isn't done.
- **On the board**, when the whole picture changes at once, part of it can show a frame (1/60s) late.
- DOS's text scrolls slowly, about 8 lines a second. That is the Mindset's BIOS, which redraws each character that has changed.

## The graphics coprocessor

- A transfer takes 10 cycles of the 80186 a word. That was fitted to a video of a real Mindset, so it is about right, not exact.
- Collision detection, and transfers from right to left, follow what the BIOS does with them. One mode the BIOS sets (0501) does nothing here, as what it is for isn't known.

## Sound

- The sound processor isn't run : the emulator does what its ROM does, so a program that gives it code of its own would not work.
- Which of the stereo module's two sides is left is a guess.

## Disks

- `.imd` files, and plain images of 160K, 180K, 320K and 360K.
- The controller works by the command, not the exact time a disk takes to turn. Copy protection that reads unusual sectors works if they are in the image (Vyper's are) ; what depends on timing won't.
- Four of the programs check for a track their images don't have, and are patched (`development/software.md`).
- `control.py` and `dosdisk.py` can use directories on a disk, but not make them.

## Hard disks

- Only MS-DOS 2.11 sees them. 2.00 has no code for one.
- 32MB each, and 4,000 files and directories (512 in the top one).
- Files whose names aren't 8.3 are left out (the log says which), and left alone.
- Files changed from outside are seen after a reset.
- Hidden and read only files, and the disk's label, are forgotten at a reset.
- DOS's FORMAT and FDISK can't write to them, and say so. `SYS` isn't needed.
- A file DOS is still writing isn't on the storage until it is closed, and one of more than 8MB can't be written.
- Programs that are copy protected, or look for floppies themselves, may not run from one. GW-BASIC's `basic.com` is one : delete it there, and `basic` runs `basic.exe`.

## The clock

- DOS 2 takes years from 1980 to 2027. After that it will say 1980.
- The board has no clock of its own : with no network, the Mindset starts with its time not set.
- A time set in DOS lasts until the next reset.

## Not tried

A real gamepad, SHIFT held at the start on the board, and the board's clock with the cable plugged in late.
