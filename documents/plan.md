# Mindset Emulator Plan

## Goal

Emulate a Mindset computer (1984, 80186) well enough to start its BIOS, boot
Mindset MS-DOS 2.11 from the archived floppy images, and run its graphics
software (Lumena, Designer, the demonstration disk), on the PC (SDL3) and on the Olimex
ESP32-P4-PC.

Hardware facts are in `hardware.md`.

## Rules

- **No copied code** except from `/aux/claude` (chiefly `/aux/claude/c65-emulator`).
  MAME's driver, the manuals and anything else on the web are references for how
  the hardware behaves; the code is written new. The 80186 and MCS-48 cores are
  written from the Intel manuals.
- **Comment heavily**: the c65-emulator's banner at the top of every file (name,
  purpose, date, author), a comment on every function, on every structure field,
  and on every line whose purpose is not plain. A register write says which bits
  do what. Where a behaviour comes from a manual or from MAME, say which.
- The c65-emulator's coding conventions, layout and Makefiles.
- **No demos and no test programs**, to begin with. Nothing is written for the
  Mindset to run, and there are no test apps for the cores. Each part is
  checked by running the Mindset's own software (the BIOS, its diagnostics, DOS
  and the applications) and, where it helps, by comparing with what MAME shows
  when it runs the same thing (MAME run as a program, not its code).

## Approach

- C, laid out as the c65-emulator is: library modules, one app, and a runtime
  that is the hardware abstraction layer (SDL3 on the PC, ESP-IDF on the board).
  The same machine code runs on both.
- **Take from the c65-emulator unchanged** (or nearly): `common`, `display`
  (HDMI), `usb`, `keyboard`, `hid`, `sound`, `storage`, `control`, the runtime,
  `source/environment` and the Makefiles, the debugger's frame, the disk menu,
  and the scripts (`control.py`, `bin2c.py`).
- **Write new**: the 80186 core, an MCS-48 (8042/8749) core, the Mindset
  machine (memory, I/O, interrupts), the display processor, the GCP, the 8272
  floppy controller (reading ImageDisk files itself), and the custom sound
  processor (as a synthesiser).
- **Run two microcontrollers' real ROMs** (supervisory 8042, keyboard 8749)
  on an MCS-48 core, rather than imitating them. Their protocols with the 80186
  are not documented; their ROMs are 2K each and the core is small. Later
  (stage 16), once the machine boots, the two can be replaced together by code
  that does what they do, using a log of what passes between them and the 80186
  as the specification.
- **Emulate what the sound 8042 does, not the 8042 itself.** The Developer's
  Guide (section 5, appendices F and G) describes it as a sound chip: four
  modes, 26 registers, the voices, envelopes, AM, FM, ramping, noise and the
  sine table. It becomes a synthesiser that makes samples at the output rate.
  The bytes the 80186 sends it (choosing a mode, setting registers, see-through
  data) are not documented, and must be read from the BIOS's INT EEH handler and
  a disassembly of the sound ROM, so that programs that write to it directly
  work too.
- Emulate the 8272 at the level of its commands, reading and writing sectors of
  plain 360K images; no bit level emulation.
- Time the machine a scanline at a time, as the c65-emulator does: each
  processor runs a line's worth of its cycles (the 80186 about 381 at 6MHz,
  60Hz, 262 lines), then the display draws the line.

## Feasibility on the ESP32-P4

- The 80186 at 6MHz averages about 1 million instructions a second. The
  c65-emulator runs a 3.5MHz 4510 in 65% of a core; an 80186 instruction does
  more work (ModR/M decoding, segments), so expect it to take most of one core.
  It must be measured early (stage 1 on the board).
- The two MCS-48s together run about 0.9 million simple instructions a
  second: cheap, but not free. They can run on the second core with the sound if
  need be.
- The sound synthesiser costs a few voices per output sample, and needs no
  processor running behind it.
- Memory is small: 256K RAM, 32K video RAM, 32K ROM, 6K of MCU ROM.
- **Display**: 1280 x 720. The 200 line modes are shown 3 rows per line (600
  rows); the 400 line modes alternately 2 and 1 rows (600). 640 pixels across are
  doubled, 320 quadrupled: 1280. The border fills the 60 rows above and below.

## Layout

```
source/
  apps/mindset/            the emulator (main.c, help.txt, the ROMs as C arrays)
  library/cpu80186/        80186 core, disassembler
  library/mcs48/           8042 / 8749 core, disassembler, UPI-41 host interface
  library/mindset/         the machine: memory, I/O, 80186 peripherals, trap,
                           modules, cartridges, keyboard matrix, debugger hooks
  library/mindvideo/       display processor: modes, palette, border, interrupts
  library/gcp/             graphics coprocessor
  library/fdc8272/         floppy controller and drives
  library/(c65 modules)    common, display, usb, keyboard, hid, sound, storage, control
  runtime/                 SDL3 runtime (from the c65-emulator)
  scripts/                 control.py, bin2c.py, guide_convert.py
documents/                 hardware.md, plan.md, status.md, and later the same
                           set the c65-emulator has (install, gettingstarted, limits)
software/                  the floppy disk images (.imd)
downloads/                 manuals, ROMs, MAME's driver (reference only)
```

## Stages

Each stage ends with something that can be seen working.

### 0. Skeleton (done)

- Copy the environment, runtime and generic library modules from the
  c65-emulator; rename what says C65. Leave out its demos and its test apps
  (testcpu, testdisplay, testsound and the rest).
- The mindset app opens the window (PC) or the HDMI screen (board), fills it
  with a colour and reads the keyboard.
- Done when: `make emulators` and `make build` both work, and the board shows
  the screen.

### 1. The 80186 core (done)

- All 8086 instructions, the 80186 additions (PUSH immediate, PUSHA/POPA, IMUL
  immediate, shift by immediate, INS/OUTS, ENTER/LEAVE, BOUND), the 80186
  differences (shift counts masked to 5 bits, interrupt 6 on unknown opcodes),
  segment prefixes, REP, the flags (including the undefined ones as an 80186
  leaves them, where known), interrupts, NMI, single step, and cycle counts from
  Intel's 80186 data sheet.
- Memory and I/O through callbacks; byte and word accesses.
- A disassembler, for the debugger and for traces.
- Checked by running the BIOS (stage 3 onwards): its own start up tests of the
  CPU, RAM and ROM checksum are the first test of the core. A wrong result shows
  in a trace, compared by hand with the manuals and with MAME's debugger on the
  same ROM.
- Done when: it disassembles the BIOS correctly, and runs the BIOS's opening
  code on the board faster than 6MHz.

### 2. The MCS-48 core (done)

- The 8048 instruction set with the 8042's UPI-41 additions (the DBB data and
  status registers, IBF/OBF, F1, the host's command and data writes) and the
  8749's (the same core with an external bus read for the keyboard's data
  lines), the timer and counter, T0, T1, P1, P2.
- **Speed with all the CPUs running.** On the board, run the 80186 on the BIOS
  and the two MCS-48s on the supervisory and keyboard ROMs together, interleaved
  a scanline at a time as the machine will be (the 80186 at 6MHz, the supervisory
  8042 at 7.16MHz, the keyboard 8749 at 6MHz; an MCS-48 takes 15 clocks a cycle).
  Log how fast each runs, and the time the three take together as a share of real
  time, so the headroom left for the display, GCP, floppy and sound is known
  before they are written. If it is too tight, decide then whether the MCS-48s go
  on the second core, or the keyboard 8749 is replaced sooner (stage 16).
- Done when: a disassembly of the three ROMs reads as sensible code, and the
  three CPUs together run faster than real time on the board, with the share of a
  core they take recorded in `status.md`. The supervisory and keyboard ROMs are
  run properly, and so checked, from stage 4; the sound ROM is only
  disassembled, to learn its interface (stage 9).

### 3. The machine, to the first device (done)

- The memory map: RAM, video RAM, the ROM (`documents/roms/bios-1.7.rom`,
  the two halves already combined), cartridge slots
  (empty), open bus elsewhere.
- The 80186 peripherals: the control block and its relocation, the interrupt
  controller (master mode), the three timers, the two DMA channels.
- Every I/O port in `hardware.md` as a stub that logs what it gets.
- A debugger: the c65-emulator's frame with the 80186's registers, the
  disassembly, memory, breakpoints, step and step over.
- Done when: the BIOS runs from reset (FFFF0) and the log shows where it waits.

### 4. The supervisory 8042 and the keyboard (done)

- The supervisory 8042 and keyboard 8749 running their ROMs, joined through T0,
  the 80186 talking to the 8042 at 8280 and taking INT3.
- The keyboard matrix filled from the PC keyboard, mapped by position. The map
  comes from the Developer's Guide (Appendix C, scan codes) and MAME's input
  list.
- The LEDs in the log (and later on screen).
- Done when: the BIOS gets past the keyboard and clock checks.

### 5. The display processor (done)

- The control and data registers, the palette (512 colours), the border and the
  screen position, all the native modes and the IBM layouts, the two frame
  buffers.
- Vertical blank (INT1) and the display interrupt at its set position (INT2).
- The register-5 status bit the BIOS waits for.
- Drawn a line at a time into the c65-emulator's frame buffer, scaled as above.
- Done when: the BIOS's start up screen and the SYS CONFIG screen show. (The
  start up screen shows. Everything after it, SYS CONFIG included, the BIOS
  draws with the GCP, so that check moved to stage 6.)

### 6. The graphics coprocessor (done)

- The command area at BFD74, the parameter block, all the logic modes, pixel
  widths, transparency, masks, pattern fill, fast copy and the status bits.
- Then what MAME leaves out, worked out from the Developer's Guide's GCP
  commands and the BIOS: right to left, collision detection and clipping, the
  GCP interrupt.
- Instant at first; a rough time per word later, if software depends on it.
- Convert the Software Developer's Guide (PDF) to a clean PDF in `documents/`
  (`developers-guide.pdf`, by `scripts/guide_convert.py`) : normal flowing text
  (paragraphs joined, page headers, footers and numbers removed, tables kept as
  tables), without the text the OCR picked up from the figures. The GCP's
  commands are in its section 4.
- Checked with what the BIOS, the diagnostics disk, Lumena, Designer, PC
  Paintbrush and the POP demo draw, compared
  with the guide and with MAME.
- Done when: the BIOS's text (drawn by the GCP) is right in every mode, and the
  SYS CONFIG screen shows (moved here from stage 5).

### 7. Floppy disks and DOS (done)

- ImageDisk files read directly (`disk.c`), each track's sectors with their own
  IDs; plain images by their size; disks written back after writes.
- The 8272 at command level (specify, recalibrate, seek, sense, read and write
  data, read ID, format), FDC control at 8050, the DMA count, the interrupt (INT0
  and the supervisory 8042's T1), with the 80186's DMA channel 1 moving the data.
- Two drives; images on the SD card (board) or in a directory (PC); the
  c65-emulator's disk menu to change them.
- Done when: MS-DOS boots from `msdos-2.00` / `msdos-2.11`, DIR works, and a file can be
  written and read back.

### 8. The IBM trap (done)

- Ports 0000-7FFF caught, the buffer, INT0 and DMA channel 1, as the BIOS
  expects. The layout of the buffer comes from the BIOS's handler.
- Done when: an IBM PC program that writes to the CGA ports runs. (ANSI.SYS, which
  writes 3D8 and reads 3DA for each line it scrolls. PC Paintbrush and 4-Point
  Graphics run too, but haven't been seen to write them.)

### 9. Sound (done)

- First, work out the interface: disassemble and comment the sound 8042's ROM
  and the BIOS's INT EEH sound commands (24H-27H), and write down in
  `hardware.md` how each byte to 82A0-82A3 is taken (mode, register number and
  value, see-through data, status), and anything the guide leaves out (how the
  six max voice voices are mixed, what happens when features clash).
- The custom sound processor as a synthesiser, from the guide: the four modes;
  the 26 registers; 16 bit frequency counts (pitch = count / 6.5536 Hz in modes 1
  and 3, / 8.0282 in mode 2, falling above 7FFFH); linear volume; attack and
  decay every 3.2ms; AM and FM at value / 0.8192 Hz; signed frequency ramping
  every 3.2ms; the sine table and its address mask; the noise register (about
  10kHz) masked and XORed into the frequency; see-through mode writing the DAC
  at half volume.
- Samples made at the c65-emulator's output rate, through its sound module.
  Register changes are timestamped within the frame so that see-through
  sampling (writes every 22-50 microseconds) plays correctly.
- The stereo module (ID 13) as a second synthesiser, left and right.
- Checked by ear against MAME, which runs the real sound ROM.
- Done when: the BIOS's beep, GW-BASIC's SOUND and PLAY, and the demonstration
  disk sound right.

### 10. Mouse, joystick and gamepads (done)

- The USB mouse into the keyboard 8749's movement counters and buttons; a USB
  gamepad (or the numeric keypad) as the joystick.
- Done when: Lumena and Designer can be drawn in with the mouse.

### 11. The real time clock (done)

- The supervisory 8042 keeps the clock, and its ROM is already run, so the time
  counts now ; but every start is as if its battery had failed : "Power Fail" on
  the SYS CONFIG screen, the date back at the start, and ALT-RESET needed before
  a disk boots.
- First, from the 8042's ROM and the BIOS (INT 1AH, the SYS CONFIG screen) : the
  commands that read and set the clock and the settings, where the 8042 keeps them
  in its RAM, and how it decides the power has failed. Write them into
  `hardware.md`.
- Set the clock from the host's at start : the PC's clock ; on the board, the
  ESP32's if it has been set (`control.py` gets a command to set it from the PC).
- With a network cable in the board, get the time from an NTP server. It mustn't delay
  the start, or matter if there is no cable or no answer.
- Keep the 8042's settings (TV or monitor, beeper, load priority, screen position)
  in a config file on the storage, so that they last, as the battery made them.
- Holding SHIFT down at power up ignores the config file, and starts with the
  default settings (so a bad setting can't leave the display unusable). The file
  is left as it is, until settings are next saved. On the board the USB keyboard
  takes a while to be found, so SHIFT is looked for in the first 5 seconds, and the
  machine starts again if it is down.
- Done when: "Power Fail" doesn't show, the machine boots a disk without ALT-RESET,
  DOS's DATE and TIME are right, the settings last over a restart, and SHIFT at
  power up starts without them.

### 12. The board (done)

- Run it on the ESP32-P4-PC: speed, frame pacing, sound, USB, SD card.
- Measure, and tune the 80186 core (decode tables, keeping hot state in
  registers, IRAM placement) until it keeps up.
- Vyper's busy scenes are the hardest seen so far : they run at 80-92% of full speed,
  and the sound breaks up there. The sound itself is only 2-3% of the time, so find
  what is (the GCP, the display or the 80186 : not yet measured).
- Look at moving things to core 1. The emulator runs on core 0, and core 1 has little to
  do. Measure first, then try what can be separated most cleanly : drawing the display
  (from a copy of the Mindset's frame buffer and registers, a frame behind), the two
  MCS-48s (joined to the 80186 only by the 8042's few registers and INT3), the sound.
  The GCP is harder, as the 80186 sees its memory change as it works. Weigh what is saved
  against the copying, the waiting and the sharing of the PSRAM and the cache.
- Done when: DOS, Lumena and Vyper run at full speed on the board.

### 13. Cross development and documents (done)

- `control.py` (from the c65-emulator): files, disks, typing, reading memory,
  loading and running a program.
- README, install, getting started and limits documents, as the c65-emulator
  has.

### 14. Cartridges (done)

- The two slots: slot 1 at 80000-9FFFF, slot 2 at C0000-DFFFF (128K each).
- ROM cartridges: an image file of up to 128K for each slot, read from the
  storage (a directory on the PC, the SD card on the board). No real ROM
  cartridge has been dumped, so the layout the BIOS looks for comes from the BIOS
  (how it finds a cartridge and boots from it) and the Developer's Guide.
- RAM (NVRAM) cartridges: 8K of battery-backed RAM, kept in a file and written
  back after writes (as the disks are), so it survives a restart. Cartridges with
  both RAM and ROM.
- The BIOS's RAM cartridge commands from the guide's section 8 (format, get
  entry, put entry, read, write) used as the check, with the file-structured
  format of tables 8-1 and 8-2.
- `-cart1` and `-cart2` on the PC. The disk menu also lets you put cartridges in
  and take them out.
- Document the slots and the cartridge header in `hardware.md`.
- Done when: the BIOS finds a cartridge image and starts it, and a RAM
  cartridge formatted through the BIOS keeps its files after a restart.

### 15. A virtual hard drive

A hard drive for DOS, without emulating the Mindset's real one : no controller, its ports or
its timing. The emulator does the work itself, when DOS asks for sectors.

It should work by patching the BIOS, with extra code or with opcodes that trap to the emulator,
so that no CONFIG.SYS is needed.

- The patch is made by the emulator to its own copy of the BIOS as it starts. The ROM file is
  left as it is, and with no hard drive image nothing is patched.
- The trap : an opcode the 80186 doesn't have, at a place in the BIOS only (anywhere else it is
  still the 80186's undefined opcode, interrupt 6). The emulator sees it, does the work on the
  registers and memory (the sectors copied straight to or from the image), and goes on.
- INT 13H is the natural place : the fixed disk's drive numbers (80H on) go to the trap, and the
  floppies' to the BIOS as before. Programs that use INT 13H for a hard disk then work too.
- DOS must also make a drive C of it. First find out, from IO.SYS on the MS-DOS 2.00 and 2.11
  disks, how it counts its drives and whether it asks INT 13H for a hard disk. If it does,
  that is all that is needed. If not, the patched BIOS has to add a block device to DOS's list
  once DOS has started : extra code in the BIOS's unused space, whose driver is the same trap.
- What it holds : an image file on the storage (the SD card, or the PC), a FAT disk the PC's
  tools can read and write as well. MS-DOS 2.x has only 12 bit FATs, at most 4,084 clusters,
  so about 32MB with 8K clusters.
- Look at using a directory on the storage in place of an image, so files can be copied with
  no tools. MS-DOS 2.x has no way to add a drive by file (that came with 3.1), so the emulator
  would have to make up a FAT from the directory : harder, above all for writing. An image
  first.
- Starting from it, with no floppy : the patched BIOS reads the image's first sector when there
  is no disk in drive A, as it does a floppy's. (The load priority on the SYS CONFIG screen is
  only the cartridges and the disk.)
- Programs that use the real drive's controller won't see it. `format-hard-disk.imd` shows the
  Mindset had one : see how it reaches the drive, and whether DOS's own support for it can
  be used.
- `-hard <file>` on the PC, `mindset/hard.img` on the board, and the disk menu and `control.py`
  show it.
- **Decided** : it only has to work in the emulator, on the PC and on the board. A real Mindset
  can't use it, having no trap.
- Done when: DOS has a drive C with no CONFIG.SYS, it starts from it with no floppy, files copied to it are there after a restart and can be read by
  the PC, and programs run from it.

### 16. Replacing the supervisory and keyboard processors (later)

Done only after DOS and the applications run (stage 12), when the real ROMs
have shown what they do. The two go together: with both replaced, the serial
line between them is no longer needed, and the only interface left is the
80186's, at 8280-8283.

- **Log first.** With the real ROMs running, log every byte and status read at
  8280-8283, INT3, the LEDs, P2 bit 6 (module IDs) and the FDC's T1, with the
  frame and cycle, while booting, typing (every key, repeat, the function keys,
  SYS CONFIG), moving the mouse, using the joystick, reading the clock and
  using the floppy. Where it helps, watch the same ports in MAME's debugger.
- **Read the ROMs.** Disassemble and comment the supervisory 8042's ROM and the
  BIOS's side (keyboard, clock, configuration, LEDs, power), and write the
  protocol into `hardware.md`: each command, its reply, the status bits, and
  when INT3 is raised.
- **Write the replacement**: commands from the 80186 answered as the 8042 does;
  keys from the host keyboard as the codes the 80186 expects (Appendix C); the
  mouse and joystick from USB directly; the clock from the host; the LEDs,
  module ID mode and INT3; the FDC interrupt path; power control.
- **Keep both.** A build option chooses the real ROMs or the replacement, so they
  can be compared on the same input; the logs from the first must match the
  second.
- Gains: no keyboard ROM needed, less processor time on the board, and simpler
  input handling. If the comparison shows differences that cannot be explained,
  the real ROMs stay the default.
- Done when: the logs match for all of the above, and DOS, SYS CONFIG and
  Lumena behave the same with either.

### 17. Extras (optional)

- RS-232 module (an 8250) on the UEXT connector / a TCP port.
- Parallel printer module to a file.
- Flat out mode (perhaps only while a disk is being used : see `status.md`, Disk speed).
- Consider a 640 x 480 display mode on the board (HDMI) in place of 1280 x 720 :
  the 640 x 400 picture one row a line, with 40 black rows above and below. Less
  to draw and no uneven 3-row scaling of the 400 line modes; check monitors and
  TVs take it.

### 18. VisiOn and its applications

Port VisiCorp's VisiOn (the first graphical desktop for the PC, 1983) and its applications
to the Mindset, using https://git.sr.ht/~nkali/vision-sdk : its notes on how VisiOn works
(`note/index.md`, and the `braindump`), and the tools and sample application it links to
(https://git.sr.ht/~nkali/vision-homebrew-test-app).

The applications are to be redesigned so that they can be started from the hard disk, and if
possible there is to be a cartridge version too, with the operating system and the rest on a
cartridge.

VisiOn's API is to be documented, in `documents` : the calls an application makes, the files it
is made of, and how it is installed, from the SDK's notes and what is found here.

- The cartridge version : the two slots have 128K each, 256K in all (stage 14). Add up VisiOn's
  own files first, to see what fits : it loads and drops pieces of its programs as it runs, so
  they might be read from the cartridge in place of the disk, with the documents on the hard
  disk or a RAM cartridge.

- What VisiOn wants, from those notes : an IBM PC XT with a hard disk, a 640 x 200 display,
  and a Mouse Systems mouse on COM1, by interrupts (IRQ4). Find out how much memory it
  needs : the Mindset has 256K.
- It needs the hard drive first (stage 15) : see whether VisiOn goes through DOS for it, as it
  must to use a virtual one.
- The display : see whether it writes to B8000 as a CGA's, or uses the ports as well, which
  the IBM trap (stage 8) would have to catch. Its drawing could then use the GCP.
- The mouse : either a serial module (stage 17) with a Mouse Systems mouse on it, or
  VisiOn's mouse driver replaced by one that asks the Mindset's BIOS (INT EEH, AH=1FH).
  The second is the one to do, as it could run on a real Mindset with its own mouse.
- It is known not to run on an IBM PC AT or in most emulators, so expect it to depend on the
  PC's hardware and timing.
- Its disks are encrypted and copy protected. VisiOn itself is still somebody's copyright
  (the SDK's licence says so ; the SDK's own files are MIT), so its disks and any patched
  copies don't go in the repository without a decision on that.
- **Decided** : the SDK's MIT licensed code may be used for this stage, its licence kept (an
  exception to the rule that no code is copied except from /aux/claude).
- Done when: VisiOn starts, its windows and menus work with the mouse, and its word
  processor, spreadsheet and graph applications run.

## Risks

- **The 80186 core's speed on the board.** It is the most work per emulated
  instruction of anything so far. Measure at stage 1, not stage 12.
- **Undocumented custom chips.** The display processor and GCP are known only
  from the guide's BIOS level description and MAME's partial work. The BIOS
  disassembly is the real specification; collision, clipping and right to left
  may stay uncertain.
- **Display timing.** MAME does not have it; software that changes the palette or
  mode on a display interrupt needs it right.
- **The sound processor's details.** Emulating its function means the guide
  and the ROM disassembly must between them be complete. Small differences
  (envelope rounding, mixing levels) can only be found by listening, against
  MAME.
- **Two microcontrollers.** Running their ROMs avoids guessing their protocols,
  but any mistake in the MCS-48 core shows as a hang far from its cause. The
  disassembler and a trace of each are needed from the start.
- **The IBM trap.** Only matters for IBM software, but its buffer layout is not
  documented.
- **The floppy images.** IMD files may have odd sectors or copy protection
  (Vyper's first track has a sector 12): they are read as they are, with each
  track's own sector IDs.

## Decisions

- **Repository**: `/aux/claude/mindset`, pushed to
  https://codeberg.org/paulscottrobson/mindset. `downloads/` (manuals, original
  ROM dumps, disk images, MAME's driver) is not committed; the ROMs the emulator
  uses are, in `documents/roms`.
- **Licence**: MIT. The modules taken from the c65-emulator (your own code, with
  no xemu in them) are released under MIT here. Nothing from xemu or MAME is
  used.
- **The machine**: the system unit with the expansion unit: 256K of RAM, two
  floppy drives and the stereo sound module, chosen from the command line as the
  c65-emulator's options are.
- **Disk images**: the emulator reads ImageDisk (`.imd`) files directly, keeping
  each track's sector IDs (so copy protected layouts work), and plain 160K-360K
  images by their size; written disks are saved in the form they were read
  (changed). `imdtoimg.py` is not needed.
- **No hardware**: none will be made for a real Mindset, so what would need some (the hard
  drive, cartridges) only has to run on the emulator, and may use traps to it.
- **VisiOn is software**: it might run on a real Mindset, so the port uses only what one has
  (its BIOS, its display, its mouse), with no traps to the emulator in VisiOn itself. The
  hard drive under it is reached through DOS, so it can be whatever the machine has.
- **The IBM trap**: kept, as stage 8, after DOS.
- **No demos and no test programs** to begin with (see Rules).
- **Sound by function**: the sound 8042 is a synthesiser, not a running ROM.
- **The supervisory and keyboard processors**: their real ROMs run; replacing
  them together is stage 16, later.

## Useful references

- `downloads/docs/Mindset_Software_Developers_Guide` (.pdf and .txt): BIOS
  calls, modes, GCP, sound, keyboard scan codes, memory map, interrupt use.
- `downloads/docs/Mindset_Service_Manual_Apr84`: the system, the parts, the
  diagnostics.
- `downloads/docs/ISV_Toolkit_Guide_Oct84`: programming notes for developers.
- `documents/roms`: the ROMs the emulator uses (the originals are in
  `downloads/firmware`).
- `software`: the floppy images (IMD), in the repository.
- `downloads/mame/mindset.cpp`: MAME's driver, reference only.
- bitsavers `pdf/mindset/schematic_set` (TIFFs) and `Mindset_Schematics`: to be
  downloaded when the display, GCP or trap details are needed.
- https://www.reddit.com/r/MindsetComputer/ and
  https://en.wikipedia.org/wiki/Mindset_(computer).

## First steps

1. Disassemble the BIOS (with the new disassembler, stage 1) and comment its
   start up, its 8042 protocol, its GCP calls and its trap handler. Fill in
   `hardware.md`'s unknowns from it.
2. Set up the skeleton (stage 0) from the c65-emulator.
3. Write the 80186 core, run the BIOS's opening code on it, and measure it on
   the board.
