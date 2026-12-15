# VisiOn on the Mindset

VisiCorp's VisiOn (1983), the first graphical desktop for the IBM PC, made to run on the
Mindset : stage 17 of the emulator's plan, planned in `documents/plangui.md`.

Here is what it needs to run on a Mindset, and a tool that sets it up. The installed program
itself, as it was, is in `software/vision`.

## What is here

| | |
| --- | --- |
| `drivers/mouse.s` | `MOUSE.COM` : a mouse driver (INT 33H) that gives VisiOn the Mindset's own mouse, from its BIOS (INT EEH, AH=1FH). It uses only what a real Mindset has. |
| `tools/install.py` | Puts VisiOn on a hard disk, set up for the Mindset. |
| `Makefile` | Builds `build/MOUSE.COM` (GNU as and ld : nothing else is needed). |

## Running it

The installed program is in `software/vision` : ToastyTech's `visionzip.zip`
(http://toastytech.com/guis/vision.html, "An unprotected preconfigured zip file"), unzipped,
which has `VISION.EXE`, `VISIONAT.EXE` and the directory `VISI_ON`, unprotected. (Its
MSCMOUSE.COM, a mouse driver for another mouse, is left out.)

1. `make` here, for `build/MOUSE.COM`.
2. A hard disk with MS-DOS 2.11 on it : a directory `hd0` in the emulator's storage, with
   DOS's files (`control.py dall` copies a DOS disk into one ; see `documents/gettingstarted.md`).
3. `python3 tools/install.py <storage>/hd0` (`--from` takes another copy, a zip or a directory).
4. Start the emulator with that storage and no floppy : DOS starts from C. Type `VON`.
   For the board, copy what `install.py` made to `hd0` on its SD card (`control.py put`),
   and reset it.

`install.py` changes one word of `VISION.EXE`, the kind of mouse (a word at file offset
206H : 0 none, 1 and 2 serial mice, 3 a mouse driver), to 3 ; puts `MOUSE.COM` beside it ;
and writes `VON.BAT`, which loads the driver and starts VisiOn. (Not `VISION.BAT` : DOS
would run `VISION.EXE` first.)

## How far it has got

- VisiOn starts in the Mindset's 256K, from the hard disk.
- The display works as it is : VisiOn draws into a CGA's memory at B8000 itself, and the
  Mindset's IBM mode shows that.
- The mouse works, through `MOUSE.COM` : pointing, the highlights, and clicking.
- The keyboard works.
- Word starts, and takes text ; Calc starts.
- It runs on the board the same.

What is still to do is in `documents/plangui.md`.

## Licence

The code here is MIT licensed, as the rest of the repository. Code taken from the VisiOn SDK
(https://git.sr.ht/~nkali/vision-sdk, MIT) would be kept with its licence beside it : none
is used so far.
