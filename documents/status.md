# Status

Where the Mindset emulator is, so the work can be picked up. Read with `plan.md`
(the stages : each one finished is marked (done) after its title) and
`hardware.md` (what is known of the machine).

Last updated: 15th December 2026, after stage 2.

## Done

| Stage | What | Commit |
| --- | --- | --- |
| 0 | Skeleton from the c65-emulator : build, SDL runtime, hardware modules | `061c6a5` |
| 1 | The 80186 core and disassembler, running the BIOS | `fbcc6a1` |
| 2 | The MCS-48 core and disassembler; ROM listings; the speed with all three CPUs | `ef9a8ec`, and this |

### Stage 1 in detail

- `source/library/cpu80186` : the core (`include/cpu80186_execute.h`, included by
  one machine file after defining `CPU86_READ8`, `CPU86_WRITE8`, `CPU86_IN8`,
  `CPU86_OUT8`, `CPU86_INTA`), the state and interrupt lines
  (`src/cpu80186_state.c`), the disassembler (`src/cpu80186_disassemble.c`).
- `source/apps/mindset/main.c` is a **stand-in machine** for now : RAM 256K,
  video RAM, the BIOS (built in from `documents/roms/bios-1.7.rom` as
  `bios_rom.c`, made by the Makefile, not committed), I/O logged and reading FF,
  no interrupts. Stage 3 replaces it with `library/mindset`.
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

## Disassemblies

`documents/disassembly` has straight disassemblies of the four ROMs (the BIOS, and
the supervisory, keyboard and sound processors'), made by the emulator's own
disassemblers : `build/mindset -headless -listing documents/disassembly`. Tables and
text in the ROMs show as instructions too. They are the starting point for the
commented disassemblies the later stages need (the 8042 protocol, the GCP calls,
the trap handler, the sound processor's interface).

## Next

**Stage 3 : the machine proper**, which moves the stand-in out of `main.c` into
`library/mindset` (keeping the scanline loop of the three CPUs) and adds the
80186's interrupt controller, timers and DMA : the MAME comparison can then go
past the first interrupt.

## Building and running

```
make emulators                  # the PC build : build/mindset
make build                      # the board build (PlatformIO)
cd source/apps/mindset
make upload                     # write it to the board (USB-C, /dev/ttyACM0)
make serial                     # the board's log (picocom)
```

- PC options : `build/mindset --help`. `-headless` (no window), `-trace <n>`
  (MAME's trace layout), `-replay <file>` (MAME's I/O values), `-listing <dir>`
  (the ROM disassemblies).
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
  MAME and the manuals are references for behaviour only.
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
run their real ROMs, replacing them together is stage 13; the full machine
(256K, two floppies, stereo module); IMD disks converted by a script; the IBM
trap kept as stage 8.

## Things to know

- ESP-IDF refuses an include directory that does not exist : the debugger's
  (`cpu80186/debugger`) is only added once it exists (`library/CMakeLists.txt`).
- The library's parts are listed twice : `LIBRARY_PARTS` in
  `source/library/CMakeLists.txt` (the board) and the `foreach` and
  `SHARED_LIB` lists in `source/runtime/CMakeLists.txt` (the PC). A new part goes
  in both.
- The c65-emulator's `control` module (control.py) was left out; the runtime's
  `-control` still opens its TCP port, which nothing reads until stage 12.
- The board now runs this emulator, not the C65 one.
- `downloads/` (manuals as PDF and text, original ROM dumps, the IMD disks,
  MAME's driver) is not committed.
- Not yet downloaded : the schematics on bitsavers (`pdf/mindset/schematic_set`).

## Open questions

The hardware unknowns are listed at the end of `hardware.md` (display timing,
the GCP's missing parts, the sound processor's byte protocol, the supervisory
8042's P1 and power control, the IBM trap's buffer, which stereo side is which).
Most are to be answered from the BIOS and ROM disassemblies.
