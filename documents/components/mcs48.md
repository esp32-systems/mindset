# The MCS-48

`source/components/mcs48`

The 8042 (UPI-41) and 8749, for the Mindset's supervisory and keyboard processors. They run only with `-realroms`, as `supervisor_function.c` does what their ROMs do, faster.

```c
MCS48STATE cpu;                     // One each, so that several can run
```

`mcs48.h` describes the rest : the machine gives it the ROM, and functions for the ports and the test inputs. `mcs48_disassemble.c` is the disassembler.
