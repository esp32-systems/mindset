# Installing

How to set up the board, and build the emulator and put it on the board. [gettingstarted.md](gettingstarted.md) is how to use it once it is there.

These instructions are for Linux, where it is written and used. (The makefiles have what Windows needs, with MSYS2, from the c65-emulator, but this has not been built there.)

## What you need

**Hardware**

- An **Olimex ESP32-P4-PC**. This was written on a revision D.
- An **HDMI monitor** that takes 1280 x 720 at 60Hz, and its cable.
- A **USB keyboard**. A USB mouse, and a gamepad or two, can be added.
- A **microSD card**, formatted FAT32.
- A **USB-C data cable**, from the PC to the board. It powers the board, carries the program to it, and is the link `control.py` uses. A charge only cable powers the board, but the PC won't see it.
- Headphones or a speaker, for the 3.5mm jack, if you want sound.
- A **network cable**, if you want the clock set from the internet. It works without.

**Software**

- **PlatformIO** (`pio --version` should work). It fetches the ESP32-P4's tools itself the first time the board version is built : that takes a while, and a few GB of disk.
- **make**, **git**, **Python 3**, and **pyserial** for `control.py` with the board.
- For the emulator on the PC : **CMake**, a C compiler (gcc) and **SDL3** (its development files).
- **picocom**, for `make serial`, which shows the board's log.

On Debian or Ubuntu, most of these are :

```
sudo apt install build-essential cmake git python3 python3-serial picocom libsdl3-dev
```

(If your distribution has no SDL3 package yet, build it from https://github.com/libsdl-org/SDL and install it.)

## Linux : permission for the board's USB port

The board's USB-C socket appears as `/dev/ttyACM0` (or ACM1 ... if there are others). To use it without being root :

**1. A udev rule.** It lets anyone use the port, and tells ModemManager, which some distributions run, to leave it alone. Create `/etc/udev/rules.d/99-esp32p4.rules` containing :

```
# Espressif ESP32-P4 USB Serial/JTAG (the Olimex ESP32-P4-PC's USB-C socket)
SUBSYSTEM=="tty", ATTRS{idVendor}=="303a", ATTRS{idProduct}=="1001", MODE="0666", ENV{ID_MM_DEVICE_IGNORE}="1"
SUBSYSTEM=="usb", ATTRS{idVendor}=="303a", ATTRS{idProduct}=="1001", MODE="0666"
```

Then make udev read it, and unplug and plug the board in again :

```
sudo udevadm control --reload-rules
sudo udevadm trigger
```

**2. The dialout group.** Serial ports belong to it. Add yourself, then log out and in again :

```
sudo usermod -aG dialout $USER
```

To check : with the board plugged in, `lsusb` shows `303a:1001 Espressif USB JTAG/serial debug unit`.

## Getting the source

```
git clone https://codeberg.org/paulscottrobson/mindset
cd mindset
```

The Mindset's ROMs are in `documents/roms`, and are built into the emulator. The disks are in `software`.

## Setting up the board

1. **The SD card.** On the PC, make a directory `mindset` on it and copy the disks from `software` into that. The board starts with `mindset/disk0.imd` in drive A, so copy the one to start from to that name as well :

   ```
   mkdir /media/you/card/mindset
   cp software/*.imd /media/you/card/mindset
   cp software/msdos-2.00.imd /media/you/card/mindset/disk0.imd
   ```

   (Later, `control.py` can do this with the card in the board.)
2. **The monitor**, to the HDMI socket.
3. **The keyboard** (and mouse, gamepads) to the USB-A sockets.
4. **Sound**, to the 3.5mm jack, and the network cable.
5. **The USB-C data cable**, to the PC, last : this powers the board.

## Building and installing

In `source/apps/mindset` :

```
make upload
```

This builds the emulator for the board, writes it to the board's flash over the USB-C cable, and restarts it. No buttons need pressing.

| Command | Does |
| --- | --- |
| `make compile` | Build it for the board, without writing it |
| `make upload` | Build it, and write it to the board |
| `make serial` | Show the board's log (Ctrl+A Ctrl+X leaves) |
| `make all` | Upload, then show the log |
| `make emulator` | Build it for the PC, as `build/mindset` in the top directory |
| `make run` | Build it for the PC and run it |
| `make clean` | Remove the build |

If the board is not on `/dev/ttyACM0`, change `SERIAL_PORT` in `source/environment/common.linux.make`.

The emulator stays in the board's flash : from then on the board starts the Mindset whenever it is powered, from any USB-C supply.

## The PC version

In the top directory :

```
make emulators
build/mindset -storage software -disk0 msdos-2.00.imd
```

`-storage` is the directory that stands for the SD card. The Mindset writes to its disks, so use a copy of `software` if you want to keep those as they are.

## If something goes wrong

- **`make upload` can't find or open the port** : check that the cable carries data (`lsusb` shows the board), then the udev rule and the dialout group (above), and that nothing else has the port open (`make serial`, `control.py`, or a terminal program).
- **Nothing on the monitor** : the log (`make serial`) says what happened at the start.
- **The Mindset stays at "System Diagnostics in Progress"** : it takes some seconds. If it goes on, the disk in drive A isn't one that starts (several in `software` don't : `software/README.md`), or the card has no `mindset/disk0.imd`.
- **The keyboard does nothing** : it must be on one of the USB-A sockets, not the USB-C.
