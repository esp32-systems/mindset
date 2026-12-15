// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      mcs48.h
//      Purpose :   Intel MCS-48 microcontroller emulation (the 8042 UPI-41 and the 8749) :
//                  the state of one, and the interface.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
//      Written from Intel's descriptions of the MCS-48 family and the UPI-41 (the MCS-48
//      Family User's Manual and the UPI-41A/42 data sheets) : no code is taken from any
//      other emulator.
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The Mindset has three : the supervisory 8042 and the sound 8042 (UPI-41 parts, which
//      a host CPU reads and writes as a peripheral), and the keyboard's 8749 (an 8048 with
//      EPROM). Only the supervisory one and the keyboard's are run; the sound 8042 is
//      emulated by what it does (plan.md, stage 9), and only disassembled.
//
//      Each is an MCS48STATE. The machine fills in its ROM, its kind, and the functions
//      that reach its pins (the ports, the test inputs), then calls MCS48Reset() and
//      MCS48Execute(). A UPI-41's host side is MCS48HostRead() and MCS48HostWrite().
//
//      Timing : the crystal is divided by 15 to make a machine cycle (the 8042 at
//      7.16MHz is 477,000 cycles a second). Instructions take 1 or 2 cycles. The timer
//      counts every 32 cycles.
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
//      The kinds of chip. They share the core, and differ in a few opcodes :
//
//      8048 family (8749) : BUS (INS A,BUS, OUTL BUS,A, ANL / ORL BUS,#), MOVX, the INT pin
//      (JNI), SEL MB0 / MB1, ENT0 CLK. 128 bytes of RAM.
//
//      UPI-41 (8042) : in their place, the data bus buffer to the host (IN A,DBB, OUT
//      DBB,A, MOV STS,A, JNIBF, JOBF), EN FLAGS, EN DMA ; the "input buffer full"
//      interrupt in place of INT. 128 bytes of RAM (the 8042 ; the later UPI-42AH has 256).
//
#define MCS48_8048      (0)                                                         // An 8048 / 8049 / 8749
#define MCS48_UPI41     (1)                                                         // An 8041 / 8042 / 8742

//
//      The ports, as MCS48PORTREAD and MCS48PORTWRITE number them.
//
#define MCS48_PORT_BUS  (0)                                                         // The data bus (8048 only)
#define MCS48_PORT_P1   (1)                                                         // Port 1
#define MCS48_PORT_P2   (2)                                                         // Port 2

//
//      The PSW's bits. Bits 2-0 are the stack pointer, bit 3 is always 1.
//
#define MCS48_PSW_CY    (0x80)                                                      // Carry
#define MCS48_PSW_AC    (0x40)                                                      // Auxiliary carry (out of bit 3)
#define MCS48_PSW_F0    (0x20)                                                      // Flag 0 (user)
#define MCS48_PSW_BS    (0x10)                                                      // Register bank : 0 at 00, 1 at 18

//
//      A UPI-41's status register, as the host reads it. Bits 7-4 are the chip's own
//      (MOV STS,A).
//
#define MCS48_STS_OBF   (0x01)                                                      // Output buffer full : the host can read
#define MCS48_STS_IBF   (0x02)                                                      // Input buffer full : not read by the chip yet
#define MCS48_STS_F0    (0x04)                                                      // F0, as the chip sets it
#define MCS48_STS_F1    (0x08)                                                      // F1 : the last host write was a command (A0=1)

struct _MCS48State;

typedef uint8_t (*MCS48PORTREAD)(struct _MCS48State *cpu,int port);                 // The pins of a port, as they read
typedef void (*MCS48PORTWRITE)(struct _MCS48State *cpu,int port,uint8_t data);      // A port's new output latch
typedef bool (*MCS48TESTREAD)(struct _MCS48State *cpu,int pin);                     // T0 (0), T1 (1) or INT (2, 8048 :
                                                                                    // true when low, asserted)

typedef struct _MCS48State {
    //
    //      Set by the machine before MCS48Reset().
    //
    int kind;                                                                       // MCS48_8048 or MCS48_UPI41
    const uint8_t *rom;                                                             // The program,
    uint16_t romSize;                                                               // and its size (a power of 2).
    MCS48PORTREAD readPort;                                                         // The pins (P1, P2, BUS).
    MCS48PORTWRITE writePort;                                                       // A port written.
    MCS48TESTREAD readTest;                                                         // T0, T1, INT.
    void *context;                                                                  // The machine's, for the functions above.
    const char *name;                                                               // For the log.
    //
    //      The chip.
    //
    uint8_t a;                                                                      // Accumulator
    uint16_t pc;                                                                    // Program counter (12 bits)
    uint8_t psw;                                                                    // CY AC F0 BS 1 SP2 SP1 SP0
    bool f1;                                                                        // Flag 1 (on a UPI-41, also STS bit 3)
    bool memoryBank;                                                                // SEL MB1 : A11 on the next JMP / CALL
    uint8_t ram[256];                                                               // Internal RAM : registers, stack, data
    uint8_t ramMask;                                                                // 7F (128 bytes) or FF (256)
    uint8_t latch[3];                                                               // Port output latches : BUS, P1, P2
    //
    //      The timer / counter.
    //
    uint8_t timer;                                                                  // The count
    uint8_t prescale;                                                               // Cycles towards the next count (of 32)
    bool timerRunning,counterRunning;                                               // STRT T / STRT CNT (STOP TCNT : neither)
    bool timerFlag;                                                                 // TF : overflowed (JTF clears it)
    bool lastT1;                                                                    // T1 last cycle, for the counter's edges
    //
    //      Interrupts.
    //
    bool externalEnabled;                                                           // EN I : INT (8048) or IBF (UPI-41)
    bool timerEnabled;                                                              // EN TCNTI
    bool timerPending;                                                              // Timer overflowed, interrupt not yet taken
    bool inInterrupt;                                                               // In a handler : none other till RETR
    //
    //      The UPI-41's host interface.
    //
    uint8_t dbbIn;                                                                  // Written by the host, read by IN A,DBB
    uint8_t dbbOut;                                                                 // Written by OUT DBB,A, read by the host
    uint8_t status;                                                                 // STS : OBF IBF F0 F1, and bits 7-4
    bool flagsEnabled;                                                              // EN FLAGS : P24 = OBF, P25 = not IBF
    bool dmaEnabled;                                                                // EN DMA (not used by the Mindset)
    //
    //      Counting.
    //
    uint64_t totalCycles;                                                           // Machine cycles since the reset
} MCS48STATE;

void MCS48Reset(MCS48STATE *cpu);                                                   // Reset (PC 0, ports FF, all disabled)
int MCS48Execute(MCS48STATE *cpu,int cycles);                                       // Run at least that many machine
                                                                                    // cycles ; returns the cycles run.
uint8_t MCS48HostRead(MCS48STATE *cpu,int a0);                                      // UPI-41 : the host reads (A0 0 data,
void MCS48HostWrite(MCS48STATE *cpu,int a0,uint8_t data);                           // 1 status) or writes (0 data, 1 command)
uint8_t MCS48PortOutput(MCS48STATE *cpu,int port);                                  // What a port drives now (its latch, and
                                                                                    // on a UPI-41 with EN FLAGS, P24 / P25).

//
//      Disassembly (src/mcs48_disassemble.c). The text is Intel's syntax, and buffer
//      needs 32 bytes. Returns the instruction's length (1 or 2).
//
int MCS48Disassemble(const uint8_t *rom,uint16_t romSize,uint16_t address,int kind,char *buffer);
