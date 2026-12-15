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
| `tools/hires.py` | The changes for 640 x 400 (`install.py --hires`), and how VisiOn draws. |
| `Makefile` | Builds `build/MOUSE.COM` (GNU as and ld : nothing else is needed). |

## Running it

The installed program is in `software/vision` : ToastyTech's `visionzip.zip`
(http://toastytech.com/guis/vision.html, "An unprotected preconfigured zip file"), unzipped,
which has `VISION.EXE`, `VISIONAT.EXE` and the directory `VISI_ON`, unprotected. (Its
MSCMOUSE.COM, a mouse driver for another mouse, is left out.)

1. `make` here, for `build/MOUSE.COM`.
2. A hard disk with MS-DOS 2.11 on it : a directory `hd0` in the emulator's storage, with
   DOS's files (`control.py dall` copies a DOS disk into one ; see `documents/gettingstarted.md`).
3. `python3 tools/install.py <storage>/hd0` (`--from` takes another copy, a zip or a directory ;
   `--hires` makes it 640 x 400).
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
- Or, not yet reliable, in the Mindset's own 640 x 400 mode (`--hires` ; Calc has problems
  there, `documents/plangui.md` says what) : twice the lines, the windows and menus
  laid out over all of them, text half as tall and very clear. VisiOn's pictures (Word's logo)
  are made for 200 lines, so they are squashed. On a real Mindset it is interlaced, and
  flickers. `tools/hires.py` says what is changed, and why it is so little : VisiOn has one
  general bit blitter, and the Mindset's 400 line layout can be described to it as a CGA's
  with different numbers.
- The mouse works, through `MOUSE.COM` : pointing, the highlights, and clicking. It uses one
  connector (the first that moves as only a mouse can, or `MOUSE A` / `MOUSE B`) ; `MOUSE H`
  is for 400 lines.
- The keyboard works.
- Word, Calc and Graph start and work : text, a worksheet with a formula, saved, and a
  series plotted as a bar chart.
- It runs on the board the same.

What is still to do is in `documents/plangui.md`.

## Licence

The code here is MIT licensed, as the rest of the repository. Code taken from the VisiOn SDK
(https://git.sr.ht/~nkali/vision-sdk, MIT) would be kept with its licence beside it : none
is used so far.
