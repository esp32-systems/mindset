# The Mindset's software

Floppy disk images (ImageDisk, `.imd`), from bitsavers
(https://bitsavers.trailing-edge.com/bits/Mindset/), renamed. The emulator reads
them as they are: `build/mindset -storage software -disk0 msdos-2.00.imd`.

| File | Was | What |
| --- | --- | --- |
| `msdos-2.00.imd` | 05DOS | MS-DOS 2.00 for the Mindset, boots (AUTOEXEC runs DIR) |
| `msdos-2.11.imd` | 14DOS | MS-DOS 2.11 (1985), boots |
| `msdos-2.11-b.imd` | MS211 | The same disk as `msdos-2.11.imd` (the same sectors), dumped separately |
| `utilities.imd` | 02UTIL | DOS utilities (Norton's NU, ERRMON, FORMAT, DISKCOPY ...) |
| `diagnostics.imd` | 15DIAG | DIAG 1.1 : disk, keyboard, memory and I/O trap tests, boots |
| `gw-basic.imd` | 03BASIC | GW-BASIC (BASIC, BASICA), with SATURN.BAS, its copy protection patched out (below) |
| `lumena.imd` | 06LUMEN | Lumena 1.06, the paint program, its copy protection patched out (below) |
| `designer-program.imd` | 09DES-P | Designer 1.5, the program (has the DOS system files), its copy protection patched out (below) |
| `designer-data.imd` | 10DES-D | Designer's pictures, fonts and animations |
| `4-point-graphics.imd` | 11-4POI | 4-Point Graphics 1.02, its copy protection patched out (below). Start DOS, then `4point` |
| `pc-paintbrush.imd` | 13PCPBR | PC Paintbrush 1.0 and Frieze (has the DOS system files) |
| `cad-boot.imd` | 01BOOT | A CAD program (CP, with plotter drivers) : its boot disk |
| `cad-a.imd` | 07CAD-A | The same CAD program, disk A |
| `cad-b.imd` | 08CAD-B | The same, disk B (its directory is damaged) |
| `animation-demo.imd` | 12ANIM | An animation demonstration (ZIP.DAT) |
| `pop-demo.imd` | 17POPDEM | POPDEMO, a demonstration (has the DOS system files) |
| `format-hard-disk.imd` | 16FMTHD | FMTHARD, formats a hard disk (with its C source) |
| `mite.imd` | 04MITE | MITE : single sided, 8 sectors; IBM80, RAMDISK, MAKEQUIP, DIAG (what MITE stands for isn't known) |
| `vyper.imd` | VYPER | Vyper (Synapse Software), a game : single sided, 36 cylinders, its first track copy protected |

## The copy protection, patched out

Four of the programs check for the original diskette by reading cylinder 40, one
beyond the 40 cylinders (0-39) that a 360K disk has and that the dumps hold. The
check always fails on the dumps, so the four disks here are patched. The
originals, as dumped, are in `old/`.

- `lumena.imd`, `LUMENA.COM` (a Forth program) : the word REALLY, which does
  the check and prints "Lumena requires that the original diskette be in
  either drive A or the default drive", is made a word that does nothing. At
  file offset 7BDC (REALLY's code field) 67 17 (the colon definition's code)
  becomes 4D 10 (104D, NEXT, the inner interpreter : so the word goes straight
  on to the next one). Disk sector : cylinder
  22, head 1, sector 5.
- `designer-program.imd`, `DESIGNER.EXE` : the routine at file offset 1365C,
  which reads cylinder 40 (sector 90h) through INT 15h four times and, if they
  all fail, abandons the program, now starts with RET (B9 becomes C3). Disk
  sector : cylinder 14, head 1, sector 5.
- `gw-basic.imd`, `BASIC.EXE` : two copies of the check, at file offsets 3B9 and
  4386, each of which writes INT 13h over two harmless instructions, reads
  cylinder 40 (sector 90h), and puts them back. The jump taken when the read works
  is now always taken : at 3D0 and 439D, 73 becomes EB. Disk sectors : cylinder 5,
  head 0, sector 6 and cylinder 7, head 0, sector 2.
- `4-point-graphics.imd`, three files that look for cylinder 40, sector 94h :
  `MGI.EXE` and `MGI.TPL` (which is nearly the same file), at 1A94, B4 00 becomes B4 01
  (a failure gives the answer for success) ; `4PTM.EXE`, at 10946, B8 00 00 becomes
  B8 FF FF (the same). Disk sectors : cylinder 4, head 0, sector 4 ; cylinder 6,
  head 0, sector 2 ; cylinder 14, head 0, sector 7.

Vyper's protection (a sector 12 on its first track) is in the dump, and it starts
as it is.
