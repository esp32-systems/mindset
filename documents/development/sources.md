# Sources

No code was copied from another emulator. MAME was read, to see how the hardware behaves, and run, to compare with (`mame-differences.md`). `hardware.md` has where each fact is from.

| Source | Used for |
| --- | --- |
| c65-emulator (the owner's) | The first version's framework, menu, debugger and control |
| comx-35 (the owner's), commit `5d1beb4`, through cybervision | The framework now : common, display, USB, HID, keyboard, sound, storage, ROMs, the build, the runtime, the menu and `control` |
| Bitsavers | The manuals, the ROMs and the disks |
| The ROMs, disassembled | What the supervisory, keyboard and sound processors do |
| ToastyTech | VisiOn, installed |

## The licence, and what may be published

- **MIT** (`LICENSE`), with the parts by others in `NOTICE`.
- **The ROMs, their disassembly, the disks and the Developer's Guide aren't ours to publish**, so they aren't in the repository. The owner's copy has them in `build/roms`, `documents/reference` and `disks`.
