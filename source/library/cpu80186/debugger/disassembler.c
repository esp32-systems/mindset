// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      disassembler.c
//      Purpose :   80186 debugger : disassembly, and where step over stops.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include "common_module.h"
#include "cpu80186.h"
#include "cpu_debugger.h"
#include "debugger_local.h"

/**
 * @brief      Disassemble one instruction, from memory as the 80186 sees it.
 *
 * @param[in]  segment  Its segment
 * @param[in]  offset   and offset
 * @param      buffer   The text (64 bytes)
 *
 * @return     The instruction's length
 */
int DBGDisassemble(uint16_t segment,uint16_t offset,char *buffer) {
    int length = CPU86Disassemble(segment,offset,DBGMachinePeek,buffer);
    for (char *p = buffer;*p != '\0';p++) {                                         // Shown in lower case.
        if (*p >= 'A' && *p <= 'Z') *p = (char)(*p - 'A' + 'a');
    }
    return length;
}

/**
 * @brief      Where step over stops : after an instruction that goes away and comes back
 *             (CALL, INT, INTO, INT 3), that repeats (a REP string instruction), or that
 *             loops (LOOP, LOOPE, LOOPNE). Prefixes are looked past.
 *
 * @param[in]  segment  The instruction's segment
 * @param[in]  offset   and offset
 *
 * @return     The 20 bit address after it, or -1 if it is none of those (so F8 is F7).
 */
int32_t DBGStepOverAddress(uint16_t segment,uint16_t offset) {
    uint16_t at = offset;
    bool rep = false;
    uint8_t op;
    for (;;) {                                                                      // Past the prefixes.
        op = DBGMachinePeek(CPU86Physical(segment,at));
        if (op == 0xF2 || op == 0xF3) rep = true;
        else if (op != 0x26 && op != 0x2E && op != 0x36 && op != 0x3E && op != 0xF0) break;
        at++;
    }
    bool over = false;
    if (op == 0xE8 || op == 0x9A) over = true;                                      // CALL near, far
    if (op == 0xCC || op == 0xCD || op == 0xCE) over = true;                        // INT 3, INT n, INTO
    if (op >= 0xE0 && op <= 0xE2) over = true;                                      // LOOPNE, LOOPE, LOOP
    if (op == 0xFF) {                                                               // CALL indirect : FF /2, /3
        int reg = (DBGMachinePeek(CPU86Physical(segment,(uint16_t)(at + 1))) >> 3) & 7;
        if (reg == 2 || reg == 3) over = true;
    }
    if (rep && ((op >= 0xA4 && op <= 0xA7) || (op >= 0xAA && op <= 0xAF) || (op >= 0x6C && op <= 0x6F))) over = true;
    if (!over) return -1;
    char text[64];
    int length = DBGDisassemble(segment,offset,text);
    return (int32_t)CPU86Physical(segment,(uint16_t)(offset + length));
}
