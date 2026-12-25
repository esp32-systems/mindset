// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      cpu80186.h
//      Purpose :   Intel 80186 CPU emulation : the CPU's state and its interface.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
//      Written from Intel's descriptions of the 8086 and 80186 (the iAPX 86/88, 186/188
//      User's Manual and the 80186 data sheet) : no code is taken from any other emulator.
//
// *******************************************************************************************
// *******************************************************************************************
//
//      This is the CPU alone : the 80186's on chip peripherals (the interrupt controller,
//      the timers, the DMA channels, the chip selects) are part of the machine, which sees
//      the CPU through the macros cpu80186_execute.h asks for, and drives its interrupt
//      line with CPU86SetINTR() and CPU86NMI().
//
//      The core runs a whole instruction at a time. Cycle counts are the 80186 data sheet's
//      (the 80186 works out effective addresses in hardware, so there is no extra time for
//      them as there is on the 8086) ; where the data sheet gives a range, the middle is
//      used. They are good enough to keep time by, not to be exact to the cycle.
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "common_module.h"

//
//      The registers are held as words, in the order the instructions number them (the
//      "reg" field of a ModR/M byte, and the low three bits of opcodes such as INC reg).
//      The byte registers AL CL DL BL AH CH DH BH are the low and high halves of the first
//      four : this needs a little endian host (the PC and the ESP32-P4 both are).
//
#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__)
#error "cpu80186 needs a little endian host : the byte registers overlay the word ones"
#endif

#define CPU86_AX        (0)                                                         // Accumulator
#define CPU86_CX        (1)                                                         // Count (string, loop, shift)
#define CPU86_DX        (2)                                                         // Data (I/O port, multiply / divide high)
#define CPU86_BX        (3)                                                         // Base
#define CPU86_SP        (4)                                                         // Stack pointer
#define CPU86_BP        (5)                                                         // Base pointer (SS relative)
#define CPU86_SI        (6)                                                         // Source index
#define CPU86_DI        (7)                                                         // Destination index

#define CPU86_ES        (0)                                                         // Segment registers, in the order the
#define CPU86_CS        (1)                                                         // instructions number them (MOV Sreg,
#define CPU86_SS        (2)                                                         // PUSH Sreg, the segment prefixes).
#define CPU86_DS        (3)

//
//      The flags register's bits. Bits 12-15 always read as 1 on the 8086 and 80186, and
//      bit 1 is always 1 ; bits 3 and 5 are always 0.
//
#define CPU86_F_CF      (0x0001)                                                    // Carry
#define CPU86_F_PF      (0x0004)                                                    // Parity (even number of 1s in the low byte)
#define CPU86_F_AF      (0x0010)                                                    // Auxiliary carry (out of bit 3)
#define CPU86_F_ZF      (0x0040)                                                    // Zero
#define CPU86_F_SF      (0x0080)                                                    // Sign
#define CPU86_F_TF      (0x0100)                                                    // Trap (single step)
#define CPU86_F_IF      (0x0200)                                                    // Interrupts enabled
#define CPU86_F_DF      (0x0400)                                                    // Direction (strings go down when set)
#define CPU86_F_OF      (0x0800)                                                    // Overflow
#define CPU86_F_FIXED   (0xF002)                                                    // The bits that are always 1,
#define CPU86_F_MASK    (0x0FD5)                                                    // and the bits that can change.

//
//      The CPU's state. It can be read or changed between calls to CPU86Execute().
//
typedef struct _CPU80186State {
    union {
        uint16_t w[8];                                                              // AX CX DX BX SP BP SI DI
        uint8_t  b[16];                                                             // AL AH CL CH DL DH BL BH (in memory order)
    } r;
    uint16_t seg[4];                                                                // ES CS SS DS
    uint16_t ip;                                                                    // Instruction pointer (offset in CS)
    uint16_t flags;                                                                 // Flags, always with CPU86_F_FIXED set.
    bool halted;                                                                    // HLT run : waiting for an interrupt.
    bool inhibit;                                                                   // No interrupt before the next instruction
                                                                                    // (after STI, MOV SS or POP SS).
    bool escTrap;                                                                   // ESC (D8-DF) traps to INT 7 : the relocation
                                                                                    // register's ET bit, set by the machine.
    bool testBusy;                                                                  // The TEST pin, high : WAIT holds until it
                                                                                    // is false. Set by the machine, which must
                                                                                    // end CPU86Execute() when it changes.
    volatile uint8_t lines;                                                         // Interrupt lines, CPU86_LINE_xxx
    int32_t breakAddress[2];                                                        // The debugger's stops : 20 bit addresses
                                                                                    // (-1 none), checked only while
                                                                                    // CPU86_LINE_BREAK is set.
    bool breakHit;                                                                  // CPU86Execute() ended at one of them.
    uint64_t totalCycles;                                                           // Cycles run since the reset.
} CPU80186STATE;

extern CPU80186STATE cpu86;

#define CPU86_LINE_INTR     (0x01)                                                  // INTR asserted (a level : the interrupt
                                                                                    // controller holds it until acknowledged)
#define CPU86_LINE_NMI      (0x02)                                                  // NMI edge seen, not yet taken
#define CPU86_LINE_STOP     (0x04)                                                  // CPU86StopExecution() was called : held
                                                                                    // with the lines, so one test each instruction.
#define CPU86_LINE_BREAK    (0x08)                                                  // Breakpoints are on : before each instruction,
                                                                                    // CS:IP is compared with breakAddress[]. Kept
                                                                                    // with the lines too, so it costs nothing off.

//
//      Interrupt types the CPU raises itself.
//
#define CPU86_INT_DIVIDE    (0)                                                     // Divide error (DIV, IDIV, AAM 0)
#define CPU86_INT_STEP      (1)                                                     // Single step (TF)
#define CPU86_INT_NMI       (2)                                                     // Non maskable interrupt
#define CPU86_INT_BREAK     (3)                                                     // INT 3
#define CPU86_INT_OVERFLOW  (4)                                                     // INTO with OF set
#define CPU86_INT_BOUND     (5)                                                     // BOUND out of range (80186)
#define CPU86_INT_OPCODE    (6)                                                     // Undefined opcode (80186)
#define CPU86_INT_ESCAPE    (7)                                                     // ESC with the ET bit set (80186)

void CPU86SetINTR(bool asserted);                                                   // Set the INTR line (a level)
void CPU86NMI(void);                                                                // Pulse NMI (an edge)
void CPU86StopExecution(void);                                                      // End CPU86Execute() after this instruction.
uint32_t CPU86Physical(uint16_t segment,uint16_t offset);                           // segment:offset as a 20 bit address.

//
//      Disassembly (src/cpu80186_disassemble.c). read() gives the byte at a 20 bit
//      address ; the instruction is at segment:offset. The text is Intel syntax, as the
//      manuals write it, and buffer needs 64 bytes. Returns the instruction's length.
//
int CPU86Disassemble(uint16_t segment,uint16_t offset,uint8_t (*read)(uint32_t),char *buffer);

//
//      These two are in cpu80186_execute.h, which one C file of the machine includes after
//      defining the macros it needs (see there).
//
void CPU86Reset(void);                                                              // Reset : CS:IP = FFFF:0000.
int CPU86Execute(int cycles);                                                       // Run at least that many cycles ;
                                                                                    // returns the cycles run.
