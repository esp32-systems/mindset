# control.py

`source/scripts/control.py` controls the emulator from a PC, while it runs. It is the same for all of these emulators. What is only for this one is in `machine.py`, beside it.

- **The board** is controlled through its USB-C port, the one that it is programmed by. It needs pyserial (`pip install pyserial`). `--port` is for a port that isn't /dev/ttyACM0. The board's log is off while it talks.
- **The PC version** has to have been started with `-control`. Then use `-r`, or `--port tcp:localhost:<port>` for another port.

```
python3 source/scripts/control.py <command> ...         the board
python3 source/scripts/control.py -r <command> ...      the PC version
```

`-h` lists the commands. `-t <seconds>` is how long `run` waits, and `-v` shows what is sent.

Numbers are in hex (`$` or `0x` may go before them, `#` for decimal), but counts of frames and seconds are in decimal.

## Files

| Command | What it does |
| --- | --- |
| `ls [dir]` | list the storage (SD card) |
| `get <file> [local]` | copy a file from the storage |
| `put <local> ... [file\|dir/]` | copy a file to the storage, or several into a directory |
| `rm <file> ...` | delete files, or empty directories |
| `mv <old> <new>` | rename a file |
| `mkdir <dir>` | make a directory |
| `new <image>` | make a new, empty DOS disk (360K) |
| `dir <disk> [dir]` | list the files on a DOS disk : <disk> is an image on the storage, or 0 or 1 for the one in that drive |
| `dget <disk> <file> [local]` | copy a file off a DOS disk |
| `dall <disk> [dir]` | copy all of a DOS disk into a directory of the storage (hd0, drive C, if not given). Then reset, for DOS to see it. |
| `dput <disk> <local> [file]` | copy a file on to a DOS disk (replacing any) |
| `drm <disk> <file>` | delete a file from a DOS disk |
| `roms [local dir]` | put the ROMs in /systems/roms/mindset (from build/roms/mindset) |

## Disks, tapes and cartridges

| Command | What it does |
| --- | --- |
| `cart [slot] [name \| -]` | what is in the two slots, or change it (its RAM is saved) |
| `disk [drive] [name \| -]` | what is in the drives (0 1), or change it |
| `eject [drive]` | take a disk out |

## The machine

| Command | What it does |
| --- | --- |
| `reset` | turn it off and on |
| `pause` | stop it |
| `resume` | and let it go on |
| `run <frames>` | run that many frames (in decimal), then pause |
| `status` | paused or not, and the frame count |
| `speed [n]` | show or set the speed : 1-16 times, 0 flat out |
| `bench [seconds]` | run flat out for a time (default 10) : its speed |
| `cores [seconds] [speed]` | what each core is doing (default : 10 seconds, real speed) |
| `hard` | the hard disks, which are directories |
| `dosrun <program> [files ...]` | run a .COM, .EXE or .BAT from this computer : DOS must be waiting at its prompt. It goes on a new disk (run.imd), with any other files it needs, in drive 1, and B:<program> is typed |
| `time [set]` | show the emulator's clock, or set it (and the Mindset's) from this computer's |
| `sound` | what was played in the last 10ms |

## Memory and registers

| Command | What it does |
| --- | --- |
| `peek <address> [count]` | show memory, as the CPU sees it |
| `poke <address> <byte> ...` | change memory |
| `regs [reg=value ...]` | show the registers, or change them (AX BX CX DX SI DI BP SP CS DS ES SS IP FLAGS) |

## Keys and joysticks

| Command | What it does |
| --- | --- |
| `key <keys> ...` | press keys, one after another. Those joined with + go together (ctrl+shift+a) ; scroll is the debugger's |
| `mouse <across> <down> [buttons]` | move the mouse, with buttons down (1 left, 2 right) |
| `type <text>` | type it ; \n is RETURN |

## The picture

| Command | What it does |
| --- | --- |
| `shot [local]` | save the display, as a PNG file (default shot.png), or a .ppm |
| `menu` | the emulator's menu, as text |

Old words that still work : `cartridge` (cart), `carts` (cart), `disks` (disk), `mount` (disk), `umount` (eject), `unmount` (eject).

A script can use it too : `import control`, `link = control.Link("tcp:localhost:6565")`, then `control.Run(link,[ "type","hello\n" ])`.
