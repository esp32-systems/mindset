// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      cpu80186_state.c
//      Purpose :   Intel 80186 CPU emulation : the CPU's state, and the functions that set
//                  its interrupt lines (which any file can call, while it runs or not).
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include "cpu80186.h"

CPU80186STATE cpu86 = {                                                             // The one CPU.
    .breakAddress = { -1,-1 }                                                       // (No breakpoints.)
};

/**
 * @brief      Set the INTR line. It is a level : while it is asserted, and interrupts are
 *             enabled (IF), the CPU takes an interrupt before its next instruction, and
 *             asks the machine for its type (CPU86_INTA). The interrupt controller drops
 *             it when acknowledged, if nothing else is waiting.
 *
 * @param[in]  asserted  true if an interrupt is being asked for.
 */
void CPU86SetINTR(bool asserted) {
    if (asserted) {
        cpu86.lines |= CPU86_LINE_INTR;
    } else {
        cpu86.lines &= ~CPU86_LINE_INTR;
    }
}

/**
 * @brief      Pulse NMI. It is an edge : the CPU takes interrupt 2 before its next
 *             instruction, whatever IF is, once for each call.
 */
void CPU86NMI(void) {
    cpu86.lines |= CPU86_LINE_NMI;
}

/**
 * @brief      End CPU86Execute() when the instruction running now has finished, so the
 *             machine gets control back early (an I/O write that needs the machine to
 *             catch up, a breakpoint).
 */
void CPU86StopExecution(void) {
    cpu86.lines |= CPU86_LINE_STOP;
}

/**
 * @brief      Work out a physical address : the segment times 16, plus the offset, in 20
 *             bits. (Past FFFFF it wraps round to 00000, as on the 8086 and 80186, which
 *             have no A20 line.)
 *
 * @param[in]  segment  The segment
 * @param[in]  offset   The offset in it
 *
 * @return     The 20 bit address.
 */
uint32_t CPU86Physical(uint16_t segment,uint16_t offset) {
    return (((uint32_t)segment << 4) + offset) & 0xFFFFF;
}
