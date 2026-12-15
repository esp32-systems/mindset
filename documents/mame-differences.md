# Differences from MAME

MAME's Mindset driver is the only other emulation of the machine, and it is used
here as a reference : run as a program, to trace and compare, and read for the
wiring it has worked out (marked *(MAME)* in `hardware.md`). No code is taken
from it.

This lists where this emulator differs from MAME in ways that may be bugs (in
either), for finding and fixing them : where the two disagree and nothing yet
says which is right, and what is not written yet. Differences made on purpose
(design decisions, such as emulating the sound processor by function, or the
frame timing until the display is written) are not listed. Keep it up to date
as stages are done.

## Not settled (the documents and MAME disagree, or nothing says)

| What | MAME | Here |
| --- | --- | --- |
| The 8272 | MAME's full controller, with the drives' timing | At command level : a command runs a few scanlines after its last byte, a seek after its steps (specify's step rate), and the data moves by DMA at once. The 5.25" drives are always ready. |
| The supervisory 8042's RAM | (MAME's 8042) | 128 bytes, wrapping at 7F : the BIOS reads the key with host command 8C, RAM AC, which is 2C. |
| The 80186's timer inputs (TMR IN0, IN1) | Left as MAME's 80186 has them | Taken as held high, so the timers count. Agrees with MAME's start up timing. |
| Ports 8044 and 804C | Not mapped | Stubs. The BIOS writes 8044 each time it sets up the trap's DMA, and reads 804C before using the disk (and throws it away) : perhaps DRQ1's switch between the trap and the FDC. Nothing tried needs them. |
| The IBM trap's interrupt | INT0 | INT0, and NMI too : the BIOS's NMI vector is its trap handler (F800:6558), and it and the diagnostics' handler clear DHLT, which only an NMI sets. With INT0 alone, an IN with interrupts off would not get its value. (The diagnostics' trap test passes either way.) |
| What a trapped IN reads | 0000 | FFFF. The BIOS replaces AL for the ports it knows ; a port it doesn't know keeps this. |
| INT2's line | Fixed at line 398 of 480 | The picture line register 2 gives (MAME's own reckoning of its position, `199 - y`). One of the two is wrong for some value. |
| The GCP's status bit 10 (0400) | Set after every transfer | Set only when collision detection (mode bit 7) finds a match. With MAME, a program using collisions would collide every time. |
| GCP collision detection | Not done | A written pixel whose old value matches the collision word's value under its mask (a guess from the BIOS's test). |
| GCP right to left (mode bit 5) | Ignored : the addresses taken as the first pixel's | The addresses taken as the last pixel's, as the BIOS's BLT COPY gives them; the line's source read before it is written. MAME would start at the last pixel and draw rightwards : the copy lands its width, less a pixel, too far right. |
| GCP global mode 0501 | Nothing | Nothing (the same; what it is isn't known) |
| The GCP's interrupt | None (0005 and 0101 only; 0007 and 0103 do nothing) | Global mode bit 1 : when done, INT3 and the 8042's P1 bit 7 low, until port 8340 is written. 0007 / 0103 transfer too. |
| The 80186's instruction timings | MAME's | Intel's data sheet : the BIOS's CPU timing loop (F800:00D5) ends 2 passes in 10,300 later here (0.02%). One of the two has an instruction's cycles wrong. |
| The clock and settings at the start | (MAME's 8042, starting as its ROM does) | Put in the supervisory 8042's RAM once its program has started : the host's time, with the year from 1900 (126 for 2026, as DOS wants), and the settings from `mindset.cfg`. |
| The mouse's movement | A counter, each half cleared as it is read | Taken whole when the 8749 selects it. A movement the 8749 would not send (the same as the last, its halves alike) waits for the next read. |
| The sound 8042 | Runs its ROM | Does what the ROM does (`csp.c`), without running it. Its output is the average of the voices over each loop, with any steady level taken off. |
| How long a GCP transfer takes | No time | 10 cycles of the 80186 a word, fitted to a video of a real Mindset (`hardware.md`) ; the TEST pin (WAIT) is its busy line. |
| An RGB monitor | Not there : when the BIOS is set to a monitor, the colours are wrong | Its 16 colours, when the BIOS is set to one. |

## Not written yet (stubs : reads FF, writes lost, logged)

| What | Stage |
| --- | --- |
| The border : it is black | later |
| The module bays (8080-81FF) other than the stereo module | 16 |
