# VisiOn on the Mindset : the plan for stage 17

This is stage 17 of `plan.md`, planned here as it is a project in its own right : a program
for the Mindset, not part of the emulator. When a step is complete "(done)" goes after its
title, as in `plan.md`, and `status.md` says where it has got to.

## Goal

Port VisiCorp's VisiOn (the first graphical desktop for the PC, 1983) and its applications
to the Mindset, so that it starts, its windows and menus work with the Mindset's own mouse,
and its word processor, spreadsheet and graph applications run :

- from the hard disk (the virtual hard drive, stage 15) ;
- from floppy disks, with no hard disk at all, so that it can be tried on a Mindset with
  only its two drives ;
- and, if it can be made to fit, from a cartridge (stage 14), with the documents on a disk
  or a RAM cartridge.

The applications are redesigned so that they start from any of these.

## Sources

- The SDK : https://git.sr.ht/~nkali/vision-sdk : its notes on how VisiOn works
  (`note/index.md`, and the `braindump`), and its tools.
- The sample application it links to : https://git.sr.ht/~nkali/vision-homebrew-test-app.
- The Mindset's BIOS and the developer's guide (`documents`), for the display, the GCP and
  the mouse (INT EEH, AH=1FH).

## Rules

The rules of `plan.md` hold, with these for this stage :

- **Decided** : the SDK's MIT licensed code may be used, its licence kept beside it (an
  exception to the rule that no code is copied except from /aux/claude). Nothing else is
  copied.
- **VisiOn is software** : it might run on a real Mindset, so it uses only what one has (its
  BIOS, its display, its mouse, its drives), with no traps to the emulator in VisiOn or its
  drivers. Disks are reached through DOS, so they can be whatever the machine has.
- **Comment heavily**, as for the emulator.
- **Copyright** : VisiOn itself is still somebody's copyright (the SDK's licence says so ;
  the SDK's own files are MIT). Its disks, and any patched copies, don't go in the
  repository without a decision on that. What goes in is what is written here : the tools,
  the drivers, the patches as programs that apply them, and the documents.

## Layout

Everything is in `source/vision/`, off the repository's root :

```
vision/
  README.md               what is here, how to build it, how to install VisiOn with it
  LICENSE-vision-sdk      the SDK's MIT licence, for any of its code used here
  tools/                  building and installing : the patcher, the disk and cartridge makers
  drivers/                the Mindset's mouse and display drivers for VisiOn
  apps/                   the redesigned applications' changes
  cartridge/              the cartridge version
```

`documents/vision.md` documents VisiOn's API : the calls an application makes, the files it
is made of, and how it is installed, from the SDK's notes and what is found here.

## What is known, and what is to find out

From the SDK's notes (`note/index.md`, the `braindump`) and `hardware.md` :

- **What VisiOn is** : `VISION.EXE` (VisiHost, the kernel, for MS-DOS 2.0) and the files
  in `VISI_ON` (`SEG00000.VOS` holds the installed programs, `RESERVED.VOS`, `PROGRAMS.VOS`,
  `SEGMENTS.VOS`). Programs are position independent code segments, called across by
  INT C1H / C2H through "magic pointers", with system calls by INT C0H (arguments on the
  stack). It swaps code segments in and out as it runs.
- **The disks** are XOR encrypted, and copy protected by sectors out of bounds. The SDK's
  tools decrypt them, and the test application's `copyprotection.asm` replaces the check
  (`00001001.VOS`), so programs install from ordinary disks. An unprotected, installed copy
  with an AT patch exists (ToastyTech), which runs in 86Box and PCem.
- **The display** : it draws into a CGA's 640 x 200 memory at B8000, interlaced, itself.
  The Mindset's IBM mode shows that layout, and the IBM trap catches the CGA's ports
  (3D4-3DA). So this may work as it is ; if it is too slow, a driver that draws with the
  GCP is a later improvement.
- **The mouse** : a Mouse Systems mouse on COM1, by interrupts (IRQ4, INT 0CH), its driver
  in `VISION.EXE` (at 1A68:0000 as loaded ; the buttons at 1F21B). The Mindset has no COM1
  without a serial module, and no IRQ4 at all, so the driver is replaced : one that asks
  the BIOS (INT EEH, AH=1FH) and puts the movement and buttons where VisiOn's would. The
  SDK's patch for Bochs shows the mouse checks at start up that must be passed.
- **Memory** : VisiOn is thought to want 512K (to be checked) ; the Mindset has 256K. Its
  swapping may let it run in less : this is the first thing to find out, as it decides
  whether the rest can be done.
- **The keyboard, the timer and the disk** : through DOS and the BIOS, or the IBM ports
  (60, 40-43), which the IBM trap catches. Which it uses is to be found.
- It fails on an IBM PC AT and in most emulators : expect it to depend on the XT's
  hardware and timing (the AT patch shows where).
- **How big it is** : the installed files are about 1MB (`SEG00000.VOS` 777,728,
  `RESERVED.VOS` 200,000). That rules out a 256K cartridge for all of it, and two 360K
  floppies hold it only if the applications are split across them.

## Steps

### 1. Reading it

Get VisiOn's disks, and with the SDK's tools take them apart : the files, their formats,
what is encrypted and how it is installed. Write `documents/vision.md` from that and the
SDK's notes. Add up its files' sizes, for the floppy and cartridge versions.

- Done when: the files are listed and understood well enough to say what each is for, and
  how big the parts that must be in memory at once are.

### 2. Installing it on the hard disk

First of all, whether it starts in 256K at all (see Memory). If not, either the emulator
gets more memory as an option (no longer a real Mindset), or VisiOn's memory is cut down,
or the stage stops here : that is to be decided then.

Install it on the virtual hard drive as it would be on an XT, by its own installer if
that runs, or by the tools if it doesn't. Run it on the emulator's IBM trap to see how far
it gets, and log what it does to the hardware : the display, the serial port, the timer,
the disk.

- Done when: what it needs of the hardware is known, and written in `documents/vision.md`.
- **So far** : it starts in 256K, from the hard disk, with DOS 2.11 (ToastyTech's installed,
  unprotected copy, put there by `source/vision/tools/install.py`). The IBM ports it uses that the
  BIOS doesn't : the 8253's count (43 then 40, a few times as it starts, given 0) and the
  interrupt controller's mask (21, to let IRQ3 and 4 in for a serial mouse).

### 3. The display

Make it draw on the Mindset : either as a CGA's 640 x 200 through the IBM trap (the quick
way, emulator only) or, for a real Mindset, with a driver that draws in the Mindset's own
640 x 200 mode, by the GCP where that is faster.

- Done when: its screen appears, the same as on an XT, through the driver.
- **So far** : it works as it is. VisiOn draws into the CGA's memory itself, interlaced, and
  the Mindset's IBM mode shows that (on a real one too : it is the Mindset's own hardware and
  BIOS). VisiOn being made to be portable, its drawing almost certainly goes through one low
  level layer in `VISION.EXE` (the ROPs, and the code it makes for each font) : the next
  thing is to find that, and see whether drawing in the Mindset's own way (the GCP, its own
  640 x 200 mode) is worth putting in its place, for speed.
- **640 x 400 done** (`install.py --hires`, `source/vision/tools/hires.py`). All the drawing is in
  `VISION.EXE` : one general bit blitter, for which every bitmap is two banks (even rows, odd
  rows), so the Mindset's 400 lines one after another are a "CGA" with 160 bytes a row pair
  and a bank of 80. The screen descriptor, the blitter's row bytes (doubled for the screen,
  in padding at 8D92), and the few places that know the CGA by heart (saving under menus,
  the pointer, the mouse limits, the mode set) are changed ; and in the OS
  (`SEG00000.VOS`, encrypted by a simple XOR, keys from `VISION.EXE`'s header) the
  Services application's screen and the command bar's place. Runs on the PC and the board :
  Word starts, takes text, and FULL fills the screen. VisiOn's fonts and pictures are for
  200 lines, so text is half the height and pictures are squashed.
- **640 x 400 is kept as an option, not the default** : problems found with Calc at 400
  lines, after FULL (38 rows rather than 16) : a prompt ("type in a value or formula") is
  drawn over the column headings at the top, so something in Calc or the OS still places it
  for 200 lines ; and once Calc stopped answering after a quit (its menus still lit up, keys
  and clicks did nothing), not yet repeated or explained. Until those are found, install
  without `--hires`.
- Still to look at : colour (two colours from the palette are easy ; more would need
  VisiOn's drawing changed, and its applications have no colours to ask for), and whether
  drawing through the GCP would be faster than the 80186.

### 4. The mouse (done)

Replace VisiOn's Mouse Systems driver with one that asks the Mindset's BIOS for the mouse
(INT EEH, AH=1FH), so that a real Mindset's mouse works. (A serial module, stage 19, with a
Mouse Systems mouse on it, would also do, but only on the emulator.)

- Done when: the pointer follows the mouse and the buttons choose from menus.
- **Done** another way, simpler, as VisiOn already has it : its mouse code (`VISION.EXE`,
  A03B) has a fourth kind of mouse, a DOS mouse driver by INT 33H, using only AX=0 (is there
  one) and AX=3 (the buttons and the position). `source/vision/drivers/mouse.s` is that driver for
  the Mindset (`MOUSE.COM`, a TSR), from INT EEH AH=1FH, either connector ; `install.py`
  sets the kind of mouse, a word at file offset 206H, to 3. Pointing, the highlights,
  clicking, and starting Word all work ; and VisiOn doesn't ask for the mouse to be
  calibrated then.

### 5. The applications from the hard disk

The word processor, the spreadsheet and the graph application, redesigned where they need
it (memory, the display) so that they start from the hard disk.

- Done when: each starts, works, saves and loads its documents.
- **So far, at 640 x 200** : Word starts and takes text. Calc starts, takes numbers and
  formulas (+A1+A2 gives 42 ; a formula starts with +, else it is a label), FULL works, a
  worksheet saves (file, then the worksheet, then a name : VisiOn writes new .VOS files),
  and quit goes back to Services. Graph starts ; Edit makes a series (series, done, then
  how many, the period, a name and a first year), add takes its values, and data, series,
  plot draws it as a bar chart with axes and a legend. Convert to Graph starts. Loading a
  saved document is still to check.

### 6. From floppies

A set of floppy disks that starts VisiOn with no hard disk, as far as two 360K drives allow,
the pieces it loads as it runs read from them.

- Done when: VisiOn and at least one application run from floppies alone.

### 7. The cartridge version (if it fits)

VisiOn, with the rest that fits, on a cartridge (two slots, 128K each, 256K in all), its
pieces read from the cartridge in place of a disk, the documents on a disk or a RAM
cartridge.

- Done when: it starts from the cartridge, or it is written down why it can't.

### 8. On the board

Check it all on the ESP32-P4 board, and its speed there.

- Done when: it runs on the board as on the PC, and `status.md` says how fast.

## Risks

- **The copy protection and encryption** may need more than the SDK's tools do.
- **Memory** : 256K may be too little for VisiOn and an application together.
- **Timing** : that it fails on an AT suggests it counts on an XT's speed or hardware ; the
  Mindset's 80186 is neither.
- **Size** : the floppy and cartridge versions may not fit, in which case they are left out
  and that is written down.
