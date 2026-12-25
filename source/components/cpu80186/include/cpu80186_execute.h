// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      cpu80186_execute.h
//      Purpose :   Intel 80186 CPU emulation : the instructions.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
//      Written from Intel's descriptions of the 8086 and 80186 (the iAPX 86/88, 186/188
//      User's Manual and the 80186 data sheet) : no code is taken from any other emulator.
//
// *******************************************************************************************
// *******************************************************************************************
//
//      This is the emulator itself. It is included by ONE C file of the machine, after
//      defining how memory and I/O are reached, so the accesses are compiled inline :
//
//          #define CPU86_READ8(address)         ...  (20 bit address, gives uint8_t)
//          #define CPU86_WRITE8(address,data)   ...  (20 bit address, uint8_t data)
//          #define CPU86_IN8(port)              ...  (16 bit port, gives uint8_t)
//          #define CPU86_OUT8(port,data)        ...  (16 bit port, uint8_t data)
//          #define CPU86_INTA()                 ...  (gives the type, 0-255, of the interrupt
//                                                     INTR is asking for : the interrupt
//                                                     acknowledge cycle)
//          #include "cpu80186_execute.h"
//
//      Optionally :
//
//      CPU86_FETCH8(address) reads the bytes of the instructions themselves. It defaults to
//      CPU86_READ8 ; if code never runs from I/O it can be a plain read of memory.
//
//      CPU86_IN16(port) and CPU86_OUT16(port,data) are word I/O (IN AX / OUT AX, INSW,
//      OUTSW). They default to two byte accesses, port then port+1 ; a machine whose
//      devices are 16 bits wide defines them.
//
//      This defines CPU86Reset() and CPU86Execute(), declared in cpu80186.h, and
//      CPU86CyclesNow() for the file that includes it. The macros may call CPU86SetINTR(),
//      CPU86NMI() and CPU86StopExecution(), and read the CPU's state (cpu86), which is kept
//      up to date while it runs.
//
//      Differences from the 8086 that the 80186 has, and which are done here :
//
//      -   New instructions : PUSH immediate, PUSHA, POPA, IMUL by an immediate, shifts and
//          rotates by an immediate, INS, OUTS, ENTER, LEAVE and BOUND.
//      -   Shift and rotate counts are masked to 5 bits (0-31).
//      -   Undefined opcodes raise interrupt 6 (the 8086 did something, or nothing).
//      -   The ESC trap pushes the address of the instruction that caused it. (A divide error,
//          an undefined opcode and BOUND push the address of the next one, as the 8086 does :
//          the 80C186EB manual, page 2-43, "faults" and "traps". It is the 80286 that changed.)
//      -   IDIV can give the most negative quotient (-128, -32768) without a divide error.
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once
#include "cpu80186.h"

#ifndef CPU86_READ8
#error "Define CPU86_READ8(address) before including cpu80186_execute.h"
#endif
#ifndef CPU86_WRITE8
#error "Define CPU86_WRITE8(address,data) before including cpu80186_execute.h"
#endif
#ifndef CPU86_IN8
#error "Define CPU86_IN8(port) before including cpu80186_execute.h"
#endif
#ifndef CPU86_OUT8
#error "Define CPU86_OUT8(port,data) before including cpu80186_execute.h"
#endif
#ifndef CPU86_INTA
#error "Define CPU86_INTA() (the type of the interrupt INTR asks for) before including cpu80186_execute.h"
#endif
#ifndef CPU86_FETCH8
#define CPU86_FETCH8(address)   CPU86_READ8(address)
#endif
//
//      CPU86_UNDEFINED(opcode) is optional : an opcode the 80186 hasn't got, offered to the
//      machine, which may use one as a trap. It gives the cycles taken, or -1 if it is not the
//      machine's (it is then interrupt 6, as ever). CS:IP is after the opcode.
//
#ifndef CPU86_UNDEFINED
#define CPU86_UNDEFINED(opcode) (-1)
#endif
#ifndef CPU86_IN16
#define CPU86_IN16(port)        ((uint16_t)(CPU86_IN8(port) | (CPU86_IN8((uint16_t)((port)+1)) << 8)))
#endif
#ifndef CPU86_OUT16
#define CPU86_OUT16(port,data)  { CPU86_OUT8((port),(uint8_t)(data)); CPU86_OUT8((uint16_t)((port)+1),(uint8_t)((data) >> 8)); }
#endif

// *******************************************************************************************
//
//                              Registers, by name and by number
//
// *******************************************************************************************

#define _AX     cpu86.r.w[CPU86_AX]
#define _CX     cpu86.r.w[CPU86_CX]
#define _DX     cpu86.r.w[CPU86_DX]
#define _BX     cpu86.r.w[CPU86_BX]
#define _SP     cpu86.r.w[CPU86_SP]
#define _BP     cpu86.r.w[CPU86_BP]
#define _SI     cpu86.r.w[CPU86_SI]
#define _DI     cpu86.r.w[CPU86_DI]
#define _AL     cpu86.r.b[0]                                                        // The low byte of AX,
#define _AH     cpu86.r.b[1]                                                        // and the high byte.
#define _ES     cpu86.seg[CPU86_ES]
#define _CS     cpu86.seg[CPU86_CS]
#define _SS     cpu86.seg[CPU86_SS]
#define _DS     cpu86.seg[CPU86_DS]
#define _IP     cpu86.ip
#define _FLAGS  cpu86.flags
//
//      The byte register numbered n (0-7 : AL CL DL BL AH CH DH BH). 0-3 are the low bytes
//      of AX CX DX BX, 4-7 their high bytes ; in memory, word n is bytes 2n (low) and
//      2n+1 (high).
//
#define _REG8(n)    cpu86.r.b[(((n) & 3) << 1) | (((n) >> 2) & 1)]
#define _REG16(n)   cpu86.r.w[(n) & 7]
//
//      Test, set and clear one flag.
//
#define _FLAG(f)            ((_FLAGS & (f)) != 0)
#define _SETFLAG(f,on)      { if (on) _FLAGS |= (f); else _FLAGS &= ~(f); }

// *******************************************************************************************
//
//                  The state of the instruction being run (decoding it)
//
// *******************************************************************************************

static uint16_t _cpuStartIP;                                                        // Where it starts (its first prefix) :
                                                                                    // where a fault, or a REP that is
                                                                                    // interrupted, starts again.
static int _cpuSegOverride;                                                         // A segment prefix's segment, -1 if none.
static int _cpuRep;                                                                 // REP prefix : 0 none, 0xF2 REPNE, 0xF3 REP/REPE.
static int _cpuCycles;                                                              // Cycles left to run in this call,
static int _cpuAskedFor;                                                            // of these. (Both 0 between calls.)

static uint8_t _cpuMod,_cpuReg,_cpuRM;                                              // The ModR/M byte, in its three fields.
static uint16_t _cpuEASeg,_cpuEAOff;                                                // Its memory operand (when mod is not 3) :
                                                                                    // the segment's value, and the offset.

static uint8_t _cpuParity[256];                                                     // PF for each low byte (set by CPU86Reset)

// *******************************************************************************************
//
//                                      Memory and stack
//
// *******************************************************************************************

/**
 * @brief      Read a byte from segment:offset.
 */
static inline uint8_t _CPURead8(uint16_t seg,uint16_t off) {
    return CPU86_READ8((((uint32_t)seg << 4) + off) & 0xFFFFF);
}

/**
 * @brief      Read a word from segment:offset, low byte first. A word at offset FFFF has
 *             its high byte at offset 0 of the same segment (the offset wraps round).
 */
static inline uint16_t _CPURead16(uint16_t seg,uint16_t off) {
    uint16_t low = _CPURead8(seg,off);
    return low | (_CPURead8(seg,(uint16_t)(off + 1)) << 8);
}

/**
 * @brief      Write a byte to segment:offset.
 */
static inline void _CPUWrite8(uint16_t seg,uint16_t off,uint8_t data) {
    CPU86_WRITE8((((uint32_t)seg << 4) + off) & 0xFFFFF,data);
}

/**
 * @brief      Write a word to segment:offset, low byte first (wrapping as _CPURead16 does).
 */
static inline void _CPUWrite16(uint16_t seg,uint16_t off,uint16_t data) {
    _CPUWrite8(seg,off,(uint8_t)data);
    _CPUWrite8(seg,(uint16_t)(off + 1),(uint8_t)(data >> 8));
}

/**
 * @brief      Fetch the next byte of the instruction, at CS:IP, and step IP past it.
 */
static inline uint8_t _CPUFetch8(void) {
    uint8_t b = CPU86_FETCH8((((uint32_t)_CS << 4) + _IP) & 0xFFFFF);
    _IP++;
    return b;
}

/**
 * @brief      Fetch the next word of the instruction (low byte first).
 */
static inline uint16_t _CPUFetch16(void) {
    uint16_t low = _CPUFetch8();
    return low | (_CPUFetch8() << 8);
}

/**
 * @brief      Push a word : SP goes down by 2, then the word is written at SS:SP.
 */
static inline void _CPUPush(uint16_t data) {
    _SP -= 2;
    _CPUWrite16(_SS,_SP,data);
}

/**
 * @brief      Pop a word : read at SS:SP, then SP goes up by 2.
 */
static inline uint16_t _CPUPop(void) {
    uint16_t data = _CPURead16(_SS,_SP);
    _SP += 2;
    return data;
}

/**
 * @brief      The segment a memory operand uses : the prefix's, if there is one, else the
 *             one given (DS, or SS for addresses made from BP).
 */
static inline uint16_t _CPUSegment(int defaultSeg) {
    return cpu86.seg[(_cpuSegOverride >= 0) ? _cpuSegOverride : defaultSeg];
}

// *******************************************************************************************
//
//                                  The ModR/M byte and its operand
//
// *******************************************************************************************

/**
 * @brief      Fetch and decode a ModR/M byte, and any displacement after it. mod (bits
 *             7-6) says what rm (bits 2-0) is : 3, a register ; 0, a memory address made
 *             from registers (or, with rm 6, a 16 bit address on its own) ; 1, the same plus
 *             a signed byte ; 2, the same plus a word. reg (bits 5-3) is a register, or an
 *             extension of the opcode. For a memory operand, _cpuEASeg:_cpuEAOff is set.
 */
static inline void _CPUDecodeModRM(void) {
    uint8_t m = _CPUFetch8();
    _cpuMod = m >> 6;_cpuReg = (m >> 3) & 7;_cpuRM = m & 7;
    if (_cpuMod == 3) return;                                                       // A register : nothing more.

    uint16_t off;
    int seg = CPU86_DS;                                                             // DS, unless made from BP.
    switch (_cpuRM) {
        case 0: off = _BX + _SI;break;                                              // [BX+SI]
        case 1: off = _BX + _DI;break;                                              // [BX+DI]
        case 2: off = _BP + _SI;seg = CPU86_SS;break;                               // [BP+SI]
        case 3: off = _BP + _DI;seg = CPU86_SS;break;                               // [BP+DI]
        case 4: off = _SI;break;                                                    // [SI]
        case 5: off = _DI;break;                                                    // [DI]
        case 6:
            if (_cpuMod == 0) {                                                     // [address] : a word on its own,
                off = _CPUFetch16();                                                // in DS.
            } else {
                off = _BP;seg = CPU86_SS;                                           // [BP+disp]
            }
            break;
        default: off = _BX;break;                                                   // [BX]
    }
    if (_cpuMod == 1) {                                                             // + a signed byte
        off += (int8_t)_CPUFetch8();
    } else if (_cpuMod == 2) {                                                      // + a word
        off += _CPUFetch16();
    }
    _cpuEAOff = off;
    _cpuEASeg = _CPUSegment(seg);
}

/**
 * @brief      Read the byte operand rm gives (a byte register, or memory).
 */
static inline uint8_t _CPUGetRM8(void) {
    return (_cpuMod == 3) ? _REG8(_cpuRM) : _CPURead8(_cpuEASeg,_cpuEAOff);
}

/**
 * @brief      Read the word operand rm gives (a word register, or memory).
 */
static inline uint16_t _CPUGetRM16(void) {
    return (_cpuMod == 3) ? _REG16(_cpuRM) : _CPURead16(_cpuEASeg,_cpuEAOff);
}

/**
 * @brief      Write the byte operand rm gives.
 */
static inline void _CPUSetRM8(uint8_t data) {
    if (_cpuMod == 3) {
        _REG8(_cpuRM) = data;
    } else {
        _CPUWrite8(_cpuEASeg,_cpuEAOff,data);
    }
}

/**
 * @brief      Write the word operand rm gives.
 */
static inline void _CPUSetRM16(uint16_t data) {
    if (_cpuMod == 3) {
        _REG16(_cpuRM) = data;
    } else {
        _CPUWrite16(_cpuEASeg,_cpuEAOff,data);
    }
}

//
//      Cycles for an instruction that takes r with a register operand, m with memory.
//
#define _CY(r,m)    ((_cpuMod == 3) ? (r) : (m))

// *******************************************************************************************
//
//                                          Flags
//
// *******************************************************************************************

/**
 * @brief      Set SF, ZF and PF from a result.
 *
 * @param[in]  result  The result (only its low 8 or 16 bits are looked at)
 * @param[in]  word    true for a 16 bit result.
 */
static inline void _CPUSetSZP(uint32_t result,bool word) {
    uint32_t sign = word ? 0x8000 : 0x80;
    uint32_t mask = word ? 0xFFFF : 0xFF;
    _FLAGS &= ~(CPU86_F_SF | CPU86_F_ZF | CPU86_F_PF);
    if (result & sign) _FLAGS |= CPU86_F_SF;
    if ((result & mask) == 0) _FLAGS |= CPU86_F_ZF;
    if (_cpuParity[result & 0xFF]) _FLAGS |= CPU86_F_PF;                            // Parity is of the low byte only.
}

/**
 * @brief      The eight arithmetic and logic operations (their number is bits 5-3 of opcodes
 *             00-3F, and the reg field of 80-83) : 0 ADD, 1 OR, 2 ADC, 3 SBB, 4 AND, 5 SUB,
 *             6 XOR, 7 CMP. All the flags but TF, IF and DF are set.
 *
 * @param[in]  op    The operation, 0-7
 * @param[in]  a     The destination operand
 * @param[in]  b     The source operand
 * @param[in]  word  true for 16 bits, false for 8.
 *
 * @return     The result (for CMP, which writes nothing, the result of SUB).
 */
static inline uint32_t _CPUALU(int op,uint32_t a,uint32_t b,bool word) {
    uint32_t mask = word ? 0xFFFF : 0xFF;
    uint32_t sign = word ? 0x8000 : 0x80;
    uint32_t r;
    uint32_t carry = _FLAG(CPU86_F_CF) ? 1 : 0;
    switch (op) {
        case 0:                                                                     // ADD
        case 2:                                                                     // ADC : ADD, with the carry
            if (op == 0) carry = 0;
            r = a + b + carry;
            _SETFLAG(CPU86_F_CF,r > mask);                                          // Carry out of the top bit.
            _SETFLAG(CPU86_F_OF,((a ^ r) & (b ^ r) & sign) != 0);                   // Both operands' sign unlike the result's.
            _SETFLAG(CPU86_F_AF,((a ^ b ^ r) & 0x10) != 0);                         // Carry out of bit 3.
            break;
        case 3:                                                                     // SBB : SUB, less the carry
        case 5:                                                                     // SUB
        case 7:                                                                     // CMP
            if (op != 3) carry = 0;
            r = a - b - carry;
            _SETFLAG(CPU86_F_CF,b + carry > a);                                     // A borrow.
            _SETFLAG(CPU86_F_OF,((a ^ b) & (a ^ r) & sign) != 0);                   // Signs unlike, result's unlike a's.
            _SETFLAG(CPU86_F_AF,((a ^ b ^ r) & 0x10) != 0);                         // Borrow from bit 4.
            break;
        default:                                                                    // OR, AND, XOR
            r = (op == 1) ? (a | b) : (op == 4) ? (a & b) : (a ^ b);
            _FLAGS &= ~(CPU86_F_CF | CPU86_F_OF | CPU86_F_AF);                      // Carry and overflow cleared (AF is
            break;                                                                  // undefined : cleared).
    }
    r &= mask;
    _CPUSetSZP(r,word);
    return r;
}

/**
 * @brief      INC and DEC : as ADD and SUB of 1, but the carry is not changed.
 *
 * @param[in]  a     The operand
 * @param[in]  dec   true for DEC, false for INC
 * @param[in]  word  true for 16 bits.
 *
 * @return     The result.
 */
static inline uint32_t _CPUIncDec(uint32_t a,bool dec,bool word) {
    uint16_t saveCarry = _FLAGS & CPU86_F_CF;
    uint32_t r = _CPUALU(dec ? 5 : 0,a,1,word);
    _FLAGS = (_FLAGS & ~CPU86_F_CF) | saveCarry;
    return r;
}

/**
 * @brief      The shifts and rotates (their number is the reg field of C0, C1, D0-D3) :
 *             0 ROL, 1 ROR, 2 RCL, 3 RCR, 4 SHL, 5 SHR, 6 SHL (an undocumented second
 *             encoding of it), 7 SAR. The count is masked to 5 bits (an 80186 change) ; a
 *             count of 0 changes nothing, flags included.
 *
 *             OF is only defined for a count of 1 ; it is set here from the last step, as
 *             for 1. Rotates change only CF and OF ; shifts set SF ZF PF too (AF is
 *             undefined, and left as it was).
 *
 * @param[in]  op     The operation, 0-7
 * @param[in]  value  The operand
 * @param[in]  count  The count (before masking)
 * @param[in]  word   true for 16 bits.
 *
 * @return     The result.
 */
static inline uint32_t _CPUShift(int op,uint32_t value,uint32_t count,bool word) {
    uint32_t sign = word ? 0x8000 : 0x80;
    uint32_t mask = word ? 0xFFFF : 0xFF;
    count &= 0x1F;
    if (count == 0) return value;                                                   // Nothing at all.
    uint32_t cf = _FLAG(CPU86_F_CF) ? 1 : 0;
    uint32_t of = 0;
    for (uint32_t i = 0;i < count;i++) {                                            // A bit at a time : the counts are small,
        switch (op) {                                                               // and RCL / RCR go through CF.
            case 0:                                                                 // ROL : top bit to the bottom, and to CF.
                cf = (value & sign) ? 1 : 0;
                value = ((value << 1) | cf) & mask;
                of = ((value & sign) ? 1 : 0) ^ cf;
                break;
            case 1:                                                                 // ROR : bottom bit to the top, and to CF.
                cf = value & 1;
                value = (value >> 1) | (cf ? sign : 0);
                of = ((value ^ (value << 1)) & sign) ? 1 : 0;                       // Top two bits unlike.
                break;
            case 2: {                                                               // RCL : through CF.
                uint32_t top = (value & sign) ? 1 : 0;
                value = ((value << 1) | cf) & mask;
                cf = top;
                of = ((value & sign) ? 1 : 0) ^ cf;
                break;
            }
            case 3: {                                                               // RCR : through CF.
                of = ((value & sign) ? 1 : 0) ^ cf;                                 // (Before the rotate.)
                uint32_t bottom = value & 1;
                value = (value >> 1) | (cf ? sign : 0);
                cf = bottom;
                break;
            }
            case 4:                                                                 // SHL / SAL
            case 6:
                cf = (value & sign) ? 1 : 0;
                value = (value << 1) & mask;
                of = ((value & sign) ? 1 : 0) ^ cf;
                break;
            case 5:                                                                 // SHR : 0 into the top bit.
                of = (value & sign) ? 1 : 0;                                        // (The top bit before.)
                cf = value & 1;
                value >>= 1;
                break;
            default:                                                                // SAR : the sign kept.
                cf = value & 1;
                value = (value >> 1) | (value & sign);
                of = 0;
                break;
        }
    }
    _SETFLAG(CPU86_F_CF,cf);
    _SETFLAG(CPU86_F_OF,of);
    if (op >= 4) _CPUSetSZP(value,word);                                            // Shifts set SF ZF PF ; rotates don't.
    return value;
}

// *******************************************************************************************
//
//                                          Interrupts
//
// *******************************************************************************************

/**
 * @brief      Take an interrupt : push the flags, CS and IP, clear IF and TF, and go to the
 *             address in the vector table (4 bytes for each type, at 0000:type*4, offset
 *             first). IP pushed is wherever IP is now : the caller sets it first.
 *
 * @param[in]  type  The interrupt type, 0-255.
 */
static void _CPUInterrupt(uint8_t type) {
    _CPUPush(_FLAGS);
    _FLAGS &= ~(CPU86_F_IF | CPU86_F_TF);
    _CPUPush(_CS);
    _CPUPush(_IP);
    _IP = _CPURead16(0,type * 4);
    _CS = _CPURead16(0,type * 4 + 2);
    cpu86.halted = false;
}

/**
 * @brief      A trap : an interrupt raised by an instruction, which returns to the one after
 *             it (the 80186's divide error, undefined opcode and BOUND). DOS 2.11 relies on
 *             this : its clock driver's DIV overflows for any date from 2005 on, the BIOS's
 *             handler is only an IRET, and returning to the DIV would repeat it for ever.
 *
 * @param[in]  type  The interrupt type.
 */
static void _CPUTrap(uint8_t type) {
    _CPUInterrupt(type);
    _cpuCycles -= 45;                                                               // About what INT takes.
}

/**
 * @brief      A fault : an interrupt raised by an instruction, which returns to the start
 *             of that instruction (the 80186's ESC trap, so it can be emulated). Any
 *             segment prefixes are run again too.
 *
 * @param[in]  type  The interrupt type.
 */
static void _CPUFault(uint8_t type) {
    _IP = _cpuStartIP;
    _CPUInterrupt(type);
    _cpuCycles -= 45;                                                               // About what INT takes.
}

// *******************************************************************************************
//
//                                  Multiply, divide, decimal
//
// *******************************************************************************************

/**
 * @brief      Group 3 (F6, F7) : TEST with an immediate, NOT, NEG, MUL, IMUL, DIV, IDIV, on
 *             the operand rm gives (the ModR/M has been decoded).
 *
 * @param[in]  word  true for F7 (16 bits), false for F6 (8).
 */
static void _CPUGroup3(bool word) {
    switch (_cpuReg) {
        case 0:                                                                     // TEST rm,imm
        case 1: {                                                                   // (1 is an undocumented second encoding)
            uint32_t a = word ? _CPUGetRM16() : _CPUGetRM8();
            uint32_t b = word ? _CPUFetch16() : _CPUFetch8();
            _CPUALU(4,a,b,word);                                                    // AND, result thrown away.
            _cpuCycles -= _CY(4,10);
            break;
        }
        case 2:                                                                     // NOT : no flags changed.
            if (word) _CPUSetRM16(~_CPUGetRM16()); else _CPUSetRM8(~_CPUGetRM8());
            _cpuCycles -= _CY(3,10);
            break;
        case 3: {                                                                   // NEG : 0 - operand, CF set unless 0.
            uint32_t a = word ? _CPUGetRM16() : _CPUGetRM8();
            uint32_t r = _CPUALU(5,0,a,word);
            if (word) _CPUSetRM16(r); else _CPUSetRM8(r);
            _cpuCycles -= _CY(3,10);
            break;
        }
        case 4: {                                                                   // MUL : unsigned.
            if (word) {                                                             // DX:AX = AX * rm16
                uint32_t r = (uint32_t)_AX * _CPUGetRM16();
                _AX = (uint16_t)r;_DX = (uint16_t)(r >> 16);
                _SETFLAG(CPU86_F_CF | CPU86_F_OF,_DX != 0);                         // Set if the top half is used.
                _cpuCycles -= _CY(36,42);
            } else {                                                                // AX = AL * rm8
                _AX = (uint16_t)_AL * _CPUGetRM8();
                _SETFLAG(CPU86_F_CF | CPU86_F_OF,_AH != 0);
                _cpuCycles -= _CY(27,33);
            }
            _SETFLAG(CPU86_F_ZF,word ? (_AX == 0 && _DX == 0) : (_AX == 0));        // (Undefined : as the result.)
            break;
        }
        case 5: {                                                                   // IMUL : signed.
            if (word) {                                                             // DX:AX = AX * rm16
                int32_t r = (int32_t)(int16_t)_AX * (int16_t)_CPUGetRM16();
                _AX = (uint16_t)r;_DX = (uint16_t)((uint32_t)r >> 16);
                _SETFLAG(CPU86_F_CF | CPU86_F_OF,r != (int16_t)r);                  // Set unless the result fits in AX.
                _cpuCycles -= _CY(36,42);
            } else {                                                                // AX = AL * rm8
                int16_t r = (int16_t)(int8_t)_AL * (int8_t)_CPUGetRM8();
                _AX = (uint16_t)r;
                _SETFLAG(CPU86_F_CF | CPU86_F_OF,r != (int8_t)r);
                _cpuCycles -= _CY(26,32);
            }
            break;
        }
        case 6: {                                                                   // DIV : unsigned.
            if (word) {                                                             // AX = DX:AX / rm16, DX = remainder
                uint32_t divisor = _CPUGetRM16();
                uint32_t dividend = ((uint32_t)_DX << 16) | _AX;
                if (divisor == 0 || dividend / divisor > 0xFFFF) {                  // Too big, or by 0 : divide error.
                    _CPUTrap(CPU86_INT_DIVIDE);
                    return;
                }
                _AX = (uint16_t)(dividend / divisor);_DX = (uint16_t)(dividend % divisor);
                _cpuCycles -= _CY(38,44);
            } else {                                                                // AL = AX / rm8, AH = remainder
                uint32_t divisor = _CPUGetRM8();
                uint32_t dividend = _AX;
                if (divisor == 0 || dividend / divisor > 0xFF) {
                    _CPUTrap(CPU86_INT_DIVIDE);
                    return;
                }
                _AL = (uint8_t)(dividend / divisor);_AH = (uint8_t)(dividend % divisor);
                _cpuCycles -= _CY(29,35);
            }
            break;
        }
        default: {                                                                  // IDIV : signed, rounding to 0, the
            if (word) {                                                             // remainder the dividend's sign.
                int64_t divisor = (int16_t)_CPUGetRM16();
                int64_t dividend = (int32_t)(((uint32_t)_DX << 16) | _AX);
                if (divisor == 0) { _CPUTrap(CPU86_INT_DIVIDE);return; }
                int64_t q = dividend / divisor;                                     // (64 bits : -2^31 / -1 can't overflow.)
                if (q > 32767 || q < -32768) {                                      // -32768 is allowed on the 80186.
                    _CPUTrap(CPU86_INT_DIVIDE);
                    return;
                }
                _AX = (uint16_t)q;_DX = (uint16_t)(dividend % divisor);
                _cpuCycles -= _CY(57,63);
            } else {
                int32_t divisor = (int8_t)_CPUGetRM8();
                int32_t dividend = (int16_t)_AX;
                if (divisor == 0) { _CPUTrap(CPU86_INT_DIVIDE);return; }
                int32_t q = dividend / divisor;
                if (q > 127 || q < -128) {                                          // -128 is allowed on the 80186.
                    _CPUTrap(CPU86_INT_DIVIDE);
                    return;
                }
                _AL = (uint8_t)q;_AH = (uint8_t)(dividend % divisor);
                _cpuCycles -= _CY(48,54);
            }
            break;
        }
    }
}

/**
 * @brief      DAA and DAS : correct AL after adding (or subtracting) two packed BCD bytes,
 *             as Intel's description of them does it.
 *
 * @param[in]  subtract  true for DAS, false for DAA.
 */
static void _CPUDecimalAdjust(bool subtract) {
    uint8_t oldAL = _AL;
    bool oldCF = _FLAG(CPU86_F_CF);
    _FLAGS &= ~CPU86_F_CF;
    if ((_AL & 0x0F) > 9 || _FLAG(CPU86_F_AF)) {                                    // Low digit out of range : correct it.
        uint32_t r = subtract ? (uint32_t)_AL - 6 : (uint32_t)_AL + 6;
        _AL = (uint8_t)r;
        _SETFLAG(CPU86_F_CF,oldCF || r > 0xFF);                                     // (A carry or borrow from it.)
        _FLAGS |= CPU86_F_AF;
    } else {
        _FLAGS &= ~CPU86_F_AF;
    }
    if (oldAL > 0x99 || oldCF) {                                                    // High digit out of range : correct it.
        _AL = subtract ? _AL - 0x60 : _AL + 0x60;
        _FLAGS |= CPU86_F_CF;
    } else {
        _FLAGS &= ~CPU86_F_CF;
    }
    _CPUSetSZP(_AL,false);
}

/**
 * @brief      AAA and AAS : correct AL (and AH) after adding (or subtracting) two unpacked
 *             BCD digits.
 *
 * @param[in]  subtract  true for AAS, false for AAA.
 */
static void _CPUAsciiAdjust(bool subtract) {
    if ((_AL & 0x0F) > 9 || _FLAG(CPU86_F_AF)) {                                    // Digit out of range : correct it, and
        _AL = subtract ? _AL - 6 : _AL + 6;                                         // carry into (or borrow from) AH.
        _AH = subtract ? _AH - 1 : _AH + 1;
        _FLAGS |= CPU86_F_AF | CPU86_F_CF;
    } else {
        _FLAGS &= ~(CPU86_F_AF | CPU86_F_CF);
    }
    _AL &= 0x0F;                                                                    // Only the digit is kept.
}

// *******************************************************************************************
//
//                                      String instructions
//
// *******************************************************************************************

//
//      The string instructions : the opcode's low bit is the size (0 byte, 1 word).
//
#define _STR_MOVS   (0)                                                             // [ES:DI] = [seg:SI]
#define _STR_CMPS   (1)                                                             // compare [seg:SI] with [ES:DI]
#define _STR_STOS   (2)                                                             // [ES:DI] = AL / AX
#define _STR_LODS   (3)                                                             // AL / AX = [seg:SI]
#define _STR_SCAS   (4)                                                             // compare AL / AX with [ES:DI]
#define _STR_INS    (5)                                                             // [ES:DI] = port DX (80186)
#define _STR_OUTS   (6)                                                             // port DX = [seg:SI] (80186)

/**
 * @brief      Run a string instruction, once or (with a REP prefix) CX times. SI and DI step
 *             by the size, up if DF is clear, down if set. The source is DS:SI (or the
 *             prefix's segment), the destination always ES:DI.
 *
 *             With REP, the CPU can be interrupted between steps : if the cycles run out or
 *             an interrupt is waiting, with CX not yet 0, IP is put back to the start of
 *             the instruction (its prefixes too), so it carries on when it is run again.
 *             CMPS and SCAS also stop when ZF is not as the prefix asks (REPE : equal,
 *             REPNE : not equal).
 *
 * @param[in]  kind   _STR_xxx
 * @param[in]  word   true for words, false for bytes
 * @param[in]  first  Cycles for the first step (or the only one, without REP)
 * @param[in]  each   Cycles for each step after, with REP
 */
static void _CPUString(int kind,bool word,int first,int each) {
    int step = word ? 2 : 1;
    if (_FLAG(CPU86_F_DF)) step = -step;                                            // Down, if DF.
    uint16_t srcSeg = _CPUSegment(CPU86_DS);
    if (_cpuRep != 0 && _CX == 0) {                                                 // REP with CX 0 : nothing at all.
        _cpuCycles -= first;
        return;
    }
    bool repeat = (_cpuRep != 0);
    _cpuCycles -= repeat ? first - each : first;                                    // The setting up, then each step below.
    for (;;) {
        uint32_t a,b;
        switch (kind) {
            case _STR_MOVS:
                if (word) _CPUWrite16(_ES,_DI,_CPURead16(srcSeg,_SI)); else _CPUWrite8(_ES,_DI,_CPURead8(srcSeg,_SI));
                _SI += step;_DI += step;
                break;
            case _STR_CMPS:                                                         // Flags of [seg:SI] - [ES:DI]
                a = word ? _CPURead16(srcSeg,_SI) : _CPURead8(srcSeg,_SI);
                b = word ? _CPURead16(_ES,_DI) : _CPURead8(_ES,_DI);
                _CPUALU(7,a,b,word);
                _SI += step;_DI += step;
                break;
            case _STR_STOS:
                if (word) _CPUWrite16(_ES,_DI,_AX); else _CPUWrite8(_ES,_DI,_AL);
                _DI += step;
                break;
            case _STR_LODS:
                if (word) _AX = _CPURead16(srcSeg,_SI); else _AL = _CPURead8(srcSeg,_SI);
                _SI += step;
                break;
            case _STR_SCAS:                                                         // Flags of AL/AX - [ES:DI]
                b = word ? _CPURead16(_ES,_DI) : _CPURead8(_ES,_DI);
                _CPUALU(7,word ? _AX : _AL,b,word);
                _DI += step;
                break;
            case _STR_INS:
                if (word) _CPUWrite16(_ES,_DI,CPU86_IN16(_DX)); else _CPUWrite8(_ES,_DI,CPU86_IN8(_DX));
                _DI += step;
                break;
            default: {                                                              // OUTS
                if (word) {
                    uint16_t d = _CPURead16(srcSeg,_SI);
                    CPU86_OUT16(_DX,d);
                } else {
                    CPU86_OUT8(_DX,_CPURead8(srcSeg,_SI));
                }
                _SI += step;
                break;
            }
        }
        if (!repeat) return;                                                        // Once only.
        _cpuCycles -= each;
        _CX--;
        if (_CX == 0) return;                                                       // All done.
        if (kind == _STR_CMPS || kind == _STR_SCAS) {                               // REPE stops when not equal,
            bool equal = _FLAG(CPU86_F_ZF);                                         // REPNE when equal.
            if ((_cpuRep == 0xF3) != equal) return;
        }
        if (_cpuCycles <= 0 || (cpu86.lines & (CPU86_LINE_NMI | CPU86_LINE_STOP)) ||
                ((cpu86.lines & CPU86_LINE_INTR) && _FLAG(CPU86_F_IF))) {
            bool interrupted = (cpu86.lines & CPU86_LINE_NMI) || ((cpu86.lines & CPU86_LINE_INTR) && _FLAG(CPU86_F_IF));
            if (!interrupted) {                                                     // Only the end of the time asked for : the
                int prefixes = (uint16_t)(_IP - _cpuStartIP) - 1;                   // real one would go straight on, so what
                _cpuCycles += prefixes * 2 + first - each;                          // starting it again will cost is given back.
            }
            _IP = _cpuStartIP;                                                      // Not done : carry on from here later.
            return;
        }
    }
}

// *******************************************************************************************
//
//                                              Reset
//
// *******************************************************************************************

/**
 * @brief      Reset the CPU : CS FFFF, IP 0000 (so it starts at FFFF0), the other segment
 *             registers 0, the flags clear (interrupts disabled). The general registers are
 *             undefined after a reset ; they are set to 0. The parity table is made.
 */
void CPU86Reset(void) {
    for (int i = 0;i < 256;i++) {                                                   // PF : set if an even number of bits.
        int bits = 0;
        for (int b = 0;b < 8;b++) bits += (i >> b) & 1;
        _cpuParity[i] = ((bits & 1) == 0);
    }
    for (int i = 0;i < 8;i++) cpu86.r.w[i] = 0;
    _ES = _SS = _DS = 0;
    _CS = 0xFFFF;_IP = 0x0000;
    _FLAGS = CPU86_F_FIXED;
    cpu86.halted = false;
    cpu86.inhibit = false;
    cpu86.escTrap = false;
    cpu86.lines &= CPU86_LINE_BREAK;                                                // (The debugger's breakpoints stay on.)
    cpu86.breakHit = false;
    cpu86.totalCycles = 0;
}

// *******************************************************************************************
//
//                                          Running
//
// *******************************************************************************************

//
//      ESP-IDF compiles with -fno-jump-tables, which makes a switch a tree of compares :
//      this makes it a jump table again, as the 4510 core does (much faster on the board).
//
#define _CPU86_JUMPTABLE  __attribute__((optimize("jump-tables","tree-switch-conversion")))

/**
 * @brief      Run the CPU. Instructions are run until at least the given number of cycles
 *             have passed, or CPU86StopExecution() is called. Interrupts are checked for
 *             before each instruction : NMI always, INTR if IF is set, neither straight
 *             after STI, MOV SS or POP SS (so a new stack can be set up whole).
 *
 *             While halted (HLT), it waits for an interrupt, the cycles passing.
 *
 * @param[in]  cycles  Cycles to run.
 *
 * @return     The cycles actually run, which may be a few more than asked for.
 */
_CPU86_JUMPTABLE KEEPINRAM(int CPU86Execute(int cycles)) {
    _cpuCycles = _cpuAskedFor = cycles;
    cpu86.lines &= ~CPU86_LINE_STOP;                                                // (A stop asked for before : as it was.)

    while (_cpuCycles > 0) {
        //
        //      Interrupts, the stop request, and waiting while halted.
        //
        if (__builtin_expect(cpu86.lines != 0,0) && !cpu86.inhibit) {
            if (cpu86.lines & CPU86_LINE_STOP) {                                    // Stop asked for.
                cpu86.lines &= ~CPU86_LINE_STOP;
                break;
            }
            if (cpu86.lines & CPU86_LINE_BREAK) {                                   // The debugger : stop before an
                int32_t here = (int32_t)((((uint32_t)_CS << 4) + _IP) & 0xFFFFF);   // instruction at a break address.
                if (here == cpu86.breakAddress[0] || here == cpu86.breakAddress[1]) {
                    cpu86.breakHit = true;
                    break;
                }
            }
            if (cpu86.lines & CPU86_LINE_NMI) {                                     // NMI, whatever IF is.
                cpu86.lines &= ~CPU86_LINE_NMI;
                _CPUInterrupt(CPU86_INT_NMI);
                _cpuCycles -= 48;
                continue;
            }
            if ((cpu86.lines & CPU86_LINE_INTR) && _FLAG(CPU86_F_IF)) {             // INTR, if enabled : ask the
                uint8_t type = CPU86_INTA();                                        // interrupt controller which.
                _CPUInterrupt(type);
                _cpuCycles -= 45;
                continue;
            }
        }
        cpu86.inhibit = false;                                                      // (Holds off for one instruction only.)
        if (cpu86.halted) {                                                         // HLT : nothing to do but wait.
            _cpuCycles = 0;
            break;
        }

        bool trap = _FLAG(CPU86_F_TF);                                              // Single step : INT 1 after this one.
        _cpuStartIP = _IP;
        _cpuSegOverride = -1;
        _cpuRep = 0;
        uint8_t op = _CPUFetch8();
        //
        //      Prefixes : a segment, LOCK, REP / REPE / REPNE. Any number, in any order.
        //
        for (;;) {
            if (op == 0x26 || op == 0x2E || op == 0x36 || op == 0x3E) {             // ES: CS: SS: DS:
                _cpuSegOverride = (op >> 3) & 3;
            } else if (op == 0xF2 || op == 0xF3) {                                  // REPNE, REP / REPE
                _cpuRep = op;
            } else if (op != 0xF0) {                                                // LOCK : nothing to lock here.
                break;
            }
            _cpuCycles -= 2;
            op = _CPUFetch8();
        }

        switch (op) {
            // ---------------------------------------------------------------------------
            //      00-3F : ADD OR ADC SBB AND SUB XOR CMP (bits 5-3), in six forms each
            //      (bits 2-0) : rm8,r8  rm16,r16  r8,rm8  r16,rm16  AL,imm8  AX,imm16.
            //      The others in this range are the segment pushes and pops, the
            //      prefixes (taken above) and the decimal adjusts.
            // ---------------------------------------------------------------------------
            case 0x00: case 0x08: case 0x10: case 0x18: case 0x20: case 0x28: case 0x30: case 0x38: {
                _CPUDecodeModRM();                                                  // op rm8,r8
                uint32_t r = _CPUALU(op >> 3,_CPUGetRM8(),_REG8(_cpuReg),false);
                if ((op >> 3) != 7) _CPUSetRM8(r);                                  // (CMP writes nothing.)
                _cpuCycles -= _CY(3,10);
                break;
            }
            case 0x01: case 0x09: case 0x11: case 0x19: case 0x21: case 0x29: case 0x31: case 0x39: {
                _CPUDecodeModRM();                                                  // op rm16,r16
                uint32_t r = _CPUALU(op >> 3,_CPUGetRM16(),_REG16(_cpuReg),true);
                if ((op >> 3) != 7) _CPUSetRM16(r);
                _cpuCycles -= _CY(3,10);
                break;
            }
            case 0x02: case 0x0A: case 0x12: case 0x1A: case 0x22: case 0x2A: case 0x32: case 0x3A: {
                _CPUDecodeModRM();                                                  // op r8,rm8
                uint32_t r = _CPUALU(op >> 3,_REG8(_cpuReg),_CPUGetRM8(),false);
                if ((op >> 3) != 7) _REG8(_cpuReg) = r;
                _cpuCycles -= _CY(3,10);
                break;
            }
            case 0x03: case 0x0B: case 0x13: case 0x1B: case 0x23: case 0x2B: case 0x33: case 0x3B: {
                _CPUDecodeModRM();                                                  // op r16,rm16
                uint32_t r = _CPUALU(op >> 3,_REG16(_cpuReg),_CPUGetRM16(),true);
                if ((op >> 3) != 7) _REG16(_cpuReg) = r;
                _cpuCycles -= _CY(3,10);
                break;
            }
            case 0x04: case 0x0C: case 0x14: case 0x1C: case 0x24: case 0x2C: case 0x34: case 0x3C: {
                uint32_t r = _CPUALU(op >> 3,_AL,_CPUFetch8(),false);               // op AL,imm8
                if ((op >> 3) != 7) _AL = r;
                _cpuCycles -= 3;
                break;
            }
            case 0x05: case 0x0D: case 0x15: case 0x1D: case 0x25: case 0x2D: case 0x35: case 0x3D: {
                uint32_t r = _CPUALU(op >> 3,_AX,_CPUFetch16(),true);               // op AX,imm16
                if ((op >> 3) != 7) _AX = r;
                _cpuCycles -= 4;
                break;
            }
            case 0x06: case 0x0E: case 0x16: case 0x1E:                             // PUSH ES / CS / SS / DS
                _CPUPush(cpu86.seg[(op >> 3) & 3]);
                _cpuCycles -= 9;
                break;
            case 0x07: case 0x17: case 0x1F:                                        // POP ES / SS / DS
                cpu86.seg[(op >> 3) & 3] = _CPUPop();
                if (op == 0x17) cpu86.inhibit = true;                               // POP SS : no interrupt till SP is set too.
                _cpuCycles -= 8;
                break;
            case 0x27: _CPUDecimalAdjust(false);_cpuCycles -= 4;break;              // DAA
            case 0x2F: _CPUDecimalAdjust(true);_cpuCycles -= 4;break;               // DAS
            case 0x37: _CPUAsciiAdjust(false);_cpuCycles -= 8;break;                // AAA
            case 0x3F: _CPUAsciiAdjust(true);_cpuCycles -= 7;break;                 // AAS

            // ---------------------------------------------------------------------------
            //      40-5F : INC, DEC, PUSH, POP of a word register (bits 2-0).
            // ---------------------------------------------------------------------------
            case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47:
                _REG16(op) = _CPUIncDec(_REG16(op),false,true);                     // INC r16
                _cpuCycles -= 3;
                break;
            case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F:
                _REG16(op) = _CPUIncDec(_REG16(op),true,true);                      // DEC r16
                _cpuCycles -= 3;
                break;
            case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
                if (op == 0x54) {                                                   // PUSH SP pushes SP as it is after
                    _SP -= 2;                                                       // going down (as the 8086 does).
                    _CPUWrite16(_SS,_SP,_SP);
                } else {
                    _CPUPush(_REG16(op));                                           // PUSH r16
                }
                _cpuCycles -= 10;
                break;
            case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F: {
                uint16_t v = _CPUPop();                                             // POP r16 (POP SP : SP is the value
                _REG16(op) = v;                                                     // read)
                _cpuCycles -= 10;
                break;
            }

            // ---------------------------------------------------------------------------
            //      60-6F : the 80186's new instructions (on the 8086 these were copies of
            //      the conditional jumps).
            // ---------------------------------------------------------------------------
            case 0x60: {                                                            // PUSHA : AX CX DX BX, SP as it was,
                uint16_t oldSP = _SP;                                               // BP SI DI.
                for (int i = 0;i < 8;i++) _CPUPush((i == CPU86_SP) ? oldSP : _REG16(i));
                _cpuCycles -= 36;
                break;
            }
            case 0x61:                                                              // POPA : the reverse, SP's word skipped.
                for (int i = 7;i >= 0;i--) {
                    uint16_t v = _CPUPop();
                    if (i != CPU86_SP) _REG16(i) = v;
                }
                _cpuCycles -= 51;
                break;
            case 0x62: {                                                            // BOUND r16,m16&16 : the register, signed,
                _CPUDecodeModRM();                                                  // must be within the two words in memory
                if (_cpuMod == 3) { _CPUTrap(CPU86_INT_OPCODE);break; }            // (lower then upper), or INT 5.
                int16_t value = (int16_t)_REG16(_cpuReg);
                int16_t lower = (int16_t)_CPURead16(_cpuEASeg,_cpuEAOff);
                int16_t upper = (int16_t)_CPURead16(_cpuEASeg,(uint16_t)(_cpuEAOff + 2));
                if (value < lower || value > upper) {
                    _CPUTrap(CPU86_INT_BOUND);
                } else {
                    _cpuCycles -= 34;
                }
                break;
            }
            case 0x68:                                                              // PUSH imm16
                _CPUPush(_CPUFetch16());
                _cpuCycles -= 10;
                break;
            case 0x6A:                                                              // PUSH imm8 (sign extended)
                _CPUPush((uint16_t)(int16_t)(int8_t)_CPUFetch8());
                _cpuCycles -= 10;
                break;
            case 0x69:                                                              // IMUL r16,rm16,imm16
            case 0x6B: {                                                            // IMUL r16,rm16,imm8 (sign extended)
                _CPUDecodeModRM();
                int32_t a = (int16_t)_CPUGetRM16();
                int32_t b = (op == 0x69) ? (int16_t)_CPUFetch16() : (int8_t)_CPUFetch8();
                int32_t r = a * b;
                _REG16(_cpuReg) = (uint16_t)r;                                      // Only the low word is kept : CF and OF
                _SETFLAG(CPU86_F_CF | CPU86_F_OF,r != (int16_t)r);                  // say if it didn't fit.
                _cpuCycles -= _CY(24,30);
                break;
            }
            case 0x6C: _CPUString(_STR_INS,false,14,8);break;                       // INSB
            case 0x6D: _CPUString(_STR_INS,true,14,8);break;                        // INSW
            case 0x6E: _CPUString(_STR_OUTS,false,14,8);break;                      // OUTSB
            case 0x6F: _CPUString(_STR_OUTS,true,14,8);break;                       // OUTSW

            // ---------------------------------------------------------------------------
            //      70-7F : conditional short jumps. The condition is bits 3-1, inverted
            //      by bit 0 : O, B (CF), Z, BE (CF or ZF), S, P, L (SF not OF), LE (ZF,
            //      or SF not OF).
            // ---------------------------------------------------------------------------
            case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
            case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F: {
                int8_t disp = (int8_t)_CPUFetch8();
                bool cond;
                switch ((op >> 1) & 7) {
                    case 0: cond = _FLAG(CPU86_F_OF);break;                         // JO
                    case 1: cond = _FLAG(CPU86_F_CF);break;                         // JB / JC
                    case 2: cond = _FLAG(CPU86_F_ZF);break;                         // JZ
                    case 3: cond = _FLAG(CPU86_F_CF) || _FLAG(CPU86_F_ZF);break;    // JBE
                    case 4: cond = _FLAG(CPU86_F_SF);break;                         // JS
                    case 5: cond = _FLAG(CPU86_F_PF);break;                         // JP
                    case 6: cond = _FLAG(CPU86_F_SF) != _FLAG(CPU86_F_OF);break;    // JL
                    default: cond = _FLAG(CPU86_F_ZF) ||                            // JLE
                                    (_FLAG(CPU86_F_SF) != _FLAG(CPU86_F_OF));break;
                }
                if (op & 1) cond = !cond;                                           // The odd ones : the opposite.
                if (cond) {
                    _IP += disp;
                    _cpuCycles -= 13;
                } else {
                    _cpuCycles -= 4;
                }
                break;
            }

            // ---------------------------------------------------------------------------
            //      80-8F : immediate arithmetic, TEST, XCHG, MOV, LEA, POP rm.
            // ---------------------------------------------------------------------------
            case 0x80:                                                              // op rm8,imm8
            case 0x82: {                                                            // (82 : the same, an older encoding)
                _CPUDecodeModRM();
                uint32_t r = _CPUALU(_cpuReg,_CPUGetRM8(),_CPUFetch8(),false);
                if (_cpuReg != 7) _CPUSetRM8(r);
                _cpuCycles -= _CY(4,16);
                break;
            }
            case 0x81:                                                              // op rm16,imm16
            case 0x83: {                                                            // op rm16,imm8 (sign extended)
                _CPUDecodeModRM();
                uint32_t a = _CPUGetRM16();
                uint32_t b = (op == 0x81) ? _CPUFetch16() : (uint16_t)(int16_t)(int8_t)_CPUFetch8();
                uint32_t r = _CPUALU(_cpuReg,a,b,true);
                if (_cpuReg != 7) _CPUSetRM16(r);
                _cpuCycles -= _CY(4,16);
                break;
            }
            case 0x84:                                                              // TEST rm8,r8
                _CPUDecodeModRM();
                _CPUALU(4,_CPUGetRM8(),_REG8(_cpuReg),false);
                _cpuCycles -= _CY(3,10);
                break;
            case 0x85:                                                              // TEST rm16,r16
                _CPUDecodeModRM();
                _CPUALU(4,_CPUGetRM16(),_REG16(_cpuReg),true);
                _cpuCycles -= _CY(3,10);
                break;
            case 0x86: {                                                            // XCHG r8,rm8
                _CPUDecodeModRM();
                uint8_t t = _CPUGetRM8();
                _CPUSetRM8(_REG8(_cpuReg));
                _REG8(_cpuReg) = t;
                _cpuCycles -= _CY(4,17);
                break;
            }
            case 0x87: {                                                            // XCHG r16,rm16
                _CPUDecodeModRM();
                uint16_t t = _CPUGetRM16();
                _CPUSetRM16(_REG16(_cpuReg));
                _REG16(_cpuReg) = t;
                _cpuCycles -= _CY(4,17);
                break;
            }
            case 0x88:                                                              // MOV rm8,r8
                _CPUDecodeModRM();
                _CPUSetRM8(_REG8(_cpuReg));
                _cpuCycles -= _CY(2,12);
                break;
            case 0x89:                                                              // MOV rm16,r16
                _CPUDecodeModRM();
                _CPUSetRM16(_REG16(_cpuReg));
                _cpuCycles -= _CY(2,12);
                break;
            case 0x8A:                                                              // MOV r8,rm8
                _CPUDecodeModRM();
                _REG8(_cpuReg) = _CPUGetRM8();
                _cpuCycles -= _CY(2,9);
                break;
            case 0x8B:                                                              // MOV r16,rm16
                _CPUDecodeModRM();
                _REG16(_cpuReg) = _CPUGetRM16();
                _cpuCycles -= _CY(2,9);
                break;
            case 0x8C:                                                              // MOV rm16,Sreg (reg 4-7 : the
                _CPUDecodeModRM();                                                  // same as 0-3)
                _CPUSetRM16(cpu86.seg[_cpuReg & 3]);
                _cpuCycles -= _CY(2,11);
                break;
            case 0x8D:                                                              // LEA r16,m : the offset itself.
                _CPUDecodeModRM();
                if (_cpuMod == 3) { _CPUTrap(CPU86_INT_OPCODE);break; }            // (A register has no address.)
                _REG16(_cpuReg) = _cpuEAOff;
                _cpuCycles -= 6;
                break;
            case 0x8E:                                                              // MOV Sreg,rm16
                _CPUDecodeModRM();
                cpu86.seg[_cpuReg & 3] = _CPUGetRM16();
                if ((_cpuReg & 3) == CPU86_SS) cpu86.inhibit = true;                // MOV SS : no interrupt till SP is set.
                _cpuCycles -= _CY(2,9);
                break;
            case 0x8F:                                                              // POP rm16 (reg must be 0)
                _CPUDecodeModRM();
                if (_cpuReg != 0) { _CPUTrap(CPU86_INT_OPCODE);break; }
                {
                    uint16_t v = _CPUPop();                                         // (Popped before the address is
                    _CPUSetRM16(v);                                                 // used : it was worked out before.)
                }
                _cpuCycles -= _CY(10,20);
                break;

            // ---------------------------------------------------------------------------
            //      90-9F : XCHG with AX, conversions, far call, flags.
            // ---------------------------------------------------------------------------
            case 0x90:                                                              // NOP (XCHG AX,AX)
                _cpuCycles -= 3;
                break;
            case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97: {
                uint16_t t = _AX;                                                   // XCHG AX,r16
                _AX = _REG16(op);
                _REG16(op) = t;
                _cpuCycles -= 3;
                break;
            }
            case 0x98:                                                              // CBW : AL sign extended into AX
                _AX = (uint16_t)(int16_t)(int8_t)_AL;
                _cpuCycles -= 2;
                break;
            case 0x99:                                                              // CWD : AX sign extended into DX:AX
                _DX = (_AX & 0x8000) ? 0xFFFF : 0x0000;
                _cpuCycles -= 4;
                break;
            case 0x9A: {                                                            // CALL far ptr16:16
                uint16_t newIP = _CPUFetch16();
                uint16_t newCS = _CPUFetch16();
                _CPUPush(_CS);
                _CPUPush(_IP);
                _CS = newCS;_IP = newIP;
                _cpuCycles -= 23;
                break;
            }
            case 0x9B:                                                              // WAIT : until the TEST pin is low.
                _cpuCycles -= 6;
                if (cpu86.testBusy) {                                               // Not yet : stay on it, and let the rest
                    _IP = _cpuStartIP;                                              // of the time pass (nothing can change
                    if (_cpuCycles > 0) _cpuCycles = 0;                             // before the machine gets control back).
                }                                                                   // An interrupt is taken, and returns here.
                break;
            case 0x9C:                                                              // PUSHF
                _CPUPush(_FLAGS);
                _cpuCycles -= 9;
                break;
            case 0x9D:                                                              // POPF : only the flags that exist.
                _FLAGS = (_CPUPop() & CPU86_F_MASK) | CPU86_F_FIXED;
                _cpuCycles -= 8;
                break;
            case 0x9E:                                                              // SAHF : SF ZF AF PF CF from AH.
                _FLAGS = (_FLAGS & 0xFF00) | (_AH & 0xD5) | 0x02;
                _cpuCycles -= 3;
                break;
            case 0x9F:                                                              // LAHF : AH from the low byte of the flags.
                _AH = (uint8_t)_FLAGS;
                _cpuCycles -= 2;
                break;

            // ---------------------------------------------------------------------------
            //      A0-AF : MOV between the accumulator and a fixed address, the string
            //      instructions, TEST with the accumulator.
            // ---------------------------------------------------------------------------
            case 0xA0:                                                              // MOV AL,[addr]
                _AL = _CPURead8(_CPUSegment(CPU86_DS),_CPUFetch16());
                _cpuCycles -= 8;
                break;
            case 0xA1:                                                              // MOV AX,[addr]
                _AX = _CPURead16(_CPUSegment(CPU86_DS),_CPUFetch16());
                _cpuCycles -= 8;
                break;
            case 0xA2:                                                              // MOV [addr],AL
                _CPUWrite8(_CPUSegment(CPU86_DS),_CPUFetch16(),_AL);
                _cpuCycles -= 9;
                break;
            case 0xA3:                                                              // MOV [addr],AX
                _CPUWrite16(_CPUSegment(CPU86_DS),_CPUFetch16(),_AX);
                _cpuCycles -= 9;
                break;
            case 0xA4: _CPUString(_STR_MOVS,false,14,8);break;                      // MOVSB
            case 0xA5: _CPUString(_STR_MOVS,true,14,8);break;                       // MOVSW
            case 0xA6: _CPUString(_STR_CMPS,false,22,22);break;                     // CMPSB
            case 0xA7: _CPUString(_STR_CMPS,true,22,22);break;                      // CMPSW
            case 0xA8:                                                              // TEST AL,imm8
                _CPUALU(4,_AL,_CPUFetch8(),false);
                _cpuCycles -= 3;
                break;
            case 0xA9:                                                              // TEST AX,imm16
                _CPUALU(4,_AX,_CPUFetch16(),true);
                _cpuCycles -= 4;
                break;
            case 0xAA: _CPUString(_STR_STOS,false,10,9);break;                      // STOSB
            case 0xAB: _CPUString(_STR_STOS,true,10,9);break;                       // STOSW
            case 0xAC: _CPUString(_STR_LODS,false,12,11);break;                     // LODSB
            case 0xAD: _CPUString(_STR_LODS,true,12,11);break;                      // LODSW
            case 0xAE: _CPUString(_STR_SCAS,false,15,15);break;                     // SCASB
            case 0xAF: _CPUString(_STR_SCAS,true,15,15);break;                      // SCASW

            // ---------------------------------------------------------------------------
            //      B0-BF : MOV a register, an immediate.
            // ---------------------------------------------------------------------------
            case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6: case 0xB7:
                _REG8(op) = _CPUFetch8();                                           // MOV r8,imm8
                _cpuCycles -= 3;
                break;
            case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF:
                _REG16(op) = _CPUFetch16();                                         // MOV r16,imm16
                _cpuCycles -= 4;
                break;

            // ---------------------------------------------------------------------------
            //      C0-CF : shifts by an immediate, returns, LES / LDS, MOV rm,imm, ENTER,
            //      LEAVE, the interrupts.
            // ---------------------------------------------------------------------------
            case 0xC0: {                                                            // shift rm8,imm8 (80186)
                _CPUDecodeModRM();
                uint32_t count = _CPUFetch8();
                _CPUSetRM8(_CPUShift(_cpuReg,_CPUGetRM8(),count,false));
                _cpuCycles -= _CY(5,17) + (count & 0x1F);
                break;
            }
            case 0xC1: {                                                            // shift rm16,imm8 (80186)
                _CPUDecodeModRM();
                uint32_t count = _CPUFetch8();
                _CPUSetRM16(_CPUShift(_cpuReg,_CPUGetRM16(),count,true));
                _cpuCycles -= _CY(5,17) + (count & 0x1F);
                break;
            }
            case 0xC2: {                                                            // RET imm16 : near, then drop
                uint16_t drop = _CPUFetch16();                                      // that many bytes of parameters.
                _IP = _CPUPop();
                _SP += drop;
                _cpuCycles -= 18;
                break;
            }
            case 0xC3:                                                              // RET (near)
                _IP = _CPUPop();
                _cpuCycles -= 16;
                break;
            case 0xC4:                                                              // LES r16,m16:16
            case 0xC5:                                                              // LDS r16,m16:16
                _CPUDecodeModRM();
                if (_cpuMod == 3) { _CPUTrap(CPU86_INT_OPCODE);break; }            // (Must be memory.)
                _REG16(_cpuReg) = _CPURead16(_cpuEASeg,_cpuEAOff);                  // The offset, then the segment.
                cpu86.seg[(op == 0xC4) ? CPU86_ES : CPU86_DS] = _CPURead16(_cpuEASeg,(uint16_t)(_cpuEAOff + 2));
                _cpuCycles -= 18;
                break;
            case 0xC6:                                                              // MOV rm8,imm8
                _CPUDecodeModRM();
                _CPUSetRM8(_CPUFetch8());
                _cpuCycles -= _CY(3,12);
                break;
            case 0xC7:                                                              // MOV rm16,imm16
                _CPUDecodeModRM();
                _CPUSetRM16(_CPUFetch16());
                _cpuCycles -= _CY(4,13);
                break;
            case 0xC8: {                                                            // ENTER size16,level8 (80186) : make a
                uint16_t size = _CPUFetch16();                                      // stack frame, for nested procedures
                uint8_t level = _CPUFetch8() & 0x1F;                                // copying the outer frames' pointers.
                _CPUPush(_BP);
                uint16_t frame = _SP;
                if (level > 0) {
                    for (int i = 1;i < level;i++) {
                        _BP -= 2;
                        _CPUPush(_CPURead16(_SS,_BP));
                    }
                    _CPUPush(frame);
                }
                _BP = frame;
                _SP -= size;
                _cpuCycles -= (level == 0) ? 15 : (level == 1) ? 25 : 22 + 16 * (level - 1);
                break;
            }
            case 0xC9:                                                              // LEAVE (80186) : undo ENTER.
                _SP = _BP;
                _BP = _CPUPop();
                _cpuCycles -= 8;
                break;
            case 0xCA: {                                                            // RETF imm16
                uint16_t drop = _CPUFetch16();
                _IP = _CPUPop();
                _CS = _CPUPop();
                _SP += drop;
                _cpuCycles -= 25;
                break;
            }
            case 0xCB:                                                              // RETF
                _IP = _CPUPop();
                _CS = _CPUPop();
                _cpuCycles -= 22;
                break;
            case 0xCC:                                                              // INT 3
                _CPUInterrupt(CPU86_INT_BREAK);
                _cpuCycles -= 45;
                break;
            case 0xCD: {                                                            // INT imm8
                uint8_t type = _CPUFetch8();
                _CPUInterrupt(type);
                _cpuCycles -= 47;
                break;
            }
            case 0xCE:                                                              // INTO : INT 4 if OF is set.
                if (_FLAG(CPU86_F_OF)) {
                    _CPUInterrupt(CPU86_INT_OVERFLOW);
                    _cpuCycles -= 48;
                } else {
                    _cpuCycles -= 4;
                }
                break;
            case 0xCF:                                                              // IRET
                _IP = _CPUPop();
                _CS = _CPUPop();
                _FLAGS = (_CPUPop() & CPU86_F_MASK) | CPU86_F_FIXED;
                _cpuCycles -= 28;
                break;

            // ---------------------------------------------------------------------------
            //      D0-DF : shifts by 1 and by CL, AAM, AAD, XLAT, ESC.
            // ---------------------------------------------------------------------------
            case 0xD0:                                                              // shift rm8,1
                _CPUDecodeModRM();
                _CPUSetRM8(_CPUShift(_cpuReg,_CPUGetRM8(),1,false));
                _cpuCycles -= _CY(2,15);
                break;
            case 0xD1:                                                              // shift rm16,1
                _CPUDecodeModRM();
                _CPUSetRM16(_CPUShift(_cpuReg,_CPUGetRM16(),1,true));
                _cpuCycles -= _CY(2,15);
                break;
            case 0xD2:                                                              // shift rm8,CL
                _CPUDecodeModRM();
                _CPUSetRM8(_CPUShift(_cpuReg,_CPUGetRM8(),_CX & 0xFF,false));
                _cpuCycles -= _CY(5,17) + (_CX & 0x1F);
                break;
            case 0xD3:                                                              // shift rm16,CL
                _CPUDecodeModRM();
                _CPUSetRM16(_CPUShift(_cpuReg,_CPUGetRM16(),_CX & 0xFF,true));
                _cpuCycles -= _CY(5,17) + (_CX & 0x1F);
                break;
            case 0xD4: {                                                            // AAM imm8 (usually 10) : AL split into
                uint8_t base = _CPUFetch8();                                        // AH = AL / base, AL = AL % base.
                if (base == 0) { _CPUTrap(CPU86_INT_DIVIDE);break; }
                _AH = _AL / base;
                _AL = _AL % base;
                _CPUSetSZP(_AL,false);
                _cpuCycles -= 19;
                break;
            }
            case 0xD5: {                                                            // AAD imm8 (usually 10) : AL = AH * base
                uint8_t base = _CPUFetch8();                                        // + AL, AH = 0.
                _AL = (uint8_t)(_AH * base + _AL);
                _AH = 0;
                _CPUSetSZP(_AL,false);
                _cpuCycles -= 15;
                break;
            }
            case 0xD6:                                                              // SALC (undocumented) : AL = CF ? FF : 00
                _AL = _FLAG(CPU86_F_CF) ? 0xFF : 0x00;
                _cpuCycles -= 3;
                break;
            case 0xD7:                                                              // XLAT : AL = [seg:BX+AL]
                _AL = _CPURead8(_CPUSegment(CPU86_DS),(uint16_t)(_BX + _AL));
                _cpuCycles -= 11;
                break;
            case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF:
                _CPUDecodeModRM();                                                  // ESC : for a coprocessor (an 8087),
                if (cpu86.escTrap) {                                                // of which there is none. With the
                    _CPUFault(CPU86_INT_ESCAPE);                                    // ET bit set it traps (INT 7), so it
                } else {                                                            // can be emulated in software ; else
                    _cpuCycles -= 6;                                                // it does nothing.
                }
                break;

            // ---------------------------------------------------------------------------
            //      E0-EF : loops, I/O, near and far calls and jumps.
            // ---------------------------------------------------------------------------
            case 0xE0:                                                              // LOOPNE : CX--, jump if not 0 and ZF clear
            case 0xE1:                                                              // LOOPE : CX--, jump if not 0 and ZF set
            case 0xE2: {                                                            // LOOP : CX--, jump if not 0
                int8_t disp = (int8_t)_CPUFetch8();
                _CX--;
                bool jump = (_CX != 0);
                if (op == 0xE0) jump = jump && !_FLAG(CPU86_F_ZF);
                if (op == 0xE1) jump = jump && _FLAG(CPU86_F_ZF);
                if (jump) {
                    _IP += disp;
                    _cpuCycles -= 16;
                } else {
                    _cpuCycles -= 6;
                }
                break;
            }
            case 0xE3: {                                                            // JCXZ : jump if CX is 0
                int8_t disp = (int8_t)_CPUFetch8();
                if (_CX == 0) {
                    _IP += disp;
                    _cpuCycles -= 15;
                } else {
                    _cpuCycles -= 5;
                }
                break;
            }
            case 0xE4:                                                              // IN AL,imm8
                _AL = CPU86_IN8(_CPUFetch8());
                _cpuCycles -= 10;
                break;
            case 0xE5: {                                                            // IN AX,imm8
                uint16_t port = _CPUFetch8();
                _AX = CPU86_IN16(port);
                _cpuCycles -= 10;
                break;
            }
            case 0xE6: {                                                            // OUT imm8,AL
                uint16_t port = _CPUFetch8();
                CPU86_OUT8(port,_AL);
                _cpuCycles -= 9;
                break;
            }
            case 0xE7: {                                                            // OUT imm8,AX
                uint16_t port = _CPUFetch8();
                CPU86_OUT16(port,_AX);
                _cpuCycles -= 9;
                break;
            }
            case 0xE8: {                                                            // CALL rel16 (near)
                uint16_t disp = _CPUFetch16();
                _CPUPush(_IP);
                _IP += disp;
                _cpuCycles -= 15;
                break;
            }
            case 0xE9: {                                                            // JMP rel16 (near)
                uint16_t disp = _CPUFetch16();
                _IP += disp;
                _cpuCycles -= 14;
                break;
            }
            case 0xEA: {                                                            // JMP far ptr16:16
                uint16_t newIP = _CPUFetch16();
                uint16_t newCS = _CPUFetch16();
                _CS = newCS;_IP = newIP;
                _cpuCycles -= 14;
                break;
            }
            case 0xEB: {                                                            // JMP rel8 (short)
                int8_t disp = (int8_t)_CPUFetch8();
                _IP += disp;
                _cpuCycles -= 14;
                break;
            }
            case 0xEC:                                                              // IN AL,DX
                _AL = CPU86_IN8(_DX);
                _cpuCycles -= 8;
                break;
            case 0xED:                                                              // IN AX,DX
                _AX = CPU86_IN16(_DX);
                _cpuCycles -= 8;
                break;
            case 0xEE:                                                              // OUT DX,AL
                CPU86_OUT8(_DX,_AL);
                _cpuCycles -= 7;
                break;
            case 0xEF:                                                              // OUT DX,AX
                CPU86_OUT16(_DX,_AX);
                _cpuCycles -= 7;
                break;

            // ---------------------------------------------------------------------------
            //      F0-FF : HLT, the flag instructions, groups 3, 4 and 5. (F0 F2 F3, the
            //      prefixes, were taken above.)
            // ---------------------------------------------------------------------------
            case 0xF4:                                                              // HLT : wait for an interrupt.
                cpu86.halted = true;
                _cpuCycles -= 2;
                break;
            case 0xF5:                                                              // CMC : complement the carry
                _FLAGS ^= CPU86_F_CF;
                _cpuCycles -= 2;
                break;
            case 0xF6:                                                              // Group 3, bytes
                _CPUDecodeModRM();
                _CPUGroup3(false);
                break;
            case 0xF7:                                                              // Group 3, words
                _CPUDecodeModRM();
                _CPUGroup3(true);
                break;
            case 0xF8: _FLAGS &= ~CPU86_F_CF;_cpuCycles -= 2;break;                 // CLC
            case 0xF9: _FLAGS |= CPU86_F_CF;_cpuCycles -= 2;break;                  // STC
            case 0xFA: _FLAGS &= ~CPU86_F_IF;_cpuCycles -= 2;break;                 // CLI
            case 0xFB:                                                              // STI : enabled after the next
                _FLAGS |= CPU86_F_IF;                                               // instruction (so STI ; RET returns
                cpu86.inhibit = true;                                               // before an interrupt can be taken).
                _cpuCycles -= 2;
                break;
            case 0xFC: _FLAGS &= ~CPU86_F_DF;_cpuCycles -= 2;break;                 // CLD
            case 0xFD: _FLAGS |= CPU86_F_DF;_cpuCycles -= 2;break;                  // STD
            case 0xFE:                                                              // Group 4 : INC / DEC rm8
                _CPUDecodeModRM();
                if (_cpuReg > 1) { _CPUTrap(CPU86_INT_OPCODE);break; }
                _CPUSetRM8(_CPUIncDec(_CPUGetRM8(),_cpuReg == 1,false));
                _cpuCycles -= _CY(3,15);
                break;
            case 0xFF:                                                              // Group 5
                _CPUDecodeModRM();
                switch (_cpuReg) {
                    case 0:                                                         // INC rm16
                    case 1:                                                         // DEC rm16
                        _CPUSetRM16(_CPUIncDec(_CPUGetRM16(),_cpuReg == 1,true));
                        _cpuCycles -= _CY(3,15);
                        break;
                    case 2: {                                                       // CALL rm16 (near, indirect)
                        uint16_t target = _CPUGetRM16();
                        _CPUPush(_IP);
                        _IP = target;
                        _cpuCycles -= _CY(13,19);
                        break;
                    }
                    case 3: {                                                       // CALL m16:16 (far, indirect)
                        if (_cpuMod == 3) { _CPUTrap(CPU86_INT_OPCODE);break; }
                        uint16_t newIP = _CPURead16(_cpuEASeg,_cpuEAOff);
                        uint16_t newCS = _CPURead16(_cpuEASeg,(uint16_t)(_cpuEAOff + 2));
                        _CPUPush(_CS);
                        _CPUPush(_IP);
                        _CS = newCS;_IP = newIP;
                        _cpuCycles -= 38;
                        break;
                    }
                    case 4:                                                         // JMP rm16 (near, indirect)
                        _IP = _CPUGetRM16();
                        _cpuCycles -= _CY(11,17);
                        break;
                    case 5: {                                                       // JMP m16:16 (far, indirect)
                        if (_cpuMod == 3) { _CPUTrap(CPU86_INT_OPCODE);break; }
                        uint16_t newIP = _CPURead16(_cpuEASeg,_cpuEAOff);
                        uint16_t newCS = _CPURead16(_cpuEASeg,(uint16_t)(_cpuEAOff + 2));
                        _CS = newCS;_IP = newIP;
                        _cpuCycles -= 26;
                        break;
                    }
                    case 6:                                                         // PUSH rm16 (PUSH SP's way, if SP)
                        if (_cpuMod == 3 && _cpuRM == CPU86_SP) {
                            _SP -= 2;
                            _CPUWrite16(_SS,_SP,_SP);
                        } else {
                            _CPUPush(_CPUGetRM16());
                        }
                        _cpuCycles -= _CY(10,16);
                        break;
                    default:                                                        // (7 is undefined.)
                        _CPUTrap(CPU86_INT_OPCODE);
                        break;
                }
                break;

            // ---------------------------------------------------------------------------
            //      Undefined on the 80186 : 0F (POP CS on the 8086), 63-67, F1. They
            //      raise interrupt 6, returning to what follows the opcode (unless the
            //      machine takes it : CPU86_UNDEFINED).
            // ---------------------------------------------------------------------------
            default: {
                int taken = CPU86_UNDEFINED(op);
                if (taken >= 0) _cpuCycles -= taken; else _CPUTrap(CPU86_INT_OPCODE);
                break;
            }
        }
        if (__builtin_expect(trap,0)) {                                             // Single step : after the instruction
            _CPUInterrupt(CPU86_INT_STEP);                                          // (and any interrupt it caused).
            _cpuCycles -= 45;
        }
    }
    int ran = cycles - _cpuCycles;
    cpu86.totalCycles += ran;
    _cpuCycles = _cpuAskedFor = 0;                                                  // (So CPU86CyclesNow() is right between calls.)
    return ran;
}

/**
 * @brief      The cycles run since the reset, exactly, even in the middle of
 *             CPU86Execute() (from the memory and I/O macros : totalCycles only counts
 *             each call's when it ends). For devices that must know the time when they are
 *             reached, such as the 80186's own timers.
 *
 * @return     The cycles.
 */
static inline uint64_t CPU86CyclesNow(void) {
    return cpu86.totalCycles + (uint64_t)(int64_t)(_cpuAskedFor - _cpuCycles);
}

#undef _AX
#undef _CX
#undef _DX
#undef _BX
#undef _SP
#undef _BP
#undef _SI
#undef _DI
#undef _AL
#undef _AH
#undef _ES
#undef _CS
#undef _SS
#undef _DS
#undef _IP
#undef _FLAGS
#undef _REG8
#undef _REG16
#undef _FLAG
#undef _SETFLAG
#undef _CY
#undef _CPU86_JUMPTABLE
