# The machine

`source/components/mindset`

The Mindset : everything round its CPUs. `development/hardware.md` says how the real one works.

## Usage

```c
MCHInitialise(&roms);               // Once : the memory, the ROMs
MCHLoadSettings("/mindset.cfg");    // The settings, and the clock
MCHReset();
SETInsertMedia();                   // The disks of last time ; or DSKInsert(0,"dos.imd")
MCHUpdate();                        // Runs a frame if it is time for one : call it all the time
```

## Files

| In `src/` | |
| --- | --- |
| `run.c` | Real time, faster, paused, or some frames |
| `machine.c` | The memory map, a frame, typing |
| `io.c`, `trap.c` | The I/O map, and the IBM trap |
| `video.c`, `gcp.c` | The display, drawn by the second core, and the graphics coprocessor |
| `supervisor.c`, `supervisor_function.c` | The supervisory and keyboard processors : their ROMs, or what they do |
| `controllers.c` | The mouse and joysticks |
| `audio.c`, `csp.c` | The sound, and the synthesiser |
| `fdc.c`, `disk.c` | The 8272, and the disk images |
| `harddisk.c` | Directories as hard disks |
| `cartridge.c` | The cartridges |
| `settings.c` | `mindset.cfg`, and SYS CONFIG |
| `listing.c` | `-listing` : the ROMs disassembled (the PC) |
