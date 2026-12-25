// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      mcs48.c
//      Purpose :   Intel MCS-48 microcontroller emulation (the 8042 UPI-41 and the 8749) :
//                  the instructions, the timer, the interrupts and the UPI-41's host side.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
//      Written from Intel's descriptions of the MCS-48 family and the UPI-41 (the MCS-48
//      Family User's Manual and the UPI-41A/42 data sheets) : no code is taken from any
//      other emulator.
//
// *******************************************************************************************
// *******************************************************************************************

#include "mcs48.h"

// *******************************************************************************************
//
//                                  Registers, RAM and the stack
//
// *******************************************************************************************

//
//      Register Rn (0-7) : in RAM, at 00-07 for bank 0, 18-1F for bank 1 (BS set).
//
#define REG(cpu,n)      ((cpu)->ram[(((cpu)->psw & MCS48_PSW_BS) ? 0x18 : 0x00) + (n)])
//
//      The RAM byte R0 or R1 points to (@R0, @R1), within the RAM there is.
//
#define IND(cpu,n)      ((cpu)->ram[REG(cpu,n) & (cpu)->ramMask])

/**
 * @brief      Fetch the next program byte and step the PC. The PC steps in its low 11
 *             bits only : A11 (the memory bank) is changed only by JMP, CALL and returns.
 *
 * @param      cpu   The chip
 *
 * @return     The byte.
 */
static inline uint8_t _MCSFetch(MCS48STATE *cpu) {
    uint8_t b = cpu->rom[cpu->pc & (cpu->romSize - 1)];
    cpu->pc = (cpu->pc & 0x800) | ((cpu->pc + 1) & 0x7FF);
    return b;
}

/**
 * @brief      Read a program byte (MOVP, MOVP3, JMPP), from the ROM there is.
 */
static inline uint8_t _MCSProgram(MCS48STATE *cpu,uint16_t address) {
    return cpu->rom[address & (cpu->romSize - 1)];
}

/**
 * @brief      Push the PC and the PSW's top four bits (CY AC F0 BS) onto the stack, as a
 *             CALL or an interrupt does. The stack is 8 pairs of bytes at 08-17 : the PC's
 *             low byte, then the PSW's top nibble with the PC's bits 11-8. SP (PSW bits
 *             2-0) counts the pairs, wrapping round after 8.
 *
 * @param      cpu   The chip
 */
static void _MCSPush(MCS48STATE *cpu) {
    int sp = cpu->psw & 7;
    cpu->ram[0x08 + sp * 2] = cpu->pc & 0xFF;
    cpu->ram[0x09 + sp * 2] = (cpu->psw & 0xF0) | ((cpu->pc >> 8) & 0x0F);
    cpu->psw = (cpu->psw & ~7) | ((sp + 1) & 7);
}

/**
 * @brief      Pop the PC (RET), and with RETR the PSW's top nibble too.
 *
 * @param      cpu      The chip
 * @param[in]  restore  true for RETR : CY AC F0 BS come back as well.
 */
static void _MCSPop(MCS48STATE *cpu,bool restore) {
    int sp = ((cpu->psw & 7) - 1) & 7;
    cpu->psw = (cpu->psw & ~7) | sp;
    uint8_t high = cpu->ram[0x09 + sp * 2];
    cpu->pc = cpu->ram[0x08 + sp * 2] | ((high & 0x0F) << 8);
    if (restore) cpu->psw = (high & 0xF0) | (cpu->psw & 0x0F);
}

// *******************************************************************************************
//
//                                          Arithmetic
//
// *******************************************************************************************

/**
 * @brief      ADD and ADDC : A = A + value (+ CY), setting CY (carry out of bit 7) and AC
 *             (carry out of bit 3).
 *
 * @param      cpu       The chip
 * @param[in]  value     What is added
 * @param[in]  useCarry  true for ADDC
 */
static void _MCSAdd(MCS48STATE *cpu,uint8_t value,bool useCarry) {
    unsigned carry = (useCarry && (cpu->psw & MCS48_PSW_CY)) ? 1 : 0;
    unsigned r = cpu->a + value + carry;
    cpu->psw &= ~(MCS48_PSW_CY | MCS48_PSW_AC);
    if (r > 0xFF) cpu->psw |= MCS48_PSW_CY;
    if (((cpu->a & 0x0F) + (value & 0x0F) + carry) > 0x0F) cpu->psw |= MCS48_PSW_AC;
    cpu->a = (uint8_t)r;
}

/**
 * @brief      DA A : make A packed BCD after adding two packed BCD bytes. CY is set if
 *             the result is over 99, and never cleared.
 *
 * @param      cpu   The chip
 */
static void _MCSDecimalAdjust(MCS48STATE *cpu) {
    if ((cpu->a & 0x0F) > 9 || (cpu->psw & MCS48_PSW_AC)) {                         // Low digit out of range.
        if (cpu->a + 6 > 0xFF) cpu->psw |= MCS48_PSW_CY;
        cpu->a += 6;
    }
    if ((cpu->a >> 4) > 9 || (cpu->psw & MCS48_PSW_CY)) {                           // High digit out of range.
        if (cpu->a + 0x60 > 0xFF) cpu->psw |= MCS48_PSW_CY;
        cpu->a += 0x60;
        cpu->psw |= MCS48_PSW_CY;
    }
}

// *******************************************************************************************
//
//                                      Ports and the host
//
// *******************************************************************************************

/**
 * @brief      What a port drives now : its latch, and on a UPI-41 with EN FLAGS, P24 is
 *             OBF and P25 is the inverse of IBF (so the host can be interrupted by them).
 *
 * @param      cpu   The chip
 * @param[in]  port  MCS48_PORT_xxx
 *
 * @return     The port's outputs.
 */
uint8_t MCS48PortOutput(MCS48STATE *cpu,int port) {
    uint8_t value = cpu->latch[port];
    if (port == MCS48_PORT_P2 && cpu->kind == MCS48_UPI41 && cpu->flagsEnabled) {
        value = (value & ~0x30) | ((cpu->status & MCS48_STS_OBF) ? 0x10 : 0x00) |
                ((cpu->status & MCS48_STS_IBF) ? 0x00 : 0x20);
    }
    return value;
}

/**
 * @brief      Tell the machine a port's output has changed.
 */
static void _MCSPortChanged(MCS48STATE *cpu,int port) {
    if (cpu->writePort != NULL) cpu->writePort(cpu,port,MCS48PortOutput(cpu,port));
}

/**
 * @brief      Read a port as an input. P1 and P2 are "quasi bidirectional" : a pin reads 0
 *             if its latch drives it low, or if something outside pulls it low, so the
 *             pins are ANDed with the latch. The BUS is truly bidirectional : the pins as
 *             they are.
 *
 * @param      cpu   The chip
 * @param[in]  port  MCS48_PORT_xxx
 *
 * @return     The value read.
 */
static uint8_t _MCSPortRead(MCS48STATE *cpu,int port) {
    uint8_t pins = (cpu->readPort != NULL) ? cpu->readPort(cpu,port) : 0xFF;
    return (port == MCS48_PORT_BUS) ? pins : (pins & MCS48PortOutput(cpu,port));
}

/**
 * @brief      Read a test input : T0 (0), T1 (1), or INT (2 : true when asserted, low).
 *             With nothing connected, T0 and T1 read 1 and INT is not asserted.
 */
static inline bool _MCSTest(MCS48STATE *cpu,int pin) {
    return (cpu->readTest != NULL) ? cpu->readTest(cpu,pin) : (pin != 2);
}

/**
 * @brief      The host reads a UPI-41 : A0 0 is the output buffer (and clears OBF), A0 1
 *             the status register.
 *
 * @param      cpu   The chip
 * @param[in]  a0    The host's address line A0
 *
 * @return     The byte read.
 */
uint8_t MCS48HostRead(MCS48STATE *cpu,int a0) {
    if (a0 == 0) {
        cpu->status &= ~MCS48_STS_OBF;                                              // Read : the buffer is empty again.
        if (cpu->flagsEnabled) _MCSPortChanged(cpu,MCS48_PORT_P2);                  // (P24 follows OBF.)
        return cpu->dbbOut;
    }
    uint8_t status = cpu->status & ~(MCS48_STS_F0 | MCS48_STS_F1);                  // F0 and F1 are the chip's flags.
    if (cpu->psw & MCS48_PSW_F0) status |= MCS48_STS_F0;
    if (cpu->f1) status |= MCS48_STS_F1;
    return status;
}

/**
 * @brief      The host writes a UPI-41 : the byte goes in the input buffer, IBF is set,
 *             and F1 says which it was : 0 data (A0 0), 1 a command (A0 1). With EN I, the
 *             chip is interrupted (vector 3).
 *
 * @param      cpu   The chip
 * @param[in]  a0    The host's address line A0
 * @param[in]  data  The byte
 */
void MCS48HostWrite(MCS48STATE *cpu,int a0,uint8_t data) {
    cpu->dbbIn = data;
    cpu->status |= MCS48_STS_IBF;
    cpu->f1 = (a0 != 0);
    if (cpu->flagsEnabled) _MCSPortChanged(cpu,MCS48_PORT_P2);                      // (P25 follows IBF.)
}

// *******************************************************************************************
//
//                                  The timer, and interrupts
//
// *******************************************************************************************

/**
 * @brief      Count the timer or counter once : FF to 00 sets TF, and asks for the timer
 *             interrupt (if EN TCNTI).
 */
static void _MCSTimerCount(MCS48STATE *cpu) {
    cpu->timer++;
    if (cpu->timer == 0) {
        cpu->timerFlag = true;
        if (cpu->timerEnabled) cpu->timerPending = true;
    }
}

/**
 * @brief      Let time pass for the timer : as a timer it counts once every 32 machine
 *             cycles ; as a counter, on each fall of T1 (looked at once an instruction).
 *
 * @param      cpu     The chip
 * @param[in]  cycles  The cycles the last instruction took
 */
static inline void _MCSTimerAdvance(MCS48STATE *cpu,int cycles) {
    if (cpu->timerRunning) {
        cpu->prescale += cycles;
        while (cpu->prescale >= 32) {
            cpu->prescale -= 32;
            _MCSTimerCount(cpu);
        }
    } else if (cpu->counterRunning) {
        bool t1 = _MCSTest(cpu,1);
        if (cpu->lastT1 && !t1) _MCSTimerCount(cpu);                                // High to low : one count.
        cpu->lastT1 = t1;
    }
}

/**
 * @brief      Take an interrupt, if one is waiting and none is being handled. The external
 *             one (INT on an 8048, IBF on a UPI-41) comes first, to 003 ; then the timer's,
 *             to 007. Either is a CALL (2 cycles), and none other is taken till RETR.
 *
 * @param      cpu   The chip
 *
 * @return     The cycles taken, 0 if there was no interrupt.
 */
static inline int _MCSInterrupts(MCS48STATE *cpu) {
    if (cpu->inInterrupt) return 0;
    bool external = false;
    if (cpu->externalEnabled) {
        external = (cpu->kind == MCS48_UPI41) ? ((cpu->status & MCS48_STS_IBF) != 0) : _MCSTest(cpu,2);
    }
    if (external) {
        _MCSPush(cpu);
        cpu->pc = 0x003;
    } else if (cpu->timerPending && cpu->timerEnabled) {
        cpu->timerPending = false;
        _MCSPush(cpu);
        cpu->pc = 0x007;
    } else {
        return 0;
    }
    cpu->inInterrupt = true;
    return 2;
}

// *******************************************************************************************
//
//                                          Reset
//
// *******************************************************************************************

/**
 * @brief      Reset : PC 0, bank 0, SP 0, memory bank 0, the ports all 1s (inputs), the
 *             timer stopped, interrupts disabled, the host buffers empty. The RAM is left
 *             as it was (as a real chip's).
 *
 * @param      cpu   The chip (its kind, ROM and functions set)
 */
void MCS48Reset(MCS48STATE *cpu) {
    cpu->a = 0;
    cpu->pc = 0;
    cpu->psw = 0x08;
    cpu->f1 = false;
    cpu->memoryBank = false;
    cpu->ramMask = 0x7F;                                                            // 128 bytes : the 8049 / 8749 and the
                                                                                    // 8042 (the UPI-42AH's 256 aren't the
                                                                                    // Mindset's : its 8042 reads its RAM
                                                                                    // for host commands 80-FF at command
                                                                                    // + 20h, so 8C, the key, is 2C).
    cpu->latch[MCS48_PORT_BUS] = cpu->latch[MCS48_PORT_P1] = cpu->latch[MCS48_PORT_P2] = 0xFF;
    cpu->timer = 0;cpu->prescale = 0;
    cpu->timerRunning = cpu->counterRunning = false;
    cpu->timerFlag = false;
    cpu->lastT1 = true;
    cpu->externalEnabled = cpu->timerEnabled = cpu->timerPending = false;
    cpu->inInterrupt = false;
    cpu->dbbIn = cpu->dbbOut = 0;
    cpu->status = 0;
    cpu->flagsEnabled = cpu->dmaEnabled = false;
    cpu->totalCycles = 0;
}

// *******************************************************************************************
//
//                                          Running
//
// *******************************************************************************************

/**
 * @brief      A conditional jump : the second byte is the low 8 bits of the address, in
 *             the page that byte is in (so a jump whose operand is the last byte of a page
 *             stays in that page).
 *
 * @param      cpu   The chip
 * @param[in]  jump  true to jump
 */
static inline void _MCSJumpIf(MCS48STATE *cpu,bool jump) {
    uint16_t operandAddress = cpu->pc;
    uint8_t low = _MCSFetch(cpu);
    if (jump) cpu->pc = (operandAddress & 0xF00) | low;
}

/**
 * @brief      Run the chip for at least the given number of machine cycles.
 *
 * @param      cpu     The chip
 * @param[in]  cycles  Machine cycles to run (the crystal / 15)
 *
 * @return     The cycles actually run.
 */
int MCS48Execute(MCS48STATE *cpu,int cycles) {
    int left = cycles;
    bool upi = (cpu->kind == MCS48_UPI41);
    while (left > 0) {
        int taken = _MCSInterrupts(cpu);                                            // An interrupt, if one is due.
        if (taken == 0) {
            uint8_t op = _MCSFetch(cpu);
            taken = 1;                                                              // Most take 1 cycle ; the rest say.
            switch (op) {
                // -------------------------------------------------------------------
                //      Accumulator : arithmetic and logic. "Rr" is a register, "@Ri"
                //      the RAM R0 / R1 points to, "#" a byte that follows.
                // -------------------------------------------------------------------
                case 0x03: _MCSAdd(cpu,_MCSFetch(cpu),false);taken = 2;break;      // ADD A,#
                case 0x13: _MCSAdd(cpu,_MCSFetch(cpu),true);taken = 2;break;       // ADDC A,#
                case 0x60: case 0x61: _MCSAdd(cpu,IND(cpu,op & 1),false);break;    // ADD A,@Ri
                case 0x70: case 0x71: _MCSAdd(cpu,IND(cpu,op & 1),true);break;     // ADDC A,@Ri
                case 0x68: case 0x69: case 0x6A: case 0x6B: case 0x6C: case 0x6D: case 0x6E: case 0x6F:
                    _MCSAdd(cpu,REG(cpu,op & 7),false);break;                       // ADD A,Rr
                case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F:
                    _MCSAdd(cpu,REG(cpu,op & 7),true);break;                        // ADDC A,Rr

                case 0x43: cpu->a |= _MCSFetch(cpu);taken = 2;break;               // ORL A,#
                case 0x40: case 0x41: cpu->a |= IND(cpu,op & 1);break;             // ORL A,@Ri
                case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F:
                    cpu->a |= REG(cpu,op & 7);break;                                // ORL A,Rr
                case 0x53: cpu->a &= _MCSFetch(cpu);taken = 2;break;               // ANL A,#
                case 0x50: case 0x51: cpu->a &= IND(cpu,op & 1);break;             // ANL A,@Ri
                case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
                    cpu->a &= REG(cpu,op & 7);break;                                // ANL A,Rr
                case 0xD3: cpu->a ^= _MCSFetch(cpu);taken = 2;break;               // XRL A,#
                case 0xD0: case 0xD1: cpu->a ^= IND(cpu,op & 1);break;             // XRL A,@Ri
                case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF:
                    cpu->a ^= REG(cpu,op & 7);break;                                // XRL A,Rr

                case 0x17: cpu->a++;break;                                          // INC A
                case 0x07: cpu->a--;break;                                          // DEC A
                case 0x27: cpu->a = 0;break;                                        // CLR A
                case 0x37: cpu->a = ~cpu->a;break;                                  // CPL A
                case 0x47: cpu->a = (cpu->a << 4) | (cpu->a >> 4);break;            // SWAP A : the nibbles
                case 0x57: _MCSDecimalAdjust(cpu);break;                            // DA A
                case 0xE7: cpu->a = (cpu->a << 1) | (cpu->a >> 7);break;            // RL A
                case 0x77: cpu->a = (cpu->a >> 1) | (cpu->a << 7);break;            // RR A
                case 0xF7: {                                                        // RLC A : through CY
                    uint8_t carry = (cpu->psw & MCS48_PSW_CY) ? 1 : 0;
                    cpu->psw = (cpu->psw & ~MCS48_PSW_CY) | ((cpu->a & 0x80) ? MCS48_PSW_CY : 0);
                    cpu->a = (cpu->a << 1) | carry;
                    break;
                }
                case 0x67: {                                                        // RRC A : through CY
                    uint8_t carry = (cpu->psw & MCS48_PSW_CY) ? 0x80 : 0;
                    cpu->psw = (cpu->psw & ~MCS48_PSW_CY) | ((cpu->a & 0x01) ? MCS48_PSW_CY : 0);
                    cpu->a = (cpu->a >> 1) | carry;
                    break;
                }

                // -------------------------------------------------------------------
                //      Registers and RAM.
                // -------------------------------------------------------------------
                case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F:
                    REG(cpu,op & 7)++;break;                                        // INC Rr
                case 0x10: case 0x11: IND(cpu,op & 1)++;break;                     // INC @Ri
                case 0xC8: case 0xC9: case 0xCA: case 0xCB: case 0xCC: case 0xCD: case 0xCE: case 0xCF:
                    REG(cpu,op & 7)--;break;                                        // DEC Rr
                case 0x23: cpu->a = _MCSFetch(cpu);taken = 2;break;                // MOV A,#
                case 0xF8: case 0xF9: case 0xFA: case 0xFB: case 0xFC: case 0xFD: case 0xFE: case 0xFF:
                    cpu->a = REG(cpu,op & 7);break;                                 // MOV A,Rr
                case 0xF0: case 0xF1: cpu->a = IND(cpu,op & 1);break;              // MOV A,@Ri
                case 0xA8: case 0xA9: case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF:
                    REG(cpu,op & 7) = cpu->a;break;                                 // MOV Rr,A
                case 0xA0: case 0xA1: IND(cpu,op & 1) = cpu->a;break;              // MOV @Ri,A
                case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF:
                    REG(cpu,op & 7) = _MCSFetch(cpu);taken = 2;break;               // MOV Rr,#
                case 0xB0: case 0xB1: {                                             // MOV @Ri,#
                    uint8_t d = _MCSFetch(cpu);
                    IND(cpu,op & 1) = d;
                    taken = 2;
                    break;
                }
                case 0x28: case 0x29: case 0x2A: case 0x2B: case 0x2C: case 0x2D: case 0x2E: case 0x2F: {
                    uint8_t t = REG(cpu,op & 7);REG(cpu,op & 7) = cpu->a;cpu->a = t;  // XCH A,Rr
                    break;
                }
                case 0x20: case 0x21: {                                             // XCH A,@Ri
                    uint8_t t = IND(cpu,op & 1);IND(cpu,op & 1) = cpu->a;cpu->a = t;
                    break;
                }
                case 0x30: case 0x31: {                                             // XCHD A,@Ri : the low nibbles only
                    uint8_t m = IND(cpu,op & 1);
                    IND(cpu,op & 1) = (m & 0xF0) | (cpu->a & 0x0F);
                    cpu->a = (cpu->a & 0xF0) | (m & 0x0F);
                    break;
                }
                case 0xC7: cpu->a = cpu->psw | 0x08;break;                         // MOV A,PSW (bit 3 reads 1)
                case 0xD7: cpu->psw = cpu->a | 0x08;break;                         // MOV PSW,A
                case 0xA3:                                                          // MOVP A,@A : a byte of this page
                    cpu->a = _MCSProgram(cpu,(cpu->pc & 0xF00) | cpu->a);           // of the program (the page of the
                    taken = 2;                                                      // next instruction).
                    break;
                case 0xE3:                                                          // MOVP3 A,@A : a byte of page 3
                    cpu->a = _MCSProgram(cpu,0x300 | cpu->a);
                    taken = 2;
                    break;

                // -------------------------------------------------------------------
                //      Flags.
                // -------------------------------------------------------------------
                case 0x97: cpu->psw &= ~MCS48_PSW_CY;break;                         // CLR C
                case 0xA7: cpu->psw ^= MCS48_PSW_CY;break;                          // CPL C
                case 0x85: cpu->psw &= ~MCS48_PSW_F0;break;                         // CLR F0
                case 0x95: cpu->psw ^= MCS48_PSW_F0;break;                          // CPL F0
                case 0xA5: cpu->f1 = false;break;                                   // CLR F1
                case 0xB5: cpu->f1 = !cpu->f1;break;                                // CPL F1
                case 0xC5: cpu->psw &= ~MCS48_PSW_BS;break;                         // SEL RB0
                case 0xD5: cpu->psw |= MCS48_PSW_BS;break;                          // SEL RB1

                // -------------------------------------------------------------------
                //      Jumps and calls. JMP and CALL have address bits 10-8 in the
                //      opcode's top three bits, 7-0 in the next byte, and A11 from
                //      SEL MB0 / MB1.
                // -------------------------------------------------------------------
                case 0x04: case 0x24: case 0x44: case 0x64: case 0x84: case 0xA4: case 0xC4: case 0xE4: {
                    uint8_t low = _MCSFetch(cpu);                                   // JMP addr
                    cpu->pc = (cpu->memoryBank ? 0x800 : 0) | ((op & 0xE0) << 3) | low;
                    taken = 2;
                    break;
                }
                case 0x14: case 0x34: case 0x54: case 0x74: case 0x94: case 0xB4: case 0xD4: case 0xF4: {
                    uint8_t low = _MCSFetch(cpu);                                   // CALL addr
                    _MCSPush(cpu);
                    cpu->pc = (cpu->memoryBank ? 0x800 : 0) | ((op & 0xE0) << 3) | low;
                    taken = 2;
                    break;
                }
                case 0x83: _MCSPop(cpu,false);taken = 2;break;                     // RET
                case 0x93:                                                          // RETR : the PSW too, and the end of
                    _MCSPop(cpu,true);                                              // an interrupt.
                    cpu->inInterrupt = false;
                    taken = 2;
                    break;
                case 0xB3: {                                                        // JMPP @A : to the byte at A in this
                    uint16_t page = cpu->pc & 0xF00;                                // page.
                    cpu->pc = page | _MCSProgram(cpu,page | cpu->a);
                    taken = 2;
                    break;
                }
                case 0xE8: case 0xE9: case 0xEA: case 0xEB: case 0xEC: case 0xED: case 0xEE: case 0xEF:
                    REG(cpu,op & 7)--;                                              // DJNZ Rr,addr
                    _MCSJumpIf(cpu,REG(cpu,op & 7) != 0);
                    taken = 2;
                    break;
                case 0x12: case 0x32: case 0x52: case 0x72: case 0x92: case 0xB2: case 0xD2: case 0xF2:
                    _MCSJumpIf(cpu,(cpu->a >> (op >> 5)) & 1);                      // JBb : bit b of A set
                    taken = 2;
                    break;
                case 0xF6: _MCSJumpIf(cpu,(cpu->psw & MCS48_PSW_CY) != 0);taken = 2;break;     // JC
                case 0xE6: _MCSJumpIf(cpu,(cpu->psw & MCS48_PSW_CY) == 0);taken = 2;break;     // JNC
                case 0xC6: _MCSJumpIf(cpu,cpu->a == 0);taken = 2;break;                       // JZ
                case 0x96: _MCSJumpIf(cpu,cpu->a != 0);taken = 2;break;                       // JNZ
                case 0xB6: _MCSJumpIf(cpu,(cpu->psw & MCS48_PSW_F0) != 0);taken = 2;break;     // JF0
                case 0x76: _MCSJumpIf(cpu,cpu->f1);taken = 2;break;                           // JF1
                case 0x36: _MCSJumpIf(cpu,_MCSTest(cpu,0));taken = 2;break;                   // JT0
                case 0x26: _MCSJumpIf(cpu,!_MCSTest(cpu,0));taken = 2;break;                  // JNT0
                case 0x56: _MCSJumpIf(cpu,_MCSTest(cpu,1));taken = 2;break;                   // JT1
                case 0x46: _MCSJumpIf(cpu,!_MCSTest(cpu,1));taken = 2;break;                  // JNT1
                case 0x16: {                                                        // JTF : timer flag, which it clears
                    bool flag = cpu->timerFlag;
                    cpu->timerFlag = false;
                    _MCSJumpIf(cpu,flag);
                    taken = 2;
                    break;
                }
                case 0x86:                                                          // 8048 : JNI (INT low) ;
                    _MCSJumpIf(cpu,upi ? ((cpu->status & MCS48_STS_OBF) != 0)      // UPI-41 : JOBF
                                       : _MCSTest(cpu,2));
                    taken = 2;
                    break;
                case 0xD6:                                                          // UPI-41 : JNIBF (8048 : none)
                    _MCSJumpIf(cpu,(cpu->status & MCS48_STS_IBF) == 0);
                    taken = 2;
                    break;

                // -------------------------------------------------------------------
                //      The timer / counter, and the interrupts.
                // -------------------------------------------------------------------
                case 0x42: cpu->a = cpu->timer;break;                               // MOV A,T
                case 0x62: cpu->timer = cpu->a;break;                               // MOV T,A
                case 0x55:                                                          // STRT T : count every 32 cycles
                    cpu->timerRunning = true;cpu->counterRunning = false;
                    cpu->prescale = 0;
                    break;
                case 0x45:                                                          // STRT CNT : count T1's falls
                    cpu->counterRunning = true;cpu->timerRunning = false;
                    cpu->lastT1 = _MCSTest(cpu,1);
                    break;
                case 0x65: cpu->timerRunning = cpu->counterRunning = false;break;   // STOP TCNT
                case 0x25: cpu->timerEnabled = true;break;                          // EN TCNTI
                case 0x35:                                                          // DIS TCNTI : and forget one waiting
                    cpu->timerEnabled = false;
                    cpu->timerPending = false;
                    break;
                case 0x05: cpu->externalEnabled = true;break;                       // EN I
                case 0x15: cpu->externalEnabled = false;break;                      // DIS I

                // -------------------------------------------------------------------
                //      Ports.
                // -------------------------------------------------------------------
                case 0x09: case 0x0A:                                               // IN A,P1 / P2
                    cpu->a = _MCSPortRead(cpu,op & 3);
                    taken = 2;
                    break;
                case 0x39: case 0x3A:                                               // OUTL P1 / P2,A
                    cpu->latch[op & 3] = cpu->a;
                    _MCSPortChanged(cpu,op & 3);
                    taken = 2;
                    break;
                case 0x89: case 0x8A:                                               // ORL P1 / P2,#
                    cpu->latch[op & 3] |= _MCSFetch(cpu);
                    _MCSPortChanged(cpu,op & 3);
                    taken = 2;
                    break;
                case 0x99: case 0x9A:                                               // ANL P1 / P2,#
                    cpu->latch[op & 3] &= _MCSFetch(cpu);
                    _MCSPortChanged(cpu,op & 3);
                    taken = 2;
                    break;
                case 0x0C: case 0x0D: case 0x0E: case 0x0F:                         // MOVD A,P4-P7 : an 8243 expander,
                    cpu->a = ((cpu->readPort != NULL) ? cpu->readPort(cpu,4 + (op & 3)) : 0xFF) & 0x0F;
                    taken = 2;                                                      // which the Mindset hasn't (reads
                    break;                                                          // what the machine gives).
                case 0x3C: case 0x3D: case 0x3E: case 0x3F:                         // MOVD P4-P7,A
                case 0x8C: case 0x8D: case 0x8E: case 0x8F:                         // ORLD P4-P7,A
                case 0x9C: case 0x9D: case 0x9E: case 0x9F:                         // ANLD P4-P7,A
                    if (cpu->writePort != NULL) cpu->writePort(cpu,4 + (op & 3),cpu->a & 0x0F);
                    taken = 2;
                    break;

                // -------------------------------------------------------------------
                //      The 8048's BUS and external memory, or in their place the
                //      UPI-41's host interface.
                // -------------------------------------------------------------------
                case 0x02:                                                          // 8048 : OUTL BUS,A
                    if (upi) {                                                      // UPI-41 : OUT DBB,A, setting OBF
                        cpu->dbbOut = cpu->a;
                        cpu->status |= MCS48_STS_OBF;
                        if (cpu->flagsEnabled) _MCSPortChanged(cpu,MCS48_PORT_P2);
                    } else {
                        cpu->latch[MCS48_PORT_BUS] = cpu->a;
                        _MCSPortChanged(cpu,MCS48_PORT_BUS);
                        taken = 2;
                    }
                    break;
                case 0x22:                                                          // UPI-41 : IN A,DBB, clearing IBF
                    if (upi) {
                        cpu->a = cpu->dbbIn;
                        cpu->status &= ~MCS48_STS_IBF;
                        if (cpu->flagsEnabled) _MCSPortChanged(cpu,MCS48_PORT_P2);
                    }
                    break;
                case 0x08:                                                          // 8048 : INS A,BUS
                    if (!upi) cpu->a = _MCSPortRead(cpu,MCS48_PORT_BUS);
                    taken = 2;
                    break;
                case 0x88: case 0x98:                                               // 8048 : ORL / ANL BUS,#
                    if (!upi) {
                        uint8_t d = _MCSFetch(cpu);
                        if (op == 0x88) cpu->latch[MCS48_PORT_BUS] |= d; else cpu->latch[MCS48_PORT_BUS] &= d;
                        _MCSPortChanged(cpu,MCS48_PORT_BUS);
                    }
                    taken = 2;
                    break;
                case 0x80: case 0x81:                                               // 8048 : MOVX A,@Ri (external RAM :
                    if (!upi) cpu->a = 0xFF;                                        // none on the Mindset's keyboard)
                    taken = 2;
                    break;
                case 0x90: case 0x91:                                               // 8048 : MOVX @Ri,A (none, again)
                    if (upi && op == 0x90) {                                        // UPI-41 : MOV STS,A, the status
                        cpu->status = (cpu->status & 0x0F) | (cpu->a & 0xF0);       // register's top four bits.
                    } else {
                        taken = 2;
                    }
                    break;
                case 0xE5:                                                          // 8048 : SEL MB0 ;
                    if (upi) cpu->dmaEnabled = true; else cpu->memoryBank = false;  // UPI-41 : EN DMA
                    break;
                case 0xF5:                                                          // 8048 : SEL MB1 ;
                    if (upi) {                                                      // UPI-41 : EN FLAGS
                        cpu->flagsEnabled = true;
                        _MCSPortChanged(cpu,MCS48_PORT_P2);
                    } else {
                        cpu->memoryBank = true;
                    }
                    break;
                case 0x75:                                                          // 8048 : ENT0 CLK (the clock out on
                    break;                                                          // T0) : nothing to do.

                case 0x00:                                                          // NOP
                default:                                                            // (The undefined opcodes do nothing.)
                    break;
            }
        }
        _MCSTimerAdvance(cpu,taken);
        cpu->totalCycles += taken;
        left -= taken;
    }
    return cycles - left;
}
