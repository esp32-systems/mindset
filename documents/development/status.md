# Status

How each stage was done, from before the reference design : its paths, keys and options are the old ones (`changes.md`). `aistatus.md` is the present.

Where the Mindset emulator is, so the work can be picked up. Read with `plans.md`
(the stages : each one finished is marked (done) after its title) and
`hardware.md` (what is known of the machine).

Last updated: 15th December 2026, stages 17 and 19 under way (18, GEM, planned).

## Done

| Stage | What | Commit |
| --- | --- | --- |
| 0 | Skeleton from the c65-emulator : build, SDL runtime, hardware modules | `061c6a5` |
| 1 | The 80186 core and disassembler, running the BIOS | `fbcc6a1` |
| 2 | The MCS-48 core and disassembler; ROM listings; the speed with all three CPUs | `ef9a8ec`, `69db6bf` |
| 3 | The machine : memory map, the 80186's peripherals, I/O stubs, the debugger | `bb206be` |
| 4 | The supervisory 8042 and the keyboard 8749, joined and connected; `-type` | `facdffb` |
| 5 | The display processor : registers, modes, palette, INT1 / INT2; `-seconds`, `-screenshot` | `dc332c7` |
| 6 | The GCP : transfers, right to left, collision; the Developer's Guide as a clean PDF | `fb65e50`, `5dce0b2` |
| 7 | Floppy disks : the 8272, IMD disks, MS-DOS boots and writes; the F12 disk menu; control.py | `3f4a092`, `5dce0b2` |
| 8 | The IBM trap : ports 0000-7FFF caught for the BIOS; GW-BASIC and 4-Point Graphics patched | `f8b49b6` |
| 9 | Sound : the sound processor by function, and the stereo module; `-wav` | `9b2d7cd` |
| 10 | The mouse, joysticks and gamepads | `f1e2cba` |
| 11 | The real time clock : the PC's time, or NTP on the board; the settings in `mindset.cfg` | `0a482b4` |
| 12 | The board at full speed : the display drawn by the second core | `3fd5b94` |
| 13 | `dosdisk.py`, and `control.py`'s DOS disks and `run`; the README, install, getting started and limits documents | `d447cd9` |
| 14 | Cartridges : ROM, RAM and both; `makecart.py` | `0a9d5d4` |
| 15 | Hard disks : directories of the storage as drives C to F, through a trap in a patched BIOS | `fd2e686` |
| 16 | The supervisory and keyboard processors by function (`-realroms` runs their ROMs); the board's internal RAM sorted out | `a8c5c82` |

### Stage 1 in detail

- `source/library/cpu80186` : the core (`include/cpu80186_execute.h`, included by
  one machine file after defining `CPU86_READ8`, `CPU86_WRITE8`, `CPU86_IN8`,
  `CPU86_OUT8`, `CPU86_INTA`), the state and interrupt lines
  (`src/cpu80186_state.c`), the disassembler (`src/cpu80186_disassemble.c`).
- `source/apps/mindset/main.c` is a **stand-in machine** for now : RAM 256K,
  video RAM, the BIOS (built in from `documents/roms/bios-1.7.rom` as
  `bios_rom.c`, made by the Makefile, not committed), I/O logged and reading FF,
  no interrupts. (Replaced in stage 3 by `library/machine`.)
- Checked against MAME : identical registers and addresses for the first
  239,320 BIOS instructions with MAME's I/O replayed, up to MAME's first timer
  interrupt. 28 instruction kinds covered so far; flags not compared (see below).
- Speed : about 20MHz emulated on the board (the real 80186 is 6MHz), 380MHz on
  the PC, measured in the BIOS's polling loops.
- The BIOS stops waiting for the supervisory 8042 (status port 8282).

### Stage 2 in detail

- `source/library/mcs48` : one core for the 8042 (`MCS48_UPI41`) and the 8749
  (`MCS48_8048`), a state each (`MCS48STATE`), so several run at once. The
  machine gives it the ROM and functions for the ports (P1, P2, BUS) and the test
  inputs (T0, T1, INT). It has the timer and counter, the INT / IBF and timer
  interrupts (003, 007), and the UPI-41's host side : `MCS48HostRead` /
  `MCS48HostWrite` (A0 0 data, 1 status / command), F0 / F1, `EN FLAGS` (P24 OBF,
  P25 not IBF). The 8243 expander's opcodes reach the port functions as ports
  4-7. `src/mcs48_disassemble.c` is the disassembler.
- Not yet checked against anything : the supervisory and keyboard ROMs are run
  with their pins connected in stage 4, which is their check.
- The three microcontroller ROMs are built in beside the BIOS (`supervisorRom`,
  `keyboardRom`, `soundRom` : made by the Makefile, not committed).
- **Speed with all three CPUs** (the plan's check) : `main.c` runs them a
  scanline at a time (15,720 lines a second : 381.7 cycles of the 80186, 30.4 of
  the 8042, 25.4 of the 8749, the fractions carried) and logs, each second, the
  multiple of real time and the share of a core.
  - Board : **x2.35 real time, 42.4% of one core** (80186 14.3MHz, 8042 17.1MHz,
    8749 14.4MHz, all in proportion). From stage 1's 20MHz for the 80186 alone,
    the 80186 is about 30% of a core and the two MCS-48s together about 12.5%.
  - PC : x54-64 real time, about 1.7% of a core.
  - So about 57% of the core is left for the display, GCP, floppy and sound,
    and the second core is unused. The keyboard 8749 need not be replaced early.
  - These are in the BIOS's polling loop, with the MCS-48s running unconnected.

### Stage 3 in detail

- `source/library/machine` : the machine.
  - `src/machine.c` : the memory map (4K page tables for reading and writing :
    RAM 256K, video RAM, the BIOS copied into RAM, open bus FF elsewhere,
    cartridge slots empty), the 80186 built with memory inline, and the run
    loop : a scanline at a time, the 80186 first (stopped early when one of its
    timers is due), then the two MCS-48s (still unconnected), then the timers
    synced. 60 frames of 262 lines. INT1 is high on lines 242-261 and INT2 on
    line 199, until the display (stage 5) sets them.
  - `src/io.c` : the I/O map. The PCB goes to the 80186's peripherals; every
    other port of `hardware.md` is a stub (reads FF / FFFF) that logs its first
    16 accesses with CS:IP and the stage that will do it, and counts them all
    for the five-second summary. `-replay` is here too.
  - `MCHRunFrame()`, `MCHRun()`, `MCHStep()`, `MCHPeek()`, `MCHReset()` (see
    `include/machine.h`).
- `source/library/cpu80186/src/cpu80186_peripherals.c` : the 80186's on-chip
  peripherals, from the data sheet : the PCB and its relocation, the interrupt
  controller in master mode (priorities, masks, priority mask, in service,
  poll, specific and non specific EOI, edge and level inputs, special fully
  nested), the three timers (alternate, continuous, prescaled by timer 2, MC,
  interrupts), the two DMA channels (unsynchronised, source or destination
  synchronised, timer 2 requested, TC, interrupt), the chip select registers
  (kept only). Not done : slave mode, cascade, the timers' external inputs (the
  TMR IN pins are taken as high), the PCB in memory.
- The 80186 core gained breakpoints (`cpu86.breakAddress[]`, checked only while
  `CPU86_LINE_BREAK` is set, so they cost nothing off) and `CPU86CyclesNow()`
  (the exact cycle count from inside `CPU86Execute()`, for the timers).
- `source/library/cpu80186/debugger` : the debugger, adapted from the c65's (its
  frame, keys and font). On the PC, `-debug` starts in it (not with
  `-headless`). It is always on : F10 stops the Mindset and shows it (the
  Mindset's own F10 is now on Num Lock), and its disassembly is in lower case. F1 reset, F2 code at CS:IP, F5 run, F7 step, F8 step over (CALL, INT,
  REP, LOOP), F9 breakpoint, hex digits for the code address (SSSS:OOOO) or with
  SHIFT / CTRL the data address, TAB held shows the display. It shows the
  disassembly, the registers and flags, the cycles, the interrupt controller and
  the timers, and memory. Checked only so far as it starts (no keys can be
  pressed headless).
- `main.c` is now just options and a real-time loop (`-fast` for flat out); it
  logs, every five seconds, how busy it is, CS:IP and the I/O summary.
- **Where the BIOS waits** (the stage's check) : it sets up the 80186, waits
  about 5 seconds for the supervisory 8042 (8282, status) and gives up, programs
  the display (8320 / 8322) and starts the GCP (8300) twice, waits on the sound
  8042 (82A2) for about 40 seconds, probes the module bays, the FDC and the
  trap, then sits in INT 16h at F800:0607-0612 **waiting for a key** in the
  keyboard buffer (0040:001A = 001C), reading the display registers twice a
  frame.
- Checked against MAME : with MAME's I/O replayed (the PCB's own reads now
  answered by the emulated peripherals, MAME's values only compared), identical
  for 239,206 instructions, to the BIOS's CPU timing loop at F800:00D5, which
  ends 2 passes in 10,300 later than MAME's (instruction timings, 0.02%).
- Speed : on the board, real time at 52-57% of a core (the stubs' counting of
  about 200,000 polling reads a second is most of the rise from stage 2's 42%;
  it goes as the devices are written). On the PC, 60-80 times real time
  (`-fast`).

### Stage 4 in detail

- `source/library/machine/src/supervisor.c` : the supervisory 8042 and the
  keyboard 8749 running their ROMs, wired as `hardware.md` gives : the 8042's
  host side at 8280 / 8282, its P2 to the LEDs (logged as they change), the
  module ID mode and INT3; the 8749's rows and columns to the key matrix (read
  from the PC's keyboard once a frame, by position : MAME's matrix, with START
  on right ALT and BREAK on right CTRL); the serial line from the 8749's P2 bit
  6 to the 8042's T0.
- The serial line : each CPU runs a scanline at a time, so the keyboard runs
  first and its changes of the line are kept with where in the line they fell;
  the 8042 reads T0 at the same point in its own time. (A bit lasts about 2.3
  scanlines.)
- `io.c`'s devices now have read and write functions; a device without them is
  a stub. Words are two byte accesses, the port and the next.
- `-type <text>` (and `-typedelay <seconds>`, default 60) presses keys in the
  matrix, to run headless.
- **The check** : the BIOS talks to the 8042 at once (stage 3 waited 5 seconds
  for it), the 8042 turns the red LED on, and a typed key goes 8749 → serial
  line → 8042 → 80186 : the BIOS leaves its INT 16h wait, talks to the 8042
  again and starts the GCP, then waits at F800:2AD0 for the GCP to finish
  (stage 6). It still waits about 40 seconds on the sound 8042 first (stage 9).
- Board : real time, 61% busy. PC : about 70 times real time.
- `documents/mame-differences.md` lists where the emulator and MAME differ in
  ways that may be bugs, and what isn't written yet.

### Stage 5 in detail

- `source/library/machine/src/video.c` : the display processor at 8320 / 8322
  (16 bit ports : a byte write is merged into the last word). The control
  register's modes (1, 2 and 4 bits a pixel, 320 or 640 across, native or IBM
  layout, interlace, two frame buffers), the palette (512 colours), the border,
  register 2's interrupt line and register 5, which the BIOS's frame interrupts
  read as their acknowledge. Video RAM is read as big endian words.
- The field (provisional) : picture lines 0-199, INT1 (vertical blank) high on
  lines 222-241, INT2 high on the line register 2 gives.
- Drawn a scanline at a time. A line is only drawn when its bytes, the mode or
  the palette have changed : each line's bytes are kept to compare. On the PC
  each Mindset line is 2 rows of the 640 x 400 frame buffer; on the board 3 rows
  of the 1280 x 720 one, 60 rows down, with the border drawn around it when its
  colour changes. 640 across at 4 bits a pixel (which can't fit in the 32K) is
  drawn black.
- Mode changes are logged. The BIOS's GCP test runs through C212, 8212, C312,
  8312, A212, A312, 8012, 8112, 8512, then shows its start up screen in the IBM
  320 x 2 bit mode : "(c) MINDSET Corp. 1983 Version 1.07 / System Diagnostics in
  Progress / Graphics Co-processor Test Failed / Press any key to continue...".
  (The GCP isn't written : stage 6.)
- After a key (or SYS CONFIG) the BIOS switches to 8500 (native 320 x 1 bit) and
  waits at F800:2AD0 for the GCP to draw the next screen. Until stage 6 the old
  text stays in video RAM, read in the new layout : cyan garble. Expected.
- `-seconds <n>` stops after n emulated seconds; `-screenshot <file>` then writes
  the frame buffer as a PPM (PC). `-type` has `\c` for SYS CONFIG.
- Board : real time, 64-73% busy. (Two things were costing it : a flush of the
  whole frame buffer each frame, needless as the rows go by DMA, and drawing
  every line every frame.) PC : about 68 times real time.

### Stage 6 in detail

- `source/library/machine/src/gcp.c` : the GCP, started by a write to 8300.
  Global modes 0101 and 0005 do the transfer in the parameter block the command
  area points to; 0501 does nothing (unknown). The transfer is instant : pattern
  fill, fast (word copy), and the normal one, bit by bit : source and
  destination bits, source mask, the eight logic operations, the write mask,
  transparency, pixel widths 1-8, not advancing the source, line steps (negative
  for bottom to top), right to left and collision detection. Status : bits 8-9
  done, bit 10 collision. The GCP works on all of memory (`MCHPoke`).
- Right to left and collision were worked out from the BIOS (`hardware.md`, the
  GCP section) : MAME leaves both out.
- **The check** : the BIOS's GCP self-test passes (no "Graphics Co-processor
  Test Failed", so no "Press any key" either), and the BIOS goes on to draw the
  Mindset System Configuration screen itself (TV / Monitor, Beeper, Program
  Load Priority, screen position, time, "RAM = 256k bytes", "Power Fail" : the
  clock isn't written, stage 11). Board : real time, 72% busy.
- `documents/developers-guide.pdf` : the Software Developer's Guide as a clean PDF
  (A4, 125 pages, contents, bookmarks, mixed case headings, the figures cut from the scan), made from the OCR text (`downloads/docs/Mindset_Software_Developers_Guide.txt`)
  by `scripts/guide_convert.py` : flowing paragraphs, headings and a
  contents list, the command layouts as labels and lists, tables kept, the
  figures' OCR text replaced by the pictures, many OCR mistakes put right (not all : check the PDF
  where it matters).
- The GCP's interrupt : global mode bit 1 asks for it ; it shares INT3 with the
  8042 and reads on the 8042's P1 bit 7, cleared by writing 8340 (worked out
  from the BIOS's INT3 handler : `hardware.md`).
- **The checks with disks** (after stage 7) : the diagnostics disk's disk,
  memory and keyboard tests pass ; PC Paintbrush draws its screen (menus, tools,
  palette) ; Designer draws its Master Menu ; the POP demo draws and animates its
  pictures ; Lumena shows its title and waits for the pen (stage 10).
- **A display bug found** : mode bits 10-9 are the pixels a byte as a power of
  2 (as MAME) : at 320 across 0 = 4 bits, 1 = 2, 2 = 1 ; at 640 across 0 = 2, 1 = 1.
  This fixed `msdos-2.11.imd`'s striped screen and the diagnostics' keyboard test.
- **Copy protection** : Lumena, Designer, GW-BASIC and 4-Point Graphics read cylinder 40, which isn't in
  the dumps (cylinders 0-39), so they refuse to run from them.
  The images in `software/` have the check patched out (`software/README.md` says where) ; the dumps as they were are in
  `software/old/`.
- Left : global mode 0501 (unknown).

### Stage 7 in detail

- `source/library/machine/src/fdc.c` : the 8272 at command level (specify, sense
  drive, recalibrate, seek, sense interrupt, read / write (deleted) data, read
  track, read ID, format), the ports 8050-8062, DMA channel 1 through port 8054
  with the 8058 count giving TC, the interrupt latch (INT0, cleared by reading
  805C ; the 8042's T1, inverted).
- `source/library/machine/src/disk.c` : two drives ; ImageDisk files read as they
  are (each track's sectors with their own IDs), plain 160K-360K images by size ;
  a written disk is saved 2 seconds after the last write, and when the emulator
  closes. Files come from the storage : `-storage <dir>` with `-disk0` / `-disk1`
  on the PC, `mindset/disk0.imd` on the board's SD card.
- **A stage 4 bug found** : the 8042 has 128 bytes of RAM, not 256, so every key
  read as 00 (the BIOS reads the key at RAM 2C as host command 8C). Keys now
  work : ALT-RESET leaves the SYS CONFIG screen and the BIOS boots the disk.
- `-type` : `\r` ALT-RESET, `\p` a second's pause, shifted punctuation (`>` etc.),
  and a modifier is pressed a frame before its key.
- The board : the rows above and below the picture are black (they were the
  Mindset's border colour).
- **The check** : `-disk0 msdos-2.00.imd -type '\r…'` boots MS-DOS (`msdos-2.00.imd` is
  2.00), its AUTOEXEC's DIR shows the files, `ver > hello.txt` writes a file and
  `type hello.txt` reads it back, and it is still there after a restart from the
  saved image.
- `msdos-2.11.imd` boots and shows its directory (after the display fix, stage 6).
- **The F12 menu** (`machine/src/menu.c`, from the c65-emulator's) : the files
  and directories on the storage, Up / Down / PgUp / PgDn, Return puts the disk
  in the drive (or "(no disk)" ejects it), TAB the other drive, R resets the
  Mindset, F12 / ESC / Backspace closes it. The emulation stops while it is open.
  ALT-F12 is still the Mindset's RESET (so ALT-F12 is ALT-RESET).
- **The board boots MS-DOS from its SD card** (`mindset/disk0.imd`, put there with
  `control.py`) : seen by the user, a directory listing. A disk's sectors are in
  PSRAM : as separate small `malloc()`s they took all the internal RAM, and the
  display's and the SD card's DMA failed.
- **`scripts/control.py`** and `library/control` (from the c65-emulator's) : over
  the board's USB-C port, or the runtime's TCP port 6565 (`-control`). Files on
  the storage (`ls`, `get`, `put`, `rm`, `mv`, `mkdir`), disks (`mount`,
  `umount`, `disks`), `type` (with `-type`'s escapes), `shot`, `regs`, `peek`,
  `poke`, `reset`, `pause`, `resume`. The board's log is off while it talks.

### Stage 8 in detail

- `source/library/machine/src/trap.c` : the trap (`hardware.md`, The IBM trap). A
  trapped access is two words in a buffer, moved at once by DMA channel 1, then INT0
  and NMI ; the BIOS does the rest. `machine.c` joins the trap's and the FDC's
  DRQ1 and INT0 (`MCHSetDRQ1`, `MCHSetINT0`).
- NMI is a deduction from the BIOS, and differs from MAME (`mame-differences.md`).
- **The checks** : the diagnostics' I/O trap test completes with no errors (some
  16,000 INs and OUTs ; also that port 9000 isn't trapped). ANSI.SYS scrolls the
  screen through 3D8 and 3DA. From DEBUG, `o 3d8 a` gives 320 x 200
  graphics and `o 3d9 14` a red background ; from GW-BASIC `INP(&H3DA)` gives
  9, 0, 9, 0 and `INP(&H201)` 240, all as the BIOS's routines say.
- Running from `msdos-2.00.imd` (start DOS, change the disk, then the program's
  name) : Norton's NU, GW-BASIC (`basica`), 4-Point Graphics (`4point`), Designer.
- **The sound 8042's stub now says it is ready** (82A2 reads 00). It read FF, "busy",
  so the BIOS waited 0.8 seconds for each sound command : GW-BASIC took 90 seconds
  longer to start. On the board BASIC now starts in under 12 seconds, and
  `INP(&H3DA)` works there too.
- Vyper runs, unpatched : its title, then after a key the game's view and cockpit
  (silent ; not played yet).
- **Disk speed** : DOS's prompt comes 9.4 seconds after ALT-RESET ; with the 8272's own
  delays (seeks, head load) taken out, 8.2. The rest is the BIOS's and DOS's own code
  and waits, so only running the whole machine faster would help : easy on the PC
  (about 35 times), but the board is 73% busy, so at most 1.4 times there.
  **Now done** (stage 19) : while a disk is used (a command to the 8272, or the hard
  disk's trap, in the last half second of the Mindset's time : `MCHDiskUsed()` /
  `MCHDiskBusy()`) `main.c` runs flat out. The Mindset runs just the same, only sooner
  (the sound's queue drops what it can't take). Booting DOS 2.11 from a floppy, 20
  seconds of the Mindset's time take 13.7 on the PC ; on the board loading runs at 2.3
  times real time (5 seconds in 2.2), more than the guess, as little is drawn then.

### Stage 9 in detail

- `source/library/machine/src/csp.c` : the synthesiser, one `CSP` each for the main board
  and the stereo module. `audio.c` : their ports, and the sound made up to the moment
  before each write, averaged to 48kHz and queued for the sound output.
- **Compared with the real ROM**, run on the MCS-48 core outside the repo : 1.8 million
  loops of modes 1 to 3 with random registers, every variable and every loop's length the
  same, the output within 1 in 32640. Mode 4 was not compared, and no program that uses
  it has been tried.
- **The checks** : GW-BASIC's BEEP, SOUND and PLAY have the right pitches in a recording
  (SOUND 440 measures 435Hz : the ROM's loop is 81 cycles, not 80), and the user heard
  SOUND and PLAY on the board. Vyper, played on the board,
  sounds right to the user. The BIOS finds the stereo module, and a different note on each CSP comes out on each side.
- The demonstration disk (`pop-demo.imd`) sent nothing to the sound processor in 200
  seconds, left alone.
- Not compared by ear with MAME.
- The queue doesn't run dry on the PC's sound device, nor on the board while the board
  keeps up (78% busy at the BIOS's screen).
- **Vyper's busy scenes are too slow on the board** : 5 seconds took 6.2 to 7.3, so the
  sound has gaps. With no sound made they take 6.2 to 7.2, so the sound costs 2-3% and
  isn't the cause. (5.4 to 6.3 now that transfers take time.) Left for stage 12.
- A video of Vyper, https://www.youtube.com/watch?v=0Lw61udxsXU, is of MAME 0.213 (its
  description says), so it shows how it looks and sounds there, not the real speed. One of
  a real machine, https://www.facebook.com/groups/retrocomputers/posts/2720565231306674/,
  showed that Vyper ran too fast here, and that an RGB monitor's colours are different.
- **Both then put right** : GCP transfers take time (`gcp.c`, and WAIT in the 80186 core),
  so Vyper's opening is at about the real speed ; and with Monitor chosen on the SYS CONFIG
  screen (SPACE), the colours are the monitor's (`video.c`). 4-Point, Lumena, the POP demo
  and the diagnostics still start ; Designer was not tried again.
- `-wav <file>` records the sound, with `-headless` too.

### Stage 10 in detail

- `source/library/machine/src/controllers.c` : what is in the keyboard's two connectors, put
  on the 8749's bus as its ROM reads it. The mouse is in the right one and the first gamepad
  (or the numeric keypad : 0 and . are the buttons) in the left ; `mouse = left` in
  `mindset.cfg` changes them over. A second gamepad takes the mouse's place.
- `mousespeed` in `mindset.cfg` is a percentage, 50 to start with : chosen by arithmetic, not
  yet by feel.
- On the PC, clicking in the window takes the mouse, and the middle button lets it go.
- `control.py mouse <dx> <dy> [l][r]` moves it, so it can be tested with no window.
- **The checks** (PC, with `control.py`) : the BIOS's call gives exactly the movements and
  buttons sent, with the mouse in either connector in Lumena. Lumena draws. Designer's menus
  and colours can be picked, the right button goes to its paint screen, and it draws
  freehand.
- On the board, the user tried a USB mouse in Designer : it works. The keypad as the joystick
  reads right in the BIOS's call (PC, the keys set down by a debugger).
- **Not tried** : a real gamepad, or two ; a game played with the joystick ; taking the mouse
  in the PC's window (the tests had no window).
- With `-fast`, a button held by `control.py` is held for many seconds of the Mindset's time :
  test clicks at real speed.

### Stage 11 in detail

- `source/library/machine/src/settings.c` : what the supervisory 8042 remembers while the
  machine is off. Its RAM is filled in after its program starts (`_SUPRestore`), and looked
  at once a frame for changes, which are saved a second later.
- `mindset.cfg` : in the storage directory on the PC, in `mindset/` on the board. Text, with
  comments; made if it isn't there. Also the board's time zone (the UK's to start with) and
  NTP server (nothing for none). `-noconfig` ignores it.
- The time : `source/library/clock` (the board : Ethernet, DHCP and SNTP, in a task of its
  own) and `source/runtime/source/clock` (the PC's clock). `control.py time` shows it, and
  `control.py time set` sets it from the PC. The Mindset is given it at each reset, and when
  it first becomes known, but not at the hourly corrections (they would undo a time set in DOS).
- **The checks** : DATE and TIME are right in MS-DOS 2.00 and 2.11 on the PC, and in 2.00 on
  the board, which had the time from `pool.ntp.org` about 5 seconds after it started. The
  settings changed on the SYS CONFIG screen last over a restart (PC). SHIFT at the start
  ignores the file and leaves it alone (PC, with the key set down by a debugger).
- **Not tried** : SHIFT held on the board's keyboard; the board with no cable, or one put in
  later; summer time.
- **An 80186 mistake found** : a divide error returned to the DIV; it returns to the next
  instruction (`hardware.md`, The 80186). MS-DOS 2.11 stopped with a black screen for any
  date from 2005 on. BOUND and undefined opcodes were the same, and are put right too.
- DOS can't have a date after 2027 : it will then say 1-01-1980, with the right time.
- `\c` in `-type` is now ALT-SYS CONFIG, which opens the screen.

## Disassemblies

`documents/disassembly` has straight disassemblies of the four ROMs (the BIOS, and
the supervisory, keyboard and sound processors'), made by the emulator's own
disassemblers : `build/mindset -headless -listing documents/disassembly`. Tables and
text in the ROMs show as instructions too. They are the starting point for the
commented disassemblies the later stages need (the 8042 protocol, the GCP calls,
the trap handler, the sound processor's interface).

## Next

**Stage 17**, VisiOn, which has its own plan, `plangui.md` (its work in `vision/`).
Under way : VisiOn (ToastyTech's installed copy, in `software/vision`) starts
from the hard disk in 256K, draws through the IBM mode as it is, and has the Mindset's mouse
through `vision/drivers/mouse.s` (an INT 33H driver) ; Word starts and takes text. With
`--hires` it uses the Mindset's 640 x 400 mode (`vision/tools/hires.py`), on the PC and the
board, but Calc has problems there, so it is an option only. Calc and Graph work at 640 x
200. Set up by `vision/tools/install.py` ; `plangui.md` has what is done and what is next
(the applications, step 5).

**Stage 18**, GEM Desktop, is planned (`plan.md`) : not started. GEM 1.1 or 1.2 from
floppies, its CGA driver through the IBM trap ; to find first, how it reads the mouse (an
INT 33H driver would let VisiOn's `MOUSE.COM` do). Code may be copied from FreeGEM : it is
GPL and the repository MIT, so the GEM work goes in a directory of its own, with its
licence file.

**Stage 19**, the extras (stage 18 until GEM was put before it), alongside. Done : flat out while a disk is used (`94099ea`).
Tried and taken back, at the user's word : the board's HDMI at 640 x 480 (24MHz, 762 x 525,
59.99Hz : it built and the bridge took it, but it is not wanted). Not to do : making the IBM
trap an IBM keyboard (INT 9, port 60H), which booters such as MS Flight Simulator need :
2.1 (its own copy protected `.imd`, 1024 byte sectors 65H-69H) and 2.14 (`software/fs20.imd`,
untracked, made from a cracked 1.44M `.img` : 40 cylinders, 10 sectors of 512) both boot and
draw their panel, then wait for a key from their own INT 9 handler, which never comes.

Under way : **the RS-232 module**. Nothing written yet ; what is known, so far :

- The module is an INS8250 UART (the ISV Toolkit Guide, App. Note RS232-001 ; MAME agrees),
  its registers on the bay's even bytes : register n at bay + 2n, mirrored through the
  bay's 64 bytes. Its ID byte is 73H (5FH is the 300 baud modem, 3FH another serial
  module), bit 7 the UART's interrupt.
- The BIOS (F800:0236) finds the serial modules (73H or 5FH) in the six bays and keeps
  their bases at 0040:0000 (as the PC's COM ports), and the printers (70H) at 0040:0008 ;
  the IDs of all six bays at BBE8:3F65. Then INT3 is made level triggered (FF3E = 12H).
- The serial routines are F800:1847-1AE5 (each finds the base by 1ACC). F800:19FE is the
  interrupt service, for up to 3 : it reads the IIR (base + 4) ; 04 is a byte received
  (LSR base + 0AH, then RBR base + 0, into the buffer set by the guide's "Set Input
  Buffer"), else the next byte of the output buffer goes to THR. It is called from the
  INT0 handler (F800:0E64 : the FDC and IBM trap's interrupt) when BBE8:3F6F bit 0 is set
  (by 196D, when interrupts are enabled). So the module's interrupt is very likely on INT0,
  shared with the FDC and the trap : still to confirm.
- The IBM trap sends 03F8-03FF and 02F8-02FF to COM1 / COM2's module (bit 3 of the MCR
  inverted, as the guide says).
- Still to find : the UART's clock (from the divisors the BIOS's INT 14H writes : MAME
  guesses 1.5MHz, the PC's is 1.8432MHz). The host side exists : `COMUartSetup / Write /
  Read` (the board's UEXT UART ; `-uart`, TCP 6511, on the PC).
- To check it : GW-BASIC's OPEN "COM1:", and INT 14H, against a TCP terminal.

Then the parallel printer module (ID 70H), to a file.

The supervisory 8042 starts with valid settings, Monitor chosen unless `mindset.cfg` says
otherwise, so the BIOS no longer stops at the SYS CONFIG screen : it shows its MINDSET logo, or boots the
disk by itself in about 10 seconds.

## Building and running

```
make emulators                  # the PC build : build/mindset
make build                      # the board build (PlatformIO)
cd source/apps/mindset
make upload                     # write it to the board (USB-C, /dev/ttyACM0)
make serial                     # the board's log (picocom)
```

- PC options : `build/mindset --help`. `-headless` (no window), `-fast` (flat
  out), `-debug` (start in the debugger), `-trace <n>` (MAME's trace layout,
  then stop), `-replay <file>` (MAME's I/O values), `-listing <dir>` (the ROM
  disassemblies, then stop), `-type <text>` / `-typedelay <s>` (type keys; `\n` RETURN, `\c` SYS CONFIG, `\r` ALT-RESET, `\p` wait a second),
  `-storage <dir>` with `-disk0 <file>` / `-disk1 <file>` (disk images),
  `-seconds <n>` (stop after n emulated seconds), `-screenshot <file>` (then
  write the picture as a PPM).
- The PC window : the frame buffer is 640 x 400 (the Mindset's picture), scaled
  up by SDL to the largest whole multiple that fits 85% of the screen. The board's
  frame buffer is 1280 x 720 (HDMI).
- Run it headless where possible. The log is stdout and is buffered : when killed
  by `timeout`, send it to a file with `stdbuf -oL`.
- Reading the board's log from a script : open `/dev/ttyACM0` with pyserial and
  pulse RTS to reset it, then read (the start-up lines are gone before a
  terminal can be opened after `make upload`).

## Comparing with MAME

MAME (installed, ROMs in `/usr/local/share/games/mame/roms/mindset`) is run as a
program only, never its code. `source/scripts/tracecompare.py` explains it; in
short :

```
# script.txt (the trace line is one line) :
trace mame.txt,maincpu,noloop,{tracelog "AX=%04X CX=%04X DX=%04X BX=%04X SP=%04X BP=%04X SI=%04X DI=%04X ES=%04X SS=%04X DS=%04X ",ax,cx,dx,bx,sp,bp,si,di,es,ss,ds}
go

QT_QPA_PLATFORM=offscreen mame mindset -debug -debugger qt -debugscript script.txt \
    -video soft -window -sound none -nothrottle -seconds_to_run 1 -skip_gameinfo
python3 source/scripts/tracecompare.py replay mame.txt replay.txt
build/mindset -headless -trace 700000 -replay replay.txt > ours.txt
python3 source/scripts/tracecompare.py compare mame.txt ours.txt
```

- Only the Qt debugger runs scripts headless (`-debugger none` ignores them; imgui
  needs BGFX).
- MAME has no usable name for the flags in a tracelog (`flags` and `FLAGS` make the
  whole tracelog fail silently; `f` is read as the number F).
- The script allows for two quirks of MAME's trace : REP steps traced two at a
  time, and a segment prefix traced as an instruction of its own.

## Ways of working (the user's)

- **No code copied** from anywhere but `/aux/claude` (chiefly the c65-emulator).
  MAME and the manuals are references for behaviour only. The one exception : FreeGEM
  (GPL), for stage 18, with its licence kept beside what is copied.
- **Comment all code heavily** : the banner on every file, a comment on every
  function, every structure field, every line whose purpose is not plain.
- **No demos and no test programs**, to begin with. Check with the Mindset's own
  software, and MAME.
- Commit and push to https://codeberg.org/paulscottrobson/mindset when a stage
  is done. Licence MIT.
- The c65-emulator's conventions, layout and Makefiles.

## Decisions since the plan

All in `plan.md`'s Decisions; in short : sound is emulated by function (a
synthesiser, not the sound 8042's ROM); the supervisory and keyboard processors
are done by function since stage 16 (`-realroms` runs their ROMs); the full machine
(256K, two floppies, stereo module); IMD disks read directly; the IBM
trap kept as stage 8.

## Stage 12 in detail

Vyper's busy scenes ran at 78-92% of full speed on the board. Now 300 frames take
4.99-5.00s (5.00 is right), at up to 89% of core 0.

- **The second core draws the display.** `COMStartWorker()` / `COMWakeWorker()` /
  `COMFinishWorker()` (`library/common`) run one function on core 1, below the USB
  and sound tasks there. The PC has no worker and does the work in line.
  `video.c` compares each line on core 0, and puts a changed one (its bytes and
  the palette as they are then) in a queue of 128. `DSPGetFrameBuffer()` waits for
  the worker, so the menu, the debugger and `shot` are safe.
- The worker draws about 120 lines a frame. When more than that change the queue
  fills, and the rest of the picture waits for the next frame, which starts from
  there. So a whole new picture can take two frames to show, but the Mindset
  doesn't slow down.
- **Video RAM and the BIOS are in internal RAM** (`COMFastMemory()`); the 256K of
  RAM is too big, and stays in the PSRAM. About 45K of internal RAM is left.
- **Fewer stops for the timers.** The BIOS has timer 2 end about 1000 times a
  frame to drive timer 0, and the 80186 was stopped at each. Now
  `P186CyclesToEvent()` works out when timer 0 itself will end. Writing a timer
  or DMA control register ends the slice, so that it is worked out again.
- **Two timing faults put right** on the way : the time to the next event was
  reckoned from the last sync, not from now, so an event could be late; and a REP
  instruction was charged its set up time again each time a slice ended in it. The
  pictures and sound of five disks are now the same, to the sample, whichever way
  the timers are stopped for (so stopping less often changes nothing).

Time in each part, in us a frame (16,667 is real time), in Vyper's busy scenes :

| | Before | After |
| --- | --- | --- |
| 80186 | 6322-6860 | 6741-6943 |
| The two MCS-48s | 2887-2927 | 2972-3003 |
| Display, core 0 | 4445-7309 | 370-382 |
| Display, core 1 | - | 3376-5786 |
| GCP | 733-1038 | 881-992 |
| Sound | 420-454 | 426-434 |

The loop around them, and the timing itself, are the rest. If more is ever needed,
the two MCS-48s are next (stage 16).

Other loads on the board : DOS 62-75%, Lumena 69-77%, all at full speed. Lumena
and Vyper were also checked by the user.

## Stage 13 in detail

- `scripts/dosdisk.py` : reads and writes the files on DOS 2 disk images (`.imd` or
  plain; 160K to 360K), and makes new ones. On its own, or used by `control.py`.
  All the DOS disks in `software/` read, and are written back byte for byte the
  same when nothing is changed.
- `control.py` gained `new`, `dir`, `dget`, `dput`, `drm` and `run`. An image in a
  drive is put in again first, so that what DOS has written is in the file.
- `run` makes a new disk each time (`run.imd`; `mindset/run.imd` on the board) and
  puts it in drive 1. It is small, as an `.imd` holds an empty sector in 2 bytes.
  Tried with DOS 2.11 and 2.00 on the PC and 2.00 on the board : running a second
  program of the same name runs the new one, so DOS sees that the disk changed.
- `README.md`, `install.md`, `gettingstarted.md` and `limits.md` are written.

## Stage 14 in detail

- `source/library/machine/src/cartridge.c` : the two slots, a file each (`.rom`,
  `.ram`), mapped into `machine.c`'s pages by `MCHMapSlot()`. RAM is compared with
  its file once a second, so the 80186's writes cost nothing.
- The BIOS's cartridge code is read and written up in `hardware.md`, Cartridges. It
  starts a ROM cartridge only with flag bit 4 set, and checks that its words add up to 0.
- The menu's TAB goes through drives A and B and cartridges 1 and 2 ; `-cart1`, `-cart2` ;
  `control.py cart`, `uncart`, `carts` ; on the board `mindset/cart1.rom` (or `.ram`)
  and `cart2`.
- `scripts/makecart.py` makes a ROM cartridge from a program.
- Checked, with programs made for it (not kept) : the BIOS starts a ROM cartridge
  in either slot ; one with RAM counts its starts over restarts ; one with a bad sum is
  reported ; a RAM cartridge formatted, and a file written, by the BIOS's commands is
  read back by them after the emulator is restarted.
- `control.py shot` failed on the board when the SD card took over 10 seconds : the log came
  back on in the middle. The silence is now counted from the end of a command, and the
  picture is written in whole sectors.

## Stage 15 in detail

- `source/library/machine/src/harddisk.c`, whose top says how it works. `MCHReset()` copies the
  BIOS again and calls `HRDReset()`, which finds `/hd0` to `/hd3` and patches the copy (and
  makes it add up to 0, for its self test). `CPU86_UNDEFINED` offers the 80186's undefined
  opcodes to `HRDTrap()`.
- What MS-DOS 2.11 wants of a hard disk is in `hardware.md`, Hard disks.
- Reading : the FAT and directories are made up in memory, and files' clusters are read from
  the files. Writing : clusters are held in memory, and a second after the last one
  `_HRDSave()` compares DOS's directories with the storage's. A changed file is written whole
  beside the directory (`hd0-<n>.new`) and then put in place, so a failure loses nothing.
- `FSReadDirectory()` now gives a file's date and time.
- `control.py dall` and `dosdisk.py all` copy a DOS disk into a directory ; `control.py disks`
  and the menu show the hard disks.
- Checked on the PC : random sequences of copying, joining, adding to, renaming and deleting
  files and directories, by DOS, against a model, with the saves in the middle and a restart
  after (CHKDSK finding nothing wrong) ; storage that can't be written ; FORMAT, refused ;
  GW-BASIC run from D, saving to C.
- Checked on the board : DOS 2.11 started from `hd0` with no disk in A, copied, joined, renamed
  and deleted files, and what it wrote read back right. DOS takes 67% there, as before.
- DIR takes about 10 seconds for 76 files, on C as on a floppy : DOS's text goes to a copy of an
  IBM PC's screen at B8000, and the BIOS compares its 2,000 characters with the last ones every
  frame and draws each one changed with the GCP (F800:55E0), which a scroll makes nearly all.

## Stage 16 in detail

- `library/machine/src/supervisor_function.c` does what the supervisory 8042 and the
  keyboard 8749 do, written from their ROMs : the commands, the status and INT3, the
  clock, the alarm and the power ; the 8749's ticks, keys, ghosts, locks, repeat, ring
  and mice. The protocol is in `hardware.md` (What passes between them).
  `supervisor.c` runs it, or the two ROMs on the MCS-48 core with `-realroms`
  (`SUPUseROMs`, before `MCHInitialise`).
- **Its timing is the 8749's.** Each path through the 8749's program always takes the
  same cycles, and these are counted (`C_xxx`), so ticks and bytes come when its would.
  A tick every 806.683 cycles on average (806 or 807). Checked in lock step with the
  ROM for 30,000 ticks at a time, keys, locks and the connectors changing at random :
  the same cycles every tick, and the same ring, keys, repeat, locks and mice.
- Found on the way, and copied, as the 8749 does them : the key count runs on from row
  to row (so a row with keys pressed and released gives wrong codes) ; past its table
  it reads the program's own bytes as codes. The key matrix had CAPS LOCK and SCROLL
  LOCK in rows 5 and 9 (MAME) : the 8749 reads them in rows 6 and 10.
- **Compared as a whole** (both versions, the same keys, mice and buttons, applied as
  each reads the mice, and the 80186's side read as the BIOS does, with the clock read
  now and then) : at ordinary rates the 80186 sees the same bytes, within about 30
  lines (2ms). The one difference : the real 8042 loses a byte that starts while it is
  answering the 13 RAM and 3 port commands of a clock read (it looks for a start bit
  only between commands) ; the replacement doesn't. Not copied, as it loses keys.
- DOS, SYS CONFIG and Lumena (the mouse) give the same screens with either.
- **Speed.** On the PC 22% less time over all (two minutes of the Mindset's time in
  1.68s, against 2.16s). On the board Vyper's busy scenes take 48-70% of core 0,
  against 65-88% with the ROMs ; 300 frames in 4.99-5.00s either way.
- **The board had become slow at stage 15** (Vyper : 300 frames in 9-12s), the PC not
  at all. The first use of the SD card takes 30K of the internal RAM, and since stage 15
  that is in `MCHReset` (the hard disks), before the display's first reset allocated
  its queue : so the queue, used on every line by both cores, went into the slow low
  power RAM (0x501xxxxx), which `heap_caps` counts as internal. Now :
  - the display's memory is allocated in `MCHInitialise` (`VIDInitialise`), first ;
  - the floppy drives' tables, 132K, were a static, in internal RAM : they are now in
    PSRAM (`disk.c`, `_DSKDrives`), read only as a sector is. Without that the SD card's
    DMA had no room (`gdma_new_link_list ... no mem`) ;
  - `COMFastMemory` says so on the console when it has to use the PSRAM.

## Things to know

- ESP-IDF refuses an include directory that does not exist : the debugger's
  (`cpu80186/debugger`) is only added once it exists (`library/CMakeLists.txt`).
- The library's parts are listed twice : `LIBRARY_PARTS` in
  `source/library/CMakeLists.txt` (the board) and the `foreach` and
  `SHARED_LIB` lists in `source/runtime/CMakeLists.txt` (the PC). A new part goes
  in both.
- `library/control` answers `scripts/control.py` (stage 7) : the runtime's
  `-control` opens its TCP port for it.
- The board now runs this emulator, not the C65 one.
- `downloads/` (manuals as PDF and text, original ROM dumps, MAME's driver) is
  not committed. The disk images are in `software/` (committed), lower case
  `.imd`.
- Not yet downloaded : the schematics on bitsavers (`pdf/mindset/schematic_set`).

## Open questions

The hardware unknowns are listed at the end of `hardware.md` (display timing,
the GCP's missing parts, the supervisory
8042's P1 and power control, the IBM trap's buffer, which stereo side is which).
Most are to be answered from the BIOS and ROM disassemblies.
