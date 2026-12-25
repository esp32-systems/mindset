# Mindset Hardware

What the emulator has to reproduce. The sources are, in order of trust:

1. The Mindset Service Manual (Apr 84) and Software Developer's Guide, in
   `downloads/docs` (each with a `.txt` made by pdftotext).
2. The schematics on bitsavers (`pdf/mindset/schematic_set`, not yet downloaded).
3. MAME's driver (`downloads/mame/mindset.cpp`, by Olivier Galibert, BSD-3). It
   is a **reference only**: no code is copied from it. It is incomplete in
   places, and says so (see "Unknowns" at the end).

Where a fact comes only from MAME it is marked *(MAME)*.

## The Machine

| | |
| --- | --- |
| Made | 1984, Mindset Corporation (ex-Atari engineers). |
| CPU | Intel 80186 at 6MHz (12MHz crystal, divided by 2 inside the chip). |
| Supervisory processor | Intel 8042 (ROM 253002-001, U17, 2K) at 7.16MHz (14.318MHz / 2) *(MAME)*. Keyboard, real time clock, LEDs, beeper, the SYS CONFIG screen, power control. |
| Sound processor | A second 8042 (ROM 253006-001, U16, 2K) at 12MHz (deduced, see Sound), driving an 8 bit DAC. The manuals call it the "custom sound processor" (CSP). The emulator copies what it does, not the 8042 itself (see Sound). |
| Keyboard processor | Intel 8749 (ROM kbd_v3.0, 2K) at 6MHz, in the keyboard. Scans the keys, the mouse and the joystick, and sends to the supervisory 8042 on one line. |
| Display processor | Custom VLSI: reads video RAM, palette, modes, display interrupts. |
| Graphics coprocessor (GCP) | Custom VLSI blitter working on video RAM. |
| ROM | 32K BIOS ("ROM operating system"), version 1.7: two 16K EPROMs, U60 (even bytes) and U59 (odd bytes), at F8000-FFFFF. |
| RAM | 32K on the system unit, 96K more in the expansion unit, plus an optional 128K: 256K at most. |
| Video RAM | 32K at B8000-BFFFF, on its own graphics bus. |
| Display | NTSC, 60Hz, interlaced for the 400 line modes. RGB, composite and RF. |
| Floppy | In the expansion unit: Intel 8272 (uPD765), one or two 5.25" 360K drives (40 tracks, 2 sides, 9 sectors of 512 bytes: the IBM PC format). |
| Cartridges | Two slots: ROM, 8K NVRAM, or both. |
| Modules | Three I/O module bays on the system unit and three on the expansion unit: stereo sound, RS-232, parallel printer, modems. |
| Software | MS-DOS 2.11 (Mindset's own), GW-BASIC, Lumena, Designer, CAD Draft, games. Not IBM BIOS compatible at the hardware level: it traps IBM I/O ports and emulates them in software. |

### ROMs

The emulator's ROMs are in `documents/roms`:

| File | Size | CRC32 | What | Made from |
| --- | --- | --- | --- | --- |
| bios-1.7.rom | 32K | 3d8445ce | 80186 BIOS 1.7, at F8000-FFFFF | U60 (00474dc1, even bytes) and U59 (1434af10, odd bytes), combined |
| supervisor-8042.rom | 2K | 69da82c9 | supervisory 8042 | U17, 253002-001 |
| sound-8042.rom | 2K | 7bea5edd | sound 8042 (and the stereo module's); disassembled only | U16, 253006-001 |
| keyboard-8749-3.0.rom | 2K | 1c6aa433 | keyboard 8749, version 3.0 | kbd_v3.0 (not on bitsavers; from the local MAME ROM set) |

The originals, under their chip names, are in `downloads/firmware`. All the
CRCs match MAME's.

`bios-1.7.rom` is U60 and U59 interleaved (U60's byte n at 2n, U59's at 2n+1):
the 32K the 80186 sees at F8000-FFFFF. It checks out: its strings read
correctly, and the reset code at FFFF0 (offset 7FF0) is
`MOV DX,FFA0h / MOV AX,E03Ch / OUT DX,AX / JMP F800:0000`, which sets the
80186's upper memory chip select (UMCS) for a 32K ROM and jumps to its start.

## Memory Map (20 bit)

From the Developer's Guide, Appendix D.

| Address | Size | What |
| --- | --- | --- |
| 00000-07FFF | 32K | System unit RAM |
| 08000-3FFFF | 224K | Expansion RAM (96K standard, +128K option) |
| 40000-7FFFF | | Reserved (open bus) |
| 80000-9FFFF | 128K | Cartridge slot 1 |
| A0000-B7FFF | | Reserved |
| B8000-BFCFF | 32000 bytes | Video RAM: the frame buffers |
| BFD00-BFFFF | 768 bytes | Video RAM, reserved: the GCP's command area is here (BFD74-BFD7B) |
| C0000-DFFFF | 128K | Cartridge slot 2 |
| E0000-F7FFF | | Reserved |
| F8000-FFFFF | 32K | BIOS ROM |

- Video RAM is read by the display and GCP as **big endian** 16 bit words: the
  byte the 80186 writes at an even address is the high byte of the word the
  display sees *(MAME)*.
- MAME gives the machine 256K of RAM at 00000-3FFFF.

## Cartridges

Slot 1 is at 80000 and slot 2 at C0000, 128K each, in two halves of 64K. (The BIOS
calls them 0 and 1.) A cartridge is ROM, battery backed RAM (8K in Mindset's own),
or both. No ROM cartridge has been dumped : this is from the Developer's Guide,
section 8, and the BIOS (F800:1075-115C, 5C33-6101).

The first words of a formatted cartridge, low byte first :

| Offset | What |
| --- | --- |
| 0 | 4441h : the bytes "AD" |
| 2 | Flags, below |
| 4 | Sizes in 4K units. ROM with RAM : the low byte is the ROM's, the high byte the RAM's. Otherwise the first half's, and the second half's. |
| 6 | Where the RAM starts (the BIOS writes 0 here when it formats a RAM cartridge) |
| 8 | A ROM cartridge's program starts here |

| Flag | Meaning |
| --- | --- |
| bit 0 | ROM |
| bit 1 | RAM |
| bit 2 | Can be executed (the BIOS doesn't look at it) |
| bit 3 | The second of a pair of cartridges |
| bit 4 | The master of a pair ; **the BIOS starts only those with this set** |
| bit 5 | Needs a wait state |
| bit 8 | Has files (RAM) |

**Starting.** INT 19h tries slot 1, slot 2 and the disk in the order SYS CONFIG sets.
For a slot it calls INT EEH, AH = 14H, and goes on if the cartridge is formatted and
has ROM. It then adds up the first half's words, as many 4K units as the low byte of
word 4 says (its low 6 bits; 0 is taken as 64K, and adds up the whole half twice). If
they don't come to 0 it prints "Bad Cartridge in Slot 1" and waits for a key, but goes
on. Then, if bit 4 is set, it jumps to 8000:0008 or C000:0008.

**Not formatted.** AH = 14H then works out how much RAM there is, by writing to each 4K
of the first half and reading it back, and gives that for both halves (an 8K cartridge
gives SI = 0202h).

**RAM with files** (from the BIOS's format command, AH = 15H, and the guide's table 8-2) :
the number of blocks less 1 at 8, the block size as a power of 2 at 9, then a byte for
each block (the next block of the file, 1 for the last, 0 if free), the number of files,
and 20 bytes for each. A file whose first block is 1 or less has none.

The guide says AH = 19H (write) takes its data from ES:[BX]; the BIOS takes it from
ES:[SI], as the read command does.

## I/O Map

The 80186 has a 64K I/O space. Most devices are on 16 bit words, using the low
byte only (the 8042s and modules sit on even addresses) *(MAME)*.

| Port | What |
| --- | --- |
| 0000-7FFF | **IBM trap.** Any read or write here is caught: its address (and the data, for a write) goes into a small buffer, INT0 is raised and DMA channel 1 is requested. The BIOS reads the buffer and emulates the IBM device (CGA registers, the 8253, the 8259 and so on) in software *(MAME)*. |
| 8040 | Trap buffer, read by DMA channel 1 *(MAME)* |
| 8048 | Read: clear the trap interrupt *(MAME)* |
| 8050 | FDC control: bit 0 drive select, bit 1 motor on (high : MAME drives the drive's active low motor line with its inverse), bit 2 FDC reset (the BIOS sets it, then clears it) *(MAME)* |
| 8054 | FDC DMA data (read and write), for 80186 DMA channel 1. Each access runs the 8058 count down; at 0 it gives the 8272 its terminal count *(MAME)* |
| 8058 | FDC DMA count (16 bit): the BIOS writes the bytes to move less one (F800:0DC7) *(MAME)* |
| 805C | Read: clear the FDC interrupt *(MAME)* |
| 8060 | 8272 main status register |
| 8062 | 8272 data register |
| 8080-81FF | Six module bays, 64 bytes each, at 8080, 80C0, 8100, 8140, 8180, 81C0. While the supervisory 8042's P2 bit 6 is low, each bay returns its module's **ID byte** instead: 13 stereo sound, 3F/5F serial, 70 parallel printer, 73 RS-232 (bit 7 is its interrupt) *(MAME)* |
| 8280-8283 | Supervisory 8042 (UPI-41 data and status/command) |
| 82A0-82A3 | Sound 8042 (82A0 data, 82A2 address and status : see Sound) |
| 8300 | GCP: start (any write) |
| 8320 | Display: data register (which one is chosen by 8322) |
| 8322 | Display: control register |
| FF00-FFFF | 80186 peripheral control block (relocatable; this is where it starts) |

## Interrupts

The 80186's own interrupt controller, in master mode *(MAME)*:

| Input | Source |
| --- | --- |
| INT0 | FDC interrupt or IBM trap |
| NMI | The IBM trap (worked out from the BIOS : see The IBM trap) |
| INT1 | Vertical blank |
| INT2 | Display interrupt: at a programmable screen position (MAME fixes it at line 398) |
| | Until the display is written (stage 5) the emulator raises INT1 for lines 242-261 of each 262 line field and INT2 for line 199. |
| INT3 | Supervisory 8042 (its P2 bit 7, low active) |
| DRQ0 | Not used (DMA channel 0 is the memory refresh) |
| DRQ1 | FDC DMA (the BIOS sets channel 1, FFD0-FFDA, from port 8054 to memory or back : F800:0D4C-0DCE), and the IBM trap buffer *(MAME)* |

The BIOS uses software interrupts 10H-1FH for the IBM-compatible functions and
EEH and EFH for the Mindset's own (display, GCP, sound, clock, cartridges,
serial). Appendix E of the Developer's Guide lists the stack use of each.

## The 80186

Beyond the 8086 instruction set, the 80186 has:

- New instructions: PUSH immediate, PUSHA, POPA, IMUL with an immediate, shifts
  and rotates by an immediate count, INS, OUTS, ENTER, LEAVE, BOUND.
- Differences: shift counts are masked to 5 bits; an unknown opcode traps
  (interrupt 6); PUSH SP pushes SP as it is after going down (as on the
  8086; the 80286 changed this); IDIV can give the most negative quotient.
- A divide error, BOUND and an undefined opcode are "traps": they return to the
  instruction after the one that caused them, as on the 8086 (it is the 80286
  that returns to the instruction itself). Only the ESC trap is a "fault", which
  returns to the instruction (Intel's 80C186EB manual, page 2-43). It matters:
  MS-DOS 2.11's clock driver divides by 7 with the number of leap days since
  1980 left in DX, so from 2005 on the division overflows as it starts. The
  BIOS's handler is only an IRET.
- On chip: an interrupt controller, three 16 bit timers (timer 2 can prescale
  the others), two DMA channels, chip select logic, and the relocatable
  peripheral control block (relocation register at offset FEH).
- How the BIOS sets them up: the PCB stays at FF00 in I/O. It masks every
  interrupt (FF28 = 00FD), clears anything in service (eight non specific EOIs
  to FF22), sets the chip selects (FFA0-FFA8), and runs timer 0 prescaled by
  timer 2 to time the CPU. Once started, something reads the display
  registers twice a frame, presumably a frame interrupt (not yet traced).

## The Display Processor

Programmed through two ports: the control register (8322) and a data register
(8320) that reaches one of several internal registers *(MAME)*.

### Control register (8322) *(MAME)*

| Bits | What |
| --- | --- |
| 15 | Unknown (the BIOS always sets it) |
| 14 | Frame buffer shown: 0 the first, 1 the second (16000 bytes on) |
| 13 | IBM (CGA) layout: lines in two interleaved banks of 8K (4096 words) |
| 12 | Unknown: the BIOS sets it in one IBM mode (B300) |
| 11 | Interleave: 400 line (interlaced) modes |
| 10-9 | Bits per pixel: 0 = 4, 1 = 2, 2 = 1 |
| 8 | Large pixels: 320 across rather than 640 |
| 6-4 | Which register a read of 8320 returns |
| 3-0 | Which register a write to 8320 goes to |

### Data registers (8320) *(MAME)*

| Register | Write | Read |
| --- | --- | --- |
| 0 | Screen position: bits 8-11 horizontal, 12-15 vertical (0-15 each) | |
| 1 | Border colour index; also the palette index for register 4 | Video RAM at the interrupt position |
| 2 | Display interrupt position (x, y) | |
| 4 | Palette entry, then the index moves on: 9 bits, 3 each of red, green, blue (byte swapped), bit 9 genlock (transparent to external video) | |
| 5 | Genlock control | Bit 7 must be set before the palette is loaded: probably the field or vertical blank indicator |

### Modes

From the Developer's Guide (Table 4-1, INT EFH AH=00H), with the IBM modes from INT 10H:

| Mode | Resolution | Colours | Buffers |
| --- | --- | --- | --- |
| 0 | 320 x 200 x 1 bit | 2 | 1 or 2 |
| 1 | 320 x 200 x 2 bits | 4 | 1 or 2 |
| 2 | 320 x 200 x 4 bits | 16 | 1 |
| 3 | 640 x 200 x 1 bit | 2 | 1 or 2 |
| 4 | 640 x 200 x 2 bits | 4 | 1 |
| 5 | 320 x 400 x 2 bits, interlaced | 4 | 1 |
| 6 | 640 x 400 x 1 bit, interlaced | 2 | 1 |
| IBM | 320 x 200 x 2 and 640 x 200 x 1, CGA layout; text is drawn by the BIOS | 4 / 2 | |

- 16 palette entries from 512 colours (3 bits each of red, green and blue).
- 2 bit pixels use palette entries 0, 1, 4, 5 when 320 across, 0, 4, 8, 12 when
  640 across; 1 bit pixels 0 and 1 (native, 320 across), else 0 and 4 *(MAME)*.
- Reading register 5 is how the BIOS's frame interrupt handlers acknowledge the
  display (F800:5C00 reads it, then sends EOI 0D for INT1). MAME always returns
  0080; what bit 7 is, is unknown.
- The BIOS's start up runs through the modes (its GCP test): C212, 8212, C312,
  8312, A212, A312, 8012, 8112, 8512, then shows its start up screen in the IBM
  320 x 2 mode (A300 / B300), and after a key switches to 8500 (native 320 x 1
  bit) and leaves the drawing to the GCP.
- How the emulator lays out a field (provisional, until the raster is known):
  picture lines 0-199, bottom border 200-221, vertical blank (INT1 high) 222-241,
  top border 242-261. INT2 is high for the picture line register 2 gives.
- Pixels are packed from the top bit of each big endian word.
- A double buffered mode holds two 16000 byte frames; bit 14 picks the one shown.
- The visible picture sits inside a border whose position (register 0) moves it
  across a 751 x 480 raster *(MAME)*.

## The Graphics Coprocessor (GCP)

A blitter. The 80186 puts a parameter block in memory, writes its address at
BFD78 (offset) and BFD7A (segment) and a global mode at BFD76, then writes any
value to port 8300. When done, the GCP sets bits 8 and 9 of the status word at
BFD74, and bit 10 if it found a collision (the BIOS's GCP test, F800:6375-63AF,
fails without it; MAME sets all three always). The BIOS clears the status word
before each start and writes 0300 (bits 8-9) as idle (F800:5A9A). All the
GCP's words are big endian: the BIOS byte swaps every one it writes.

The BIOS's code uses segment BBE8 for the command area (BBE8:3EF4 = BFD74), and
its own parameter block is at BBE8:3F20.

Global modes (at BFD76, read big endian): 0101 and 0005 do a transfer *(MAME)*.
0501 is started three times at start up (F800:2ABE, F800:6182); the BIOS only
waits for done and uses no result, so what it does is unknown (perhaps a set
up). The emulator does nothing for it.

The parameter block (14 words) *(MAME)*:

| Offset | What |
| --- | --- |
| 0 | Mode (below) |
| 2, 4 | Source address, and the bit of its first pixel (15 = the top bit) |
| 6, 8 | Destination address and bit |
| 10, 12 | Width (in bits), height (in lines) |
| 14, 16 | Source and destination steps from one line to the next (bytes) |
| 18 | Source AND mask |
| 20, 22 | Source and destination segments |
| 24 | Destination write mask (its top bit lines up with the first pixel) |
| 26 | Collision: mask (high byte) and value (low byte) |

Mode bits: `-f-w wnpi ktxm mm--` *(MAME)*

| Bit | What |
| --- | --- |
| 14 | Fast: plain word copy |
| 12-11 | Pixel width: 1, 2, 4 or 8 bits |
| 10 | Invert collision flag |
| 9 | Pattern fill (one source word repeated) |
| 8 | Advance the source (0: one source word for everything) |
| 7 | Detect collisions (the BIOS's test sets it: F800:6380) |
| 6 | Transparent: pixels of value 0 (before any NOT) are not written |
| 5 | Right to left: the addresses and bits are the line's last pixel's (its top bit) |
| 4-2 | Logic: 0 src, 1 src AND dst, 2 src OR dst, 3 src XOR dst, 4-7 the same with NOT src |

The Developer's Guide, section 4 (now `documents/developers-guide.pdf`), describes
the BIOS's GCP commands (clipping, collision, custom characters, transfers),
which tell us more about what the hardware has to do.

What the BIOS shows about the parts MAME leaves out:

- **Right to left**: BLT COPY (F800:2CD5) takes flags in DX: 01 the source
  bottom to top, 02 the destination bottom to top (each negates its step and
  starts at the last line), 04 / 08 the source / destination right to left
  (each starts at the line's last pixel, F800:2E13 and 2E61); 04 or 08 sets
  mode bit 5. 10 is fast mode (then no right to left). It is what an
  overlapping copy needs, like memmove. The emulator reads the whole source
  line before writing it.
- **Collision**: the test sets bit 7 with a collision word of 0000 and expects
  bit 10 of the status. The emulator's guess: a collision is a written pixel
  whose old destination value matches the value under the mask (bit 10 of the
  mode inverts the match). The BIOS keeps a word of collision flags, one bit
  for each transfer of a call (F800:3ED0), which the GCP WAIT command returns.
- **Clipping** is the BIOS's own (F800:42E0): it trims the rectangle before
  starting the GCP, and notes that it did. The GCP doesn't clip.
- **The GCP's interrupt**: global mode bit 1 (0002) asks for an interrupt when
  the transfer is done (SET COLLISION/CLIP/DONE DETECT toggles it, F800:3E07;
  the BIOS's own transfers use 0005, or 0007 with it). It shares INT3 with the
  supervisory 8042 (the guide's table 2-1: "Keyboard/GCP"). The BIOS's INT3
  handler (F800:14D0) first deals with the 8042 (status bit 5: a key, ack 40,
  INT 09; bit 6: ack 41 and a user routine at BBE8:3F5D), then asks the 8042
  for its P1 (host command 00) and, if P1 bit 7 is low, writes port 8340 (taken
  to clear the GCP's interrupt) and runs its GCP handler (F800:3ED0: collision
  flags from status bit 10, then the user's routine). So the GCP's interrupt is
  wired to the 8042's P1 bit 7 (low active) as well as to INT3; the 8042's own
  code never reads that bit. Collisions and clips are reported through the done
  interrupt.
- **The supervisory 8042's host commands** (its code at 27E-2AF): with F1 set
  (a command), 00 returns P1, 01 P2, 02 T1 (the FDC interrupt), 80-FF read its
  RAM (at the command + 20h); others set P1 / P2 bits.
- **The 8042 has 128 bytes of RAM**, and addresses wrap at 7F: the key the
  keyboard sent is kept at RAM 2C, and the BIOS's key handler (F800:0645) reads
  it with host command 8C (8C + 20h = AC, which is 2C). With 256 bytes (the
  later UPI-42AH) every key reads as 00.
- **ALT-RESET** (RESET is scan code 87) resets the system, as ALT-CTRL-DEL does
  on a PC. It is the way out of the SYS CONFIG screen, which the BIOS shows at
  every start while the clock says "Power Fail".
- The BIOS's self-test (F800:6150-647A) checks every logic operation against a
  cleared and a set destination, the write mask, transparency and single pixel
  positions, and sets bit 0800 of 0040:001E (shown as "Graphics Co-processor
  Test Failed") if anything is wrong.
- The guide's figure 4-1 gives the palette word's monitor bits too: bit 15
  intensity, bits 14, 13, 12 red, green, blue, as well as the television's bits
  0-8 and the genlock key bit 9. A video of Vyper on a real Mindset with an RGB monitor
  (https://www.facebook.com/groups/retrocomputers/posts/2720565231306674/) agrees : its
  palette is 91CC, 0052, C116, 71F7 and, for the border, 2020, and the monitor shows a
  bright blue sky, black ground, red dials, a light panel and a green border. (The
  television bits give purple, olive, pink, white and dark blue.)
- The hardware isn't sent both : the BIOS, when set to a monitor (0040:0015 bit 14 clear, by
  SET DISPLAY DEVICE or the SYS CONFIG screen), moves the monitor's four bits down to bits
  0-3 before it loads the palette (F800:53D8) : blue 0, green 1, red 2, intensity 3. So the
  same word means different colours on each. The emulator shows whichever the BIOS is set to.
- The bright blue in the video is pure (no more red or green in it than in the black), so the
  intensity bit makes what is on brighter, and doesn't lighten the rest as IBM's does.

### How long a transfer takes

Not documented. What is known :

- The 80186 runs on during a transfer, and the GCP's busy line is on its **TEST pin** :
  the BIOS uses the WAIT instruction before it changes the parameter block again (30
  of them, as F800:2E8C). Other places wait for bit 9 of the status.
- In the video of a real Mindset (above), Vyper's opening shows a new picture every 3
  display frames, then 4 as the doors grow, then 8.2, 8.0, 7.45, 7.17, 7.17 and 7.0 as they
  go down. With instant transfers the emulator gave 2, 2 to 3, then 5 to 4.3.
- The emulator counts the words read and written (a normal transfer : the destination read
  and written, and the source if it advances ; fast : a read and a write ; pattern : a
  write), and 20 more to start, at **10 cycles of the 80186 each**. This gives 3, 4.4, 8.4,
  7.9, 7.6, 7.2, 6.8 and 6.2. The 10 is fitted, not read from anything, and from one
  program.
- About 4 cycles (a bus cycle) and an 80186 1.4 times slower than Intel's figures would fit a
  little better. But the BIOS sets the main RAM and the ROM to no wait states (LMCS 3FFC, UMCS
  E03C : external ready ignored), so nothing is known that would slow it. Only the middle
  range, with video RAM, uses the external ready (MMCS A1F8).

## Sound

The custom sound processor (CSP) is an 8042 running ROM 253006-001. The
emulator does not run that ROM: it does what the ROM's program does, worked out
from its listing and the Developer's Guide (section 5, appendices F and G).

### The hardware

- The 8042 writes the waveform to its P1 (an 8 bit DAC, 80H silent) and the
  volume to its P2 (00H mute, FFH full). The output is
  `(P1 - 80H) * P2 / 255` *(MAME)*.
- The 80186 talks to it as a UPI-41 peripheral at 82A0-82A3 (data and
  status/command, on even addresses). The guide says the CSP's input register is
  at the CSP's address + 2, for writing see-through data directly.
- The stereo module (ID 13) is a second identical 8042 and DAC, in a module bay
  (its UPI-41 at the bay's address).
- The BIOS's commands are INT EEH: AH=24H set sound mode, 25H set sound
  registers, 26H sound data (see-through), 27H stereo module check. AL chooses
  the on-board CSP, the stereo one, or both (Table 5-4).

### Modes (Table 5-1)

| Mode | Name | Voices |
| --- | --- | --- |
| 1 | Music | 4 sine voices, each with volume, attack/decay and AM; voices 1 and 2 also FM and frequency ramping |
| 2 | Sound effects / music | 3 voices as mode 1, with a sine table address mask and noise for voices 1 and 2 |
| 3 | Max voice | 6 voices, a ramp wave, one volume for all, no modulation |
| 4 | See-through | The 80186 writes the DAC directly; volume set to half |

### What the CSP does

- **26 registers**, 8 bits each; what each one means depends on the mode. Table
  5-5 of the guide lists them.
- **Frequency**: two registers a voice make a 16 bit count. Pitch is
  proportional to it up to 7FFFH, then falls. Pitch (Hz) = count / 6.5536 in
  modes 1 and 3, count / 8.0282 in mode 2 (Table 5-2). Appendix F has the
  table of notes.
- **Volume**: linear, 00H silent to FFH loudest; one register a voice (one for
  all in mode 3).
- **Waveform**: a 256 byte sine table (Appendix G), peaks at 40H and C0H,
  stepped through continually. In mode 2 the table address is ANDed with a mask
  first (FFH: a sine; 3FH: roughly a ramp at four times the pitch).
- **Noise** (mode 2, voices 1 and 2): an 8 bit random register changing at about
  10kHz, ANDed with the voice's noise mask and XORed into the high byte of its
  frequency count.
- **Modulation control register 1**: bits 0, 2, 4, 6 enable attack/decay for
  voices 1-4 (odd bits must be 0). Cleared as each note is played.
- **Modulation control register 2**: bits 0-3 AM for voices 1-4, bits 4-5 FM for
  voices 1-2, bits 6-7 frequency ramping for voices 1-2.
- **Attack/decay**: every 3.2ms the attack value is added to the volume until
  the next add would overflow; then the decay value is subtracted every 3.2ms
  until the next would go below 0; then it stays. Shares its register with AM.
- **AM**: the volume follows a second sine wave at value / 0.8192 Hz (falling
  above 7FH), from half volume at its positive peak to zero at its negative peak.
  The volume register then has no effect.
- **FM** (voices 1-2): a second sine wave, at value / 0.8192 Hz, sets the low
  byte of the frequency count (0-FFH). Shares its register with ramping.
- **Frequency ramping** (voices 1-2): a signed 16 bit count added to the
  frequency count every 3.2ms, sweeping up then down.
- **See-through**: SOUND DATA takes about 22 microseconds a byte; faster
  programs write the input register directly.

### The interface (82A0-82A3)

Read from the sound ROM (its input interrupt, 2D3) and the BIOS (F800:1597, 1600).

- A byte written to **82A2** (command) is an address in the 8042's 128 bytes of
  RAM. A byte to **82A0** (data) is stored there. That is all : the registers, and
  the mode, are variables of the ROM's program. Nothing is ever sent back.
- Reading 82A2 gives the UPI-41's status : bit 1 is set until the byte is taken (9
  of the 8042's cycles, 11 microseconds), bit 3 is set if it was a command. The BIOS
  waits for bit 1 to clear before each byte, up to 0.8 seconds if it never does.
- In see-through mode the DAC is given the last byte written to **82A2**.

| RAM | What |
| --- | --- |
| 00,01 / 02,03 | Voice 1 / 2 frequency, low and high |
| 04,05 / 06,07 | Voice 1 / 2 phase |
| 1B | The tick, 31 down to 0 |
| 1C-1F | Volumes, voices 1-4 (mode 3 : 1C for all) |
| 20-23, 24-27, 28-2B, 2C-2F | Voices 3, 4, 5, 6 : frequency low, phase low, frequency high, phase high |
| 30,31 ... 36,37 | Voices 1-4 : attack and decay ; or AM's speed and phase |
| 38,39 / 3A,3B | Voice 1 / 2 : FM's speed and phase ; or the ramp, low and high |
| 40,41 / 42,43 | Mode 2, voice 1 / 2 : noise mask, sine table mask |
| 50 | The mode wanted : bit 0 mode 1, bit 1 mode 2, bit 2 mode 3, bit 3 mode 4 |
| 51, 52 | Modulation control registers 1 and 2 |
| 53 | Attack (even bits) and decay (odd bits) now happening, voices 1-4 |
| 70-72 | The noise generator |

### How it makes the sound

- The program is a loop that steps each voice once and gives each a turn at the DAC.
  So the voices are mixed by taking turns, and the output is their average, weighted
  by how long each is there.
- The loop is 81 of the 8042's cycles in mode 1, 98 in mode 2 and 80 in mode 3. The
  guide's pitches (10,000 and 8,163 loops a second) make a cycle 1.25 microseconds,
  so its clock is **12MHz** (deduced, not seen on a schematic).
- The modulation is 32 jobs, one a loop, so each is done about every 3.2ms. A job that
  has something to do makes its loop 7 to 13 cycles longer.
- Attack stops one step before the volume would overflow. Decay takes off its value
  and one more each time.
- The noise's "random" numbers are the ROM's own code, page 200-2FF.
- A new mode is looked for once in 32 loops in modes 1 and 2, and every loop in modes
  3 and 4.

### The stereo module

The BIOS finds it by its ID (13) in any bay, then uses the bay's first port as data and
the third as command. The emulator has one in the first bay (8080, 8082).

Not known : which CSP is the left side. The emulator takes the main board's as left and
the module's as right.

## The Supervisory 8042 and the Keyboard

- The 80186 sees it as a UPI-41 peripheral at 8280.
- Its P2: bit 0 yellow LED, bit 1 green LED, bit 2 red LED (all low on), bit 6
  module ID mode (low: the bays show their IDs), bit 7 INT3 to the 80186 (low
  active) *(MAME)*.
- T0 is the serial line from the keyboard (the 8749's P2 bit 6); T1 is the FDC
  interrupt, inverted *(MAME)*.
- It keeps the real time clock and the SYS CONFIG screen's settings (below).
- The keyboard 8749 drives a matrix of 11 rows (P1 bits 0-7, P2 bits 0-2,
  low active) and reads 9 columns (its data bus and T1). P2 bits 5 and 7 low
  read the mouse and joystick connectors instead (below).
- 84 keys, 10 function keys, a SYS CONFIG key, and an on/off rocker that resets
  the keyboard's processor.
- The serial line (keyboard ROM 372-3A5) : the 8749 sends a byte as P2 bit 6
  high then low (a start), the 8 bits from bit 0 (RRC), a parity bit (F0 : 1
  if the byte has an odd number of ones, so even parity), then low. Each bit is held by a delay loop (3C0 : about 56
  machine cycles, 140us at 6MHz), so a bit lasts about 2.3 scanlines. The 8042
  polls T0 for it (JNT0 at 101, 121, ...). The emulator keeps the line's
  changes with where in the scanline they fell (`supervisor.c`).
- At start up the supervisory 8042 turns the red LED on.

### What passes between them

Read from the two ROMs (`documents/disassembly`, the addresses below are theirs) and
checked by running them : `supervisor_function.c` does the same without them (stage 16;
`-realroms` runs the ROMs instead).

**The 80186 and the 8042.** The status (8282, read) : bit 0 a reply is waiting (OBF),
bit 1 the 8042 hasn't taken the last write yet (IBF), bit 3 (F1) set by a command with
bit 6 set and left so, bit 4 the time is about to change (the last tick of a second),
bit 5 a byte from the keyboard is in RAM 2C, bit 6 the alarm has gone off. INT3 is
asserted while bit 5 or 6 is set. Commands (8282, written) :

| Command | What |
| --- | --- |
| 00-3F | Bits 1-0 : 0 reply P1 (ANDed with its pins), 1 P2, 2 and 3 the FDC's interrupt (0 if it is asserted, else 1). Data written next (8280) goes to P1 (bit 0 clear) or P2 |
| 40, 41 | The key (40) or the alarm (41) has been taken : its status bit is cleared, and INT3 ends when neither is set |
| 60 | (Bits 6 and 5 set) turn the power off |
| 80-BF | Reply the RAM at the command + 20H (7 bits) ; data written next goes there |

The 8042 has no buffer : each byte from the keyboard is put in RAM 2C, sets status bit
5 and asserts INT3, whether the last was read or not. Bytes it keeps for itself : **70**
(the keyboard has started) turns the power on a second later, **7E** (the on/off
switch) turns it off. **6x** starts a mouse report, and the 4 bytes after it are passed
on whatever they are.

**The keyboard 8749.** Everything is done in its timer's interrupt, a tick : its timer
starts again 6 cycles into a tick and overflows 800 later, so ticks are 806 or 807
machine cycles apart (806.68 on average, 2.02ms at 6MHz), more when a tick takes
longer than that. It counts ticks, and :

- **Every 6** (100-1A6) it reads the 11 rows. In each row that has changed, new keys
  (pressed) then keys let go (released) give codes from its table (page 3, 300-352 :
  row x 8 + column), released ones + 80H. It doesn't start the count from column 0
  for each, but goes on from the last key it gave, so a row with both gives wrong
  codes for the releases, and can move the rest of the rows' codes on one. The real
  one does this, so the emulator does too.
- **Ghosts** (1A7) : a row with new keys that shares two or more columns with another
  row's keys has none taken (three keys at a rectangle's corners look like four).
- **The locks** : CAPS LOCK and SCROLL LOCK are read on the ninth column (T1) of rows 6
  and 10, and give 3A and 46 (+80H up) as they change.
- **Every 10** (236-2A7) it reads the two connectors, and sends five bytes if they
  are new (see below).
- **Every 2** (372-3A5) it sends the next byte waiting : the serial line, above, takes
  about 720 cycles.
- **Every tick** (359) the last key pressed counts down to its repeat : 255 ticks, then
  every 25 (0.5s, then 20 a second). Letting it go stops it.
- Bytes wait in a ring of 20 (RAM 20-33). If keys fill it, it is emptied and one FF
  is sent instead (13F).
- As it starts it sends 70 to say so (the ring is filled with 19 of them), and as its
  line goes from high to low then, the 8042 takes it for a byte : a 0 first.

**Timing, and the one difference.** The 8042 looks for a start bit only between the
80186's commands (JNT0 at 101, 121, ... and 278). A byte that starts while it is
answering a run of commands (reading the clock is 16) is lost, or misread as FF. The
replacement takes every byte, so it never loses one; otherwise the 80186 sees the same
bytes, in the same order, within a millisecond of the same time.

### The mouse and the joysticks

The keyboard has two connectors, read alike (the 8749's ROM, 236-298, about 50
times a second). P2 bit 5 low selects the BIOS's device A, the left one; P2 bit 7
low selects device B, the right one. (Which is which side: the ISV Toolkit's IDA
calls the left one port A.) Then four reads of the bus:

| P2 | Bus bits 0-3 |
| --- | --- |
| bit 4 high, bit 3 high | X, low half |
| bit 4 high, bit 3 low | X, high half |
| bit 4 low, bit 3 low | Y, high half |
| bit 4 low, bit 3 high | Y, low half |

- Bus bits 4 and 5 are buttons 1 (a mouse's left) and 2, low when pressed.
- **A mouse** gives signed bytes: how far it has moved since it was last read,
  right and down positive *(the directions checked with Lumena and Designer)*.
- **A joystick** gives its switches, low when closed, in either half of either
  axis: bit 0 up, 1 down, 2 left, 3 right.
- The 8749 sends the 8042 five bytes: 60 + A's buttons (bits 2-3) and B's (bits
  0-1), A's X and Y, B's X and Y. It does so when the buttons change, when a
  byte's halves differ, or when a byte isn't what it was. So steady movement of
  -1 (FF) or 11H, 22H ... a read isn't all sent.
- The BIOS's keyboard interrupt (F800:0874-0941) adds the movements up, and INT EEH
  AH=1FH (F800:13A0) gives them and sets them to 0: AL and AH the switches and
  buttons of A and B (bits 0-3 and 4-5), BX and CX A's X and Y, DX and SI B's.
  A joystick's switches are added to its X and Y too, which mean nothing.
- The Service Manual's diagnostics want the mouse on the right and the joystick
  on the left; IDA wants the mouse on the left; Lumena takes either.

### The clock and the settings

The supervisory 8042 stays powered while the Mindset is plugged in, and keeps these
in its RAM. The host reads and writes them with commands 80H up (the RAM address is
the command + 20H, and 7 bits), and programs with INT EEH. Read from the 8042's ROM
(003D-01DE) and the BIOS (F800:11D0-1330); all are plain binary, not BCD.

| RAM | What | Command | INT EEH, AH = |
| --- | --- | --- | --- |
| 20 | Flags: bit 1 wake-up on, bit 2 alarm on | 80 | 08 read, 09 write |
| 21 | 0 if the time is right, 1 if it was lost ("Power Fail") | 81 | 0A write, 0B read |
| 22, 23, 24 | Seconds, minutes, hours (0-23) | 82 | 0C read, 0D write (BL, BH, CL) |
| 25 | Day of the week, 1 (Sunday) to 7 | 85 | 0E read, 0F write (BL) |
| 26, 27, 28 | Day (1-31), month (1-12), year | 86 | the same (BH, CL, CH) |
| 29, 2A, 2B | The alarm's seconds, minutes, hours | 89 | 10, 11; 12 sets its routine |
| 2C | The key | 8C | |
| 3D | Settings: bit 5 valid, bit 6 beeper on, bit 4 television (not a monitor), bits 3-2 cartridge 2's place in the load order (0-2), bits 1-0 cartridge 1's; the disk has the one left | 9D | |
| 3E | The screen's position (6D to start with) | 9E | |

- When it starts, the 8042's program fills 20-3F with 01 (004C). With bit 5 of 3D
  clear, the BIOS stops at the SYS CONFIG screen; with it set, it shows the
  MINDSET logo, or starts the disk. ALT-SYS CONFIG shows the screen at any time.
- **The year** is from 1900: DOS's clock driver takes 80 to 127 and adds 1900, and
  uses 1 January 1980 for anything else. So 2026 is 126, and the last year DOS
  can have is 2027. (The SYS CONFIG screen shows its last two digits.) The time
  of day is right in any year.
- MS-DOS 2.11 writes the date back as it starts. From 2005 on the weekday it
  writes is wrong (its division overflows: see The 80186), so the SYS CONFIG screen
  then shows rubbish for the day. DOS works out its own weekday.
- The emulator puts the time and the settings back each time the 8042 starts
  (`settings.c`). The settings are in a text file, `mindset.cfg`.

### The board's Ethernet

Not the Mindset's: the Olimex board's, used to get the time. An IP101 at address 1
on the management bus (MDC 31, MDIO 52), reset GPIO 51, its 50MHz clock in on
GPIO 50, and the ESP32-P4's usual RMII pins: TX_EN 49, TXD 34 and 35, CRS_DV 28,
RXD 29 and 30.
- The emulator's keys : the Mindset's RESET is F12 (but F12 alone opens the
  emulator's disk menu, so only ALT-F12, ALT-RESET, reaches the Mindset), and
  its F10 is Num Lock (the PC's F10 stops in the debugger).

## The IBM trap

Worked out from the BIOS (F800:6558-6998) and the diagnostics disk's trap test,
with MAME for the ports.

- Every IN or OUT to ports 0000-7FFF is caught, and goes into a buffer as two
  words : for a write the port, then the data bus (a byte to an odd port is in
  the high half) ; for a read the port with bit 15 set, then a word that isn't
  used (0 in MAME).
- The buffer raises DRQ1. The BIOS has DMA channel 1 ready (control A247 : words,
  source synchronised, 8 of them) from port 8040 to BBE8:3ED4, whenever the
  FDC isn't using it. When the buffer has been taken the trap interrupts : INT0
  *(MAME)*, and NMI, whose vector is the BIOS's trap handler. Reading 8048
  clears it.
- The handler (F800:6574) takes each entry, looks the port up in a table, calls
  its routine, and sets the DMA up again. A read's routine returns AL, which the
  handler leaves in the program's AX : so the IN gets its value after it has
  finished. Ports not in the tables do nothing.

| Port | Read (table F800:647C) | Write (table F800:64DC) |
| --- | --- | --- |
| 0020 | | End of interrupt, passed to the 80186's |
| 0040, 0042, 0043 | | The 8253 : the timer 0 rate, the speaker's pitch (the sound 8042), the mode |
| 0060 | The key (the 8042's command 8C) | |
| 0061 | What was last written | The speaker on or off (the sound 8042) |
| 0201 | F0 : no joystick buttons | |
| 03D4, 03D5 | 3D5 : the cursor's address, high or low | The 6845 : only registers 0A, 0B (cursor shape), 0E, 0F (cursor address) |
| 03D8 | | The CGA mode : sets the BIOS's mode 0-6, keeping the display memory. Video off (bit 3) is ignored |
| 03D9 | | The CGA colours : the background, or the border in text modes, and the palette |
| 03DA | 09 and 00 by turns : retrace, then not | |
| 02F8-02FF, 03F8-03FF | A serial module's registers, if fitted | The same |
| 0278-027A, 0378-037A, 03BC-03BE | The printer module's | The same |

## Disks

- The software on bitsavers is in ImageDisk (`.imd`) files
  (`software`, names in lower case): boot, utilities, DOS, BASIC, Lumena,
  CAD Draft, Designer, 4-Point Graphics, PC Paintbrush, an animation and a
  diagnostics disk; `msdos-2.11.imd` is MS-DOS 2.11 (1985).
- Most are 360K IBM PC format (40 cylinders, 2 sides, 9 sectors of 512 bytes).
  `msdos-2.00.imd` is MS-DOS 2.00 (VER says so). Lumena, Designer,
  GW-BASIC and 4-Point Graphics are copy protected : they read cylinder 40, which
  no dump has ; `software/` has them patched, the originals in `software/old/`. Vyper (`software/vyper.imd`) is single
  sided, 36 cylinders, and its first track has ten sectors, numbered 1-9 and 12
  (copy protection, it seems).
- The emulator reads the IMD files as they are (`disk.c`): each track a list of
  sectors with the IDs (C, H, R, N) they were written with.
- **The BIOS's disk start up** (F800:0B7E): it sets 8050 bit 2 (reset) and clears
  it, reads 805C, sets INT0 level triggered (FF38 = 13), then waits for the
  8272's interrupt and senses it, expecting ST0 C0 ("ready changed", drive 0),
  then gives a specify and recalibrates.
- **The BIOS's transfers** (F800:0D4C-0DCE): DMA channel 1 between port 8054 and
  memory, its count (FFD8) the bytes, and 8058 the bytes less one.
### Hard disks

There was one for the Mindset (`software/format-hard-disk.imd` is its format program, 1985), with
a BIOS of its own that isn't in the ROM dumped. What DOS expects of it, from MS-DOS 2.11's IO.SYS
and that program's source :

- If INT 41H's vector isn't 0 there may be hard disks. INT 13H AH=08, DL=80H gives how many in
  DL ; DOS uses up to four.
- INT 13H AH=82H, 83H and 84H read, write and verify AL sectors at ES:BX, as an IBM PC XT's 02-04,
  but the first is a number in DH:CX, counted from 0. DOS asks for more than 64K in one call.
- AH=87H formats the drive.
- Sector 0 is a partition table as the XT's. DOS takes the first partition of type 1. Its first
  sector must start with E9, end with 55 AA, and have the partition's start and size in its table.
- The boot sector's job is small : IO.SYS at 0060:0000, MSDOS.SYS after it (its offset from there
  in AX), the drive in DL, and a jump to 0060:0000.

`harddisk.c` does the calls, for directories of the storage ; the top of it says how.

- MAME's software list is `/usr/share/games/mame/hash/mindset_flop.xml`.

## Unknowns

These are not settled by the documents read so far. The schematics, the BIOS
disassembly and the Developer's Guide should answer most of them.

- **Display timing**: the exact raster, where vertical blank starts, and how the
  display interrupt position maps to a line. MAME guesses.
- **GCP**: right to left transfers, collision detection, its interrupt, and how
  long a transfer takes. MAME leaves them out.
- **The IBM trap**: what ports 8044 (written) and 804C (read) do.
- **8042 interfaces**: what the supervisory 8042's P1 does (MAME ignores it).
- **Cartridges**: no ROM cartridge has been dumped, so nothing real has been tried.
  What an address beyond a small cartridge's memory reads isn't known : FF here, but
  the BIOS's check for how much RAM there is looks for the memory repeating.
- **Power control** through the supervisory 8042.
- **Start up, as far as the emulator goes** (stage 4): the BIOS talks to the
  supervisory 8042 at once, sets up the sound 8042, then waits for a key (INT 16h, F800:0607). With a key
  (`-type`), it starts the GCP and waits at F800:2AD0 for bit 9 of the GCP's
  status word (BFD74) : the GCP's "done", stage 6.
- **Port 804C**: the BIOS reads a word from it at the start of its disk routine
  (F800:0B24) and throws it away : perhaps a strobe. It is not in MAME's map.
- **The 80186's timer inputs** (TMR IN0, IN1): what they are wired to. The
  emulator takes them as held high, so the timers count; the BIOS's start up
  (which runs timer 0 off timer 2, F800:00A0-00E3, to time the CPU) agrees with
  MAME to 0.02%.
