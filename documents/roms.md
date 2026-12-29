# ROMs

The Mindset needs four. They aren't in the repository, or built in.

## Where they go

**`/systems/roms/mindset/` on the SD card.** Make the two directories, and put them there.

- If any is missing, or is the wrong size, the display says which. It starts by itself when they are all there.
- Or send them from the PC to a board that is running, even one that is waiting for them : `python3 source/scripts/control.py roms`.
- **On the PC** the "SD card" is the `-storage` directory, so it is `systems/roms/mindset/` in that. If they aren't there, `build/roms/mindset/`, beside the program, is looked in. That is where `getroms.py` puts them.

## What is needed

| File | Bytes | What it is | SHA-256 |
| --- | --- | --- | --- |
| `bios-1.7.rom` | 32768 | The BIOS, version 1.7 : two 16K EPROMs, U60 and U59, joined | `13780a05f34c4c1052f8cf13621796707b63df6c95389b7a149d0e4898d63b9f` |
| `supervisor-8042.rom` | 2048 | The supervisory processor's (an 8042), U17 | `aff044f884bf5899284723516549e7ec8b460f06c930dca84f20e586e24052c4` |
| `keyboard-8749-3.0.rom` | 2048 | The keyboard's processor's (an 8749), version 3.0 | `a64e3886ef1cb7c3341b932aa2b5483399052ff9c5fce7e5cf5d29fd3a5c9584` |
| `sound-8042.rom` | 2048 | The sound processor's (an 8042), U16 : its tables are used | `44800ab098a5295a64da4b349ca2e9a272983d414c0694e1f1e27294b9468c2f` |

## Getting them

- **From your own Mindset.**
- Bitsavers has dumps of them. No place was found that is known to be allowed to give them away.

If you have them under other names, or in a zip file, this finds them by their SHA-256, and puts them in `build/roms/mindset` with the right names :

```
python3 source/scripts/getroms.py <directory or .zip>
```

The two BIOS EPROMs have to be joined first, even bytes from one and odd from the other : `development/hardware.md`.

## The disks

They aren't here either. Bitsavers has them, as ImageDisk files (`.imd`), which are used as they are : https://bitsavers.trailing-edge.com/bits/Mindset/. `development/software.md` says what each is, and how four were changed to not look for their original disk.

## May they be published?

Nothing was found that says so. The ROMs were Mindset Corporation's, and the programs their makers'.
