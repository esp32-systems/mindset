# Getting started

There are two ways to run it, which behave the same :

- **The board** : the Olimex ESP32-P4-PC, with an HDMI monitor, a USB keyboard, and an SD card with the disks in its `mindset` directory. [install.md](install.md) is how to set it up.
- **The PC** : the same emulator in a window. `make emulators` builds it, as `build/mindset`.

## Starting

On the board, the Mindset starts when it is powered, with `mindset/disk0.imd` in drive A. On the PC :

```
build/mindset -storage software -disk0 msdos-2.00.imd -disk1 lumena.imd
```

`-storage` is the directory the disks are in (it stands for the SD card), and drives 0 and 1 are DOS's A and B. After its checks, which take some seconds, the Mindset starts DOS from drive A, and the prompt is `A>`.

Then, for example :

| To run | Disks | Type |
| --- | --- | --- |
| Lumena (painting) | DOS in A, `lumena.imd` in B | `b:` then `lumena` |
| Designer | start DOS, then put `designer-program.imd` in A | `designer` |
| GW-BASIC | DOS in A, `gw-basic.imd` in B | `b:` then `basic` |
| Vyper (a game) | `vyper.imd` in A, and reset | it starts by itself |

`software/README.md` says what all the disks are.

## The keyboard

The keys are where they are on a PC keyboard, except for these :

| The Mindset's | Here |
| --- | --- |
| F10 | Num Lock (F10 is the debugger's) |
| START | Right Alt |
| BREAK | Right Ctrl |
| PAUSE | Pause |
| SYS CONFIG | ALT and F11 |
| RESET | ALT and F12 |

ALT here is the left one. F12 alone is the disk and cartridge menu.

**SYS CONFIG** (ALT-F11) is the Mindset's own settings screen : the display (a monitor, or a television), the beeper, the order programs are looked for, the time, and the screen's position.

## The disk and cartridge menu

F12 opens it, and the Mindset stops while it is open. It shows one of four places : drive A, drive B, cartridge 1 or cartridge 2.

| Key | Does |
| --- | --- |
| Up, Down, Page Up, Page Down | Move |
| Return | Put that disk in the drive (or cartridge in the slot), or go into that directory. "(no disk)" and "(no cartridge)" take it out. |
| Tab | The next place |
| R | Reset the Mindset, with the disks left in |
| F12, Escape, Backspace | Close it |

What the Mindset writes to a disk goes to its file about 2 seconds after it stops writing, or at once when the disk is taken out : so wait a moment before turning the board off.

## Hard disks

A directory called `hd0` at the top of the SD card (or of the PC's `-storage` directory) is DOS's drive C. `hd1` is D, then `hd2` and `hd3`. What is in it is what DOS sees, so copy files in and out as you like, then reset the Mindset. It needs MS-DOS 2.11.

To make one that starts by itself, copy all of the DOS disk into it :

```
python3 scripts/dosdisk.py all software/msdos-2.11.imd /media/you/card/hd0
```

With no disk in drive A (take it out in the menu, and press R), the Mindset then starts from C. With one in, it starts from that as before, and C is there too.

What DOS writes is in the real files about a second after it stops. The menu's third line shows the hard disks there are.

## Cartridges

A cartridge is a file : `.rom` for ROM, `.ram` for battery backed RAM. The Mindset looks for a program in one only when it starts, so press R in the menu after putting a ROM cartridge in. SYS CONFIG sets whether the cartridges or the disk are tried first.

What is in a RAM cartridge is kept in its file, saved a second or two after it stops changing. To make a new one, 8K and empty, give `-cart1` or `control.py cart` the name of a `.ram` file that isn't there. A ROM cartridge that has RAM too keeps it in a `.ram` file with the same name.

On the board, `mindset/cart1.rom` (or `cart1.ram`) and `mindset/cart2.rom` (or `cart2.ram`) are put in when it starts, if they are on the SD card.

No real Mindset ROM cartridge is known to have been copied. `scripts/makecart.py` makes one from a program of your own : it must be plain 8086 code, up to 64K, that starts at offset 8 of whatever segment CS says it is in.

```
python3 scripts/makecart.py game.bin game.rom
build/mindset -storage . -cart1 game.rom
```

## The mouse and joysticks

A USB mouse is the Mindset's mouse. On the PC, click in the window to use it, and press the middle button to let it go. A USB gamepad is the joystick, and a second one takes the mouse's place. With no gamepad the numeric keypad is the joystick : 0 and . are its buttons.

## The settings file

`mindset.cfg` is written the first time the emulator runs : in the `-storage` directory on the PC, in `mindset` on the SD card. It is text, and can be edited.

| Name | |
| --- | --- |
| `display` | `monitor` or `tv` |
| `beeper` | `on` or `off` |
| `cart1`, `cart2` | Where programs are looked for : each cartridge's place in the order, the disk having the one left over |
| `position` | The screen's position (kept, but not shown : see [limits.md](limits.md)) |
| `mouse` | `right` or `left` : the connector it is in. The joystick has the other. |
| `mousespeed` | A percentage |
| `timezone` | The board's, as POSIX writes it. `GMT0BST,M3.5.0/1,M10.5.0` is the United Kingdom's. |
| `timeserver` | Where the board asks for the time. Nothing after the `=` for none. |

SYS CONFIG changes the first five. Holding SHIFT down as the Mindset starts ignores the file, in case its settings make the screen unreadable.

## The PC's options

| Option | |
| --- | --- |
| `-storage <dir>` | The directory for the disks and `mindset.cfg` |
| `-disk0 <file>`, `-disk1 <file>` | The disks in drives A and B |
| (a directory `hd0` in that) | Drive C (above) |
| `-cart1 <file>`, `-cart2 <file>` | The cartridges in slots 1 and 2 |
| `-fast` | Flat out, rather than at the Mindset's speed (it is anyway, on the PC and the board, while a disk is being used) |
| `-debug` | Start stopped, in the debugger |
| `-control` | Let `control.py` connect (TCP port 6565) |
| `-type <text>`, `-typedelay <s>` | Type that, after that many seconds (60 if not given) |
| `-headless` | No window |
| `-seconds <n>` | Stop after that much of the Mindset's time |
| `-screenshot <file>` | With `-seconds`, save the screen then (a PPM file) |
| `-wav <file>` | Record the sound |
| `-noconfig` | Take no notice of `mindset.cfg` |
| `-realroms` | Run the supervisory and keyboard processors' own ROMs, rather than code that does what they do (slower : for comparing them) |

`build/mindset --help` has the rest.

## The debugger

F10 stops the Mindset and shows the debugger, on the board or the PC.

| Key | Does |
| --- | --- |
| F1 | Reset |
| F2 | Show the code at CS:IP again |
| F5 | Run. F10 stops it again. |
| F7 | One instruction |
| F8 | One instruction, going over calls, interrupts, REP and LOOP |
| F9 | Put the breakpoint at the top line of the code (or take it away) |
| 0-9, A-F | Type in the code's address, SSSS:OOOO |
| SHIFT or CTRL with those | The memory view's address, 5 digits |
| Tab, held | Show the Mindset's screen |

## control.py

`scripts/control.py` controls the emulator from the PC, while the Mindset runs. It talks to the board at `/dev/ttyACM0` (`--port` for another), or with `-r` to the PC's emulator, if that was started with `-control`. The board's log stops while it is connected, so close `make serial` first.

```
python3 scripts/control.py ls mindset
python3 scripts/control.py -r type 'dir\n'
```

**The storage** (the SD card) : names are from its top directory.

| | |
| --- | --- |
| `ls [dir]` | List it |
| `get <file> [local]`, `put <local> [file]` | Copy a file from it, or to it |
| `rm <file>`, `mv <old> <new>`, `mkdir <dir>` | Delete, rename, make a directory |

**Disks** : a `<disk>` is an image on the storage, or `0` or `1` for the one in that drive.

| | |
| --- | --- |
| `disks` | What is in each drive, and the hard disks |
| `mount [drive] <image>`, `umount [drive]` | Put a disk in, take it out |
| `new <image>` | Make an empty 360K DOS disk |
| `dir <disk> [dir]` | List the files on it |
| `dget <disk> <file> [local]`, `dput <disk> <local> [file]` | Copy a file off it, or on to it |
| `dall <disk> [dir]` | Copy all of it into a directory of the storage (`hd0` if not given). Then `reset`. |
| `drm <disk> <file>` | Delete a file on it |

**Cartridges** : the slots are 1 and 2.

| | |
| --- | --- |
| `carts` | What is in each slot |
| `cart <slot> <file>`, `uncart <slot>` | Put a cartridge in, take it out. Then `reset`, to start it. |

Don't change a disk that a program is in the middle of writing to.

**The Mindset**

| | |
| --- | --- |
| `run <program> [files ...]` | Run a program from the PC (below) |
| `type <text>` | Type. `\n` is RETURN, `\c` SYS CONFIG, `\r` RESET, `\p` waits a second |
| `shot [local]` | The screen, as a PPM file |
| `mouse <dx> <dy> [l][r]` | Move the mouse, holding the left and right buttons if given |
| `regs` | The 80186's registers |
| `peek <address> [count]`, `poke <address> <byte> ...` | Read and change memory. Addresses are 20 bits, in hex. |
| `reset`, `pause`, `resume` | |
| `time [set]` | The emulator's clock. `set` sets it from the PC's. |

## Writing programs on the PC

Make a .COM or .EXE with any assembler or compiler for the 8086 (or a .BAT), with the Mindset at DOS's prompt, then :

```
python3 scripts/control.py run hello.com
python3 scripts/control.py run game.exe level1.dat level2.dat
```

It makes a new disk, `run.imd`, with the program and any other files named after it, puts it in drive B, and types `b:hello`. A disk that was in drive B is taken out. `run.imd` is made anew each time, so don't keep anything on it.

`scripts/dosdisk.py` works on disk images on the PC itself, without the emulator :

```
python3 scripts/dosdisk.py new work.imd
python3 scripts/dosdisk.py put work.imd hello.com
python3 scripts/dosdisk.py dir work.imd
```

`developers-guide.pdf` has the BIOS's calls (graphics, sound, the mouse), and [hardware.md](hardware.md) what is under them. A program can tell neither the board nor the PC from the other.
