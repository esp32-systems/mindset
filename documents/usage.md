# Using it

There are two ways to run it, which behave the same :

- **The board** : the Olimex ESP32-P4-PC, with an HDMI monitor, a USB keyboard, and an SD card with the disks in its `mindset` directory. [install.md](install.md) is how to set it up.
- **The PC** : the same emulator in a window. `make -C source/mindset emulator` builds it, as `build/mindset`. It needs CMake, gcc and SDL3.

Either needs the ROMs : [roms.md](roms.md).

## Starting

On the board, the Mindset starts when it is powered, with the disks that were in it last time. Print Screen is the menu, which puts them in. On the PC :

```
build/mindset -storage disks -disk0 msdos-2.00.imd -disk1 lumena.imd
```

`-storage` is the directory the disks are in (it stands for the SD card), and drives 0 and 1 are DOS's A and B. After its checks, which take some seconds, the Mindset starts DOS from drive A, and the prompt is `A>`.

Then, for example :

| To run | Disks | Type |
| --- | --- | --- |
| Lumena (painting) | DOS in A, `lumena.imd` in B | `b:` then `lumena` |
| Designer | start DOS, then put `designer-program.imd` in A | `designer` |
| GW-BASIC | DOS in A, `gw-basic.imd` in B | `b:` then `basic` |
| Vyper (a game) | `vyper.imd` in A, and reset | it starts by itself |

[development/software.md](development/software.md) says what all the disks are.

## The emulator's own keys

| Key | Does |
| --- | --- |
| Print Screen, or F12 | The menu |
| Scroll Lock | The debugger |
| Ctrl-F12 | Turbo : as fast as it will go, or not |
| Ctrl-Escape | Reset |

## The keyboard

The keys are where they are on a PC keyboard, except for these :

| The Mindset's | Here |
| --- | --- |
| PRINT SCREEN | The numeric keypad's * (Print Screen is the menu's) |
| SCROLL LOCK | Num Lock (Scroll Lock is the debugger's) |
| START | Right Alt |
| BREAK | Right Ctrl |
| PAUSE | Pause |
| SYS CONFIG | ALT and F11 |
| RESET | ALT and F12 |

ALT here is the left one. F12 alone is the menu.

**SYS CONFIG** (ALT-F11) is the Mindset's own settings screen : the display (a monitor, or a television), the beeper, the order programs are looked for, the time, and the screen's position.

## The menu

Print Screen opens it, and the Mindset stops while it is open. Up and Down move, Return does or changes what is chosen, Left and Right change it, and Escape closes it.

| | |
| --- | --- |
| Put a disk in A, and start it | Choose one, and reset |
| Drive A, Drive B | Choose the disk in it, or `(empty)` to take it out |
| Cartridge slot 1, 2 | The same, for a cartridge (`.rom` or `.ram`) |
| Speed | Times a real one's, or Turbo |
| Mouse's connector, and speed | The joystick has the other connector |

What is chosen is kept, and is there next time.

What the Mindset writes to a disk goes to its file about 2 seconds after it stops writing, or at once when the disk is taken out : so wait a moment before turning the board off.

## Hard disks

A directory called `hd0` at the top of the SD card (or of the PC's `-storage` directory) is DOS's drive C. `hd1` is D, then `hd2` and `hd3`. What is in it is what DOS sees, so copy files in and out as you like, then reset the Mindset. It needs MS-DOS 2.11.

To make one that starts by itself, copy all of the DOS disk into it :

```
python3 source/scripts/dosdisk.py all disks/msdos-2.11.imd /media/you/card/hd0
```

With no disk in drive A (take it out in the menu, and reset), the Mindset then starts from C. With one in, it starts from that as before, and C is there too.

What DOS writes is in the real files about a second after it stops. The menu shows the hard disks there are.

## Cartridges

A cartridge is a file : `.rom` for ROM, `.ram` for battery backed RAM. The Mindset looks for a program in one only when it starts, so choose Reset in the menu after putting a ROM cartridge in. SYS CONFIG sets whether the cartridges or the disk are tried first.

What is in a RAM cartridge is kept in its file, saved a second or two after it stops changing. To make a new one, 8K and empty, give `-cart1` or `control.py cart` the name of a `.ram` file that isn't there. A ROM cartridge that has RAM too keeps it in a `.ram` file with the same name.

No real Mindset ROM cartridge is known to have been copied. `source/scripts/makecart.py` makes one from a program of your own : it must be plain 8086 code, up to 64K, that starts at offset 8 of whatever segment CS says it is in.

```
python3 source/scripts/makecart.py game.bin game.rom
build/mindset -storage . -cart1 game.rom
```

## The mouse and joysticks

A USB mouse is the Mindset's mouse. On the PC, click in the window to use it, and press the middle button to let it go. A USB gamepad is the joystick, and a second one takes the mouse's place. With no gamepad the numeric keypad is the joystick : 0 and . are its buttons.

## The serial port

An RS-232 module is in the second bay : COM1 to MS-DOS (`ECHO hello>COM1`) and GW-BASIC (`OPEN "COM1:9600,N,8,1" AS #1`), or `INT 14H`, at up to 9600 baud.

- **On the board** it is the UEXT connector : pin 3 sends and pin 4 receives, at 3.3V, and nothing else is used. An RS-232 device needs a level converter, or it will damage the board.
- **On the PC** it is TCP port 6511, with `-uart`. `nc localhost 6511` shows what is sent, and sends what is typed.

## The settings file

The menu's settings, and SYS CONFIG's, are kept in `mindset.cfg`, which is written the first time the emulator runs : in the `-storage` directory on the PC, in `mindset` on the SD card. It is text, and can be edited.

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
| `speed` | Times a real one's, 1 to 16, or 0 for as fast as it will go |
| `drivea`, `driveb`, `slot1`, `slot2` | What is in the drives and the cartridge slots |

SYS CONFIG changes the first five. Holding SHIFT down as the Mindset starts ignores the file, in case its settings make the screen unreadable.

## The PC's options

| Option | |
| --- | --- |
| `-storage <dir>` | The directory for the disks and `mindset.cfg` |
| `-disk0 <file>`, `-disk1 <file>` | The disks in drives A and B (`-load` is the same as `-disk0`) |
| (a directory `hd0` in that) | Drive C (above) |
| `-cart1 <file>`, `-cart2 <file>` | The cartridges in slots 1 and 2 |
| `-speed <n>` | n times the speed, 1 to 16. 0, or `max`, is flat out (it is anyway while a disk is being used) |
| `-debug` | Start stopped, in the debugger |
| `-control [port]` | Let `control.py` connect (TCP port 6565, or another) |
| `-uart` | The RS-232 module on TCP port 6511 |
| `-type <text>`, `-typedelay <s>` | Type that, after that many seconds (60 if not given) |
| `-headless` | No window |
| `-frames <n>` | Stop after that many frames, 60 a second |
| `-screenshot <file>` | Save the display when it stops (a PPM file) |
| `-dump <file>` | Save the memory then (1M), and the registers |
| `-wav <file>` | Record the sound |
| `-noconfig` | Take no notice of `mindset.cfg` |
| `-realroms` | Run the supervisory and keyboard processors' own ROMs, rather than code that does what they do (slower : for comparing them) |

`build/mindset --help` has the rest.

## The debugger

Scroll Lock stops the Mindset and shows the debugger, on the board or the PC.

| Key | Does |
| --- | --- |
| F1 | Reset |
| F2 | Show the code at CS:IP again |
| F5, Escape, Scroll Lock | Run. Scroll Lock stops it again. |
| F7 | One instruction |
| F8 | One instruction, going over calls, interrupts, REP and LOOP |
| F9 | Put the breakpoint at the top line of the code (or take it away) |
| 0-9, A-F | Type in the code's address, SSSS:OOOO |
| SHIFT or CTRL with those | The memory view's address, 5 digits |
| Tab, held | Show the Mindset's screen |

## control.py

`source/scripts/control.py` controls the emulator from the PC, while the Mindset runs. It talks to the board at `/dev/ttyACM0` (`--port` for another), or with `-r` to the PC's emulator, if that was started with `-control`. The board's log stops while it is connected, so close `make serial` first.

```
python3 source/scripts/control.py ls mindset
python3 source/scripts/control.py -r type 'dir\n'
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
| `dosrun <program> [files ...]` | Run a program from the PC (below) |
| `run <frames>` | Run that many frames, then pause |
| `type <text>` | Type. `\n` is RETURN, `\c` SYS CONFIG, `\r` RESET, `\p` waits a second |
| `shot [local]` | The display, as a PNG file |
| `key <keys> ...` | Press keys. Those joined with + go together : `ctrl+f12` |
| `menu` | What the menu shows |
| `mouse <dx> <dy> [l][r]` | Move the mouse, holding the left and right buttons if given |
| `regs [reg=value ...]` | The 80186's registers |
| `speed [n]`, `cores`, `bench` | The speed, and how busy the board is |
| `peek <address> [count]`, `poke <address> <byte> ...` | Read and change memory. Addresses are 20 bits, in hex. |
| `reset`, `pause`, `resume` | |
| `time [set]` | The emulator's clock. `set` sets it from the PC's. |

## Writing programs on the PC

Make a .COM or .EXE with any assembler or compiler for the 8086 (or a .BAT), with the Mindset at DOS's prompt, then :

```
python3 source/scripts/control.py dosrun hello.com
python3 source/scripts/control.py dosrun game.exe level1.dat level2.dat
```

It makes a new disk, `run.imd`, with the program and any other files named after it, puts it in drive B, and types `b:hello`. A disk that was in drive B is taken out. `run.imd` is made anew each time, so don't keep anything on it.

`source/scripts/dosdisk.py` works on disk images on the PC itself, without the emulator :

```
python3 source/scripts/dosdisk.py new work.imd
python3 source/scripts/dosdisk.py put work.imd hello.com
python3 source/scripts/dosdisk.py dir work.imd
```

Mindset's Software Developer's Guide has the BIOS's calls (graphics, sound, the mouse), and [development/hardware.md](development/hardware.md) what is under them. A program can tell neither the board nor the PC from the other.
