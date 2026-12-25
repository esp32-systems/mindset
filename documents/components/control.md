# Control

`source/components/control`

Control of the Mindset from the PC, by `source/scripts/control.py`.

## Usage

```c
CTLUpdate();                        // Do any commands that have come : call it all the time
CTLSetWaiting(true);                // Waiting for the ROMs : only files, and pictures
CTLSetMenu(&menu);                  // The application's menu, for MENU
```

## The link

- **On the board** : the USB-C port that the log uses. The log is turned off while control.py is talking (from HELLO to BYE, or 10 seconds without a command).
- **On the PC** : TCP port 6565, or another, when the emulator is started with `-control`.

A command is a line of text : a word, then its arguments, separated by spaces. Every number, name and block of data is in hex. The reply is a line : `OK`, perhaps followed by the answer, or `ERR` and a message. The commands are listed at the top of `src/control.c`.
