# Tests

```
make -C source/mindset emulator
python3 source/tests/runtests.py
```

It needs the ROMs, in `build/roms/mindset`, and the disks, in `disks`. All of it takes about a minute. A group's name after it runs only that.

| | |
| --- | --- |
| `programs` | MS-DOS, Vyper, the CAD disk, GW-BASIC and Lumena, each to the picture it should have, every pixel |
| `dos` | Files copied to and from DOS disks by `control.py`, and by DOS between a floppy and a hard disk |
| `control` | `control.py`, the menu, the debugger and the settings |

`source/scripts/tracecompare.py` compares the 80186 with MAME's, an instruction at a time.
