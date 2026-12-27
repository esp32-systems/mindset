// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      screen.c
//      Purpose :   80186 debugger screen, as a grid of characters.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
//      Adapted from the c65-emulator's 4510 debugger screen.
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A grid of GRID_WIDTH x GRID_HEIGHT characters (5 x 7 font in 6 x 8 cells), which
//      platform.c shows. The rows and columns below are from 0, inside a blank row and
//      column all round :
//
//          Rows 0-15, columns 0-39     Disassembly from the code address : SSSS:OOOO and
//                                      the instruction (CS:IP highlighted, the breakpoint's
//                                      address on red)
//          Rows 0-7, columns 42-57     The registers, general on the left, segments, IP
//                                      and flags on the right
//          Row 9                       The flags, a letter each (- if clear)
//          Rows 10-12                  The cycle count, the breakpoint, HALT
//          Rows 13-15                  The 80186's interrupt controller (in service,
//                                      masked) and the three timers' counts
//          Rows 17-24                  Memory from the data address : 12 bytes a row, and
//                                      as characters
//

#include <stdio.h>
#include <string.h>
#include "common_module.h"
#include "cpu80186.h"
#include "cpu80186_peripherals.h"
#include "cpu_debugger.h"
#include "debugger_local.h"

#define CODE_LINES      (16)                                                        // Disassembly lines
#define CODE_WIDTH      (30)                                                        // Most of an instruction shown
#define MEMORY_LINES    (8)                                                         // Memory rows,
#define MEMORY_BYTES    (12)                                                        // each this many bytes,
#define MEMORY_COLUMN   (4)                                                         // from this column.
#define RIGHT_COLUMN    (42)                                                        // Registers etc.
#define LEFT_MARGIN     (1)                                                         // A blank column each side,
#define TOP_MARGIN      (1)                                                         // and a blank row above and below.

DBGCELL dbgGrid[GRID_HEIGHT][GRID_WIDTH];                                           // What is shown,
static DBGCELL work[GRID_HEIGHT][GRID_WIDTH];                                       // and where the screen is drawn first : only
                                                                                    // the changes are copied.
const uint16_t dbgColours[5] = { 0x004,0x0F0,0x0FF,0xFF0,0xF00 };                   // As the Neo6502's.

/**
 * @brief      Put text in the grid. (Not inlined : GCC's array bounds check, -O2, then
 *             wrongly thinks it runs past the end of the strings.)
 *
 * @param[in]  col         Column
 * @param[in]  row         Row
 * @param[in]  text        Text
 * @param[in]  colour      Colour
 * @param[in]  background  Background colour
 */
static __attribute__((noinline)) void _DBGText(int col,int row,const char *text,int colour,int background) {
    row += TOP_MARGIN;
    for (col += LEFT_MARGIN;*text != '\0' && col < GRID_WIDTH - LEFT_MARGIN;text++,col++) {
        int c = (uint8_t)*text;
        if (c < 0x20 || c > 0x7F) c = '?';
        work[row][col].character = c;
        work[row][col].colours = (colour << 4) | background;
    }
}

/**
 * @brief      Put a hex number in the grid
 */
static void _DBGHex(int col,int row,uint64_t value,int digits,int colour,int background) {
    char buffer[20];
    snprintf(buffer,sizeof(buffer),"%0*llX",digits,(unsigned long long)value);
    _DBGText(col,row,buffer,colour,background);
}

/**
 * @brief      A register's name and value.
 */
static void _DBGRegister(int col,int row,const char *name,uint16_t value) {
    _DBGText(col,row,name,DBG_ADDRESS,DBG_BACKGROUND);
    _DBGHex(col + 3,row,value,4,DBG_DATA,DBG_BACKGROUND);
}

static uint64_t frameStart = 0;                                                     // The cycle count when this frame began

/**
 * @brief      The machine calls this when each frame begins.
 */
void DBGNewFrame(void) { frameStart = cpu86.totalCycles; }

static void _Cycles(int col,int row) {                                              // Since then (a reset can put the count back)
    char buffer[12];
    const uint64_t now = cpu86.totalCycles;
    snprintf(buffer,sizeof(buffer),"%u",(unsigned)(now < frameStart ? now : now - frameStart));
    _DBGText(col,row,buffer,DBG_DATA,DBG_BACKGROUND);
}

/**
 * @brief      Fill the grid with the debugger screen.
 */
void DBGDrawScreen(void) {
    for (int row = 0;row < GRID_HEIGHT;row++) {
        for (int col = 0;col < GRID_WIDTH;col++) {
            work[row][col].character = ' ';
            work[row][col].colours = DBG_BACKGROUND;
        }
    }

    char buffer[64];
    uint16_t segment = dbg.codeSegment,offset = dbg.codeOffset;                     // Disassembly
    for (int row = 0;row < CODE_LINES;row++) {
        int32_t physical = (int32_t)CPU86Physical(segment,offset);
        bool isPC = (segment == cpu86.seg[CPU86_CS] && offset == cpu86.ip);
        int colour = isPC ? DBG_HIGHLIGHT : DBG_ADDRESS;
        int background = (physical == dbg.breakpoint) ? DBG_BREAKPOINT : DBG_BACKGROUND;
        _DBGHex(0,row,segment,4,colour,background);
        _DBGText(4,row,":",colour,background);
        _DBGHex(5,row,offset,4,colour,background);
        int size = DBGDisassemble(segment,offset,buffer);
        buffer[CODE_WIDTH] = '\0';
        _DBGText(10,row,buffer,isPC ? DBG_HIGHLIGHT : DBG_DATA,DBG_BACKGROUND);
        offset += size;
    }

    static const char *general[8] = { "AX","BX","CX","DX","SI","DI","BP","SP" };    // Registers
    static const int generalNumber[8] = { CPU86_AX,CPU86_BX,CPU86_CX,CPU86_DX,CPU86_SI,CPU86_DI,CPU86_BP,CPU86_SP };
    for (int i = 0;i < 8;i++) _DBGRegister(RIGHT_COLUMN,i,general[i],cpu86.r.w[generalNumber[i]]);
    _DBGRegister(RIGHT_COLUMN + 9,0,"CS",cpu86.seg[CPU86_CS]);
    _DBGRegister(RIGHT_COLUMN + 9,1,"DS",cpu86.seg[CPU86_DS]);
    _DBGRegister(RIGHT_COLUMN + 9,2,"ES",cpu86.seg[CPU86_ES]);
    _DBGRegister(RIGHT_COLUMN + 9,3,"SS",cpu86.seg[CPU86_SS]);
    _DBGRegister(RIGHT_COLUMN + 9,4,"IP",cpu86.ip);
    _DBGRegister(RIGHT_COLUMN + 9,5,"FL",cpu86.flags);

    static const char flagNames[] = "ODITSZAPC";                                    // Flags : the letter if set
    static const uint16_t flagBits[9] = { CPU86_F_OF,CPU86_F_DF,CPU86_F_IF,CPU86_F_TF,CPU86_F_SF,
                                          CPU86_F_ZF,CPU86_F_AF,CPU86_F_PF,CPU86_F_CF };
    for (int i = 0;i < 9;i++) {
        char f[2] = { (cpu86.flags & flagBits[i]) ? flagNames[i] : '-','\0' };
        _DBGText(RIGHT_COLUMN + i * 2,9,f,DBG_DATA,DBG_BACKGROUND);
    }

    _DBGText(RIGHT_COLUMN,10,"CYC",DBG_ADDRESS,DBG_BACKGROUND);                     // Cycles, the breakpoint, HALT
    _Cycles(RIGHT_COLUMN + 4,10);
    _DBGText(RIGHT_COLUMN,11,"BRK",DBG_ADDRESS,DBG_BACKGROUND);
    if (dbg.breakpoint >= 0) _DBGHex(RIGHT_COLUMN + 4,11,(uint32_t)dbg.breakpoint,5,DBG_DATA,DBG_BACKGROUND);
    else _DBGText(RIGHT_COLUMN + 4,11,"-----",DBG_DATA,DBG_BACKGROUND);
    if (cpu86.halted) _DBGText(RIGHT_COLUMN + 11,11,"HALT",DBG_HIGHLIGHT,DBG_BACKGROUND);

    uint8_t mask = 0;                                                               // The interrupt controller
    static const uint8_t sourceBit[P186_SOURCES] = { 0x01,0x04,0x08,0x10,0x20,0x40,0x80 };
    for (int s = 0;s < P186_SOURCES;s++) if (p186.sourceControl[s] & 0x0008) mask |= sourceBit[s];
    _DBGText(RIGHT_COLUMN,13,"ISR",DBG_ADDRESS,DBG_BACKGROUND);
    _DBGHex(RIGHT_COLUMN + 4,13,p186.inService,2,DBG_DATA,DBG_BACKGROUND);
    _DBGText(RIGHT_COLUMN + 7,13,"MSK",DBG_ADDRESS,DBG_BACKGROUND);
    _DBGHex(RIGHT_COLUMN + 11,13,mask,2,DBG_DATA,DBG_BACKGROUND);
    _DBGText(RIGHT_COLUMN + 14,13,(cpu86.lines & CPU86_LINE_INTR) ? "INTR" : "",DBG_HIGHLIGHT,DBG_BACKGROUND);
    _DBGText(RIGHT_COLUMN,14,"TMR",DBG_ADDRESS,DBG_BACKGROUND);                     // The timers' counts (a * if running)
    for (int t = 0;t < 3;t++) {
        _DBGHex(RIGHT_COLUMN + 4 + t * 6,14,p186.timer[t].count,4,DBG_DATA,DBG_BACKGROUND);
        if (p186.timer[t].control & 0x8000) _DBGText(RIGHT_COLUMN + 8 + t * 6,14,"*",DBG_HIGHLIGHT,DBG_BACKGROUND);
    }

    uint32_t a = dbg.dataAddress;                                                   // Memory
    for (int row = CODE_LINES + 1;row < CODE_LINES + 1 + MEMORY_LINES;row++) {
        _DBGHex(MEMORY_COLUMN,row,a,5,DBG_ADDRESS,DBG_BACKGROUND);
        for (int col = 0;col < MEMORY_BYTES;col++) {
            uint8_t c = DBGMachinePeek(a);
            _DBGHex(MEMORY_COLUMN + 7 + col * 3,row,c,2,DBG_DATA,DBG_BACKGROUND);
            char ch[2] = { (char)((c >= 0x20 && c < 0x7F) ? c : '.'),'\0' };
            _DBGText(MEMORY_COLUMN + 8 + MEMORY_BYTES * 3 + col,row,ch,DBG_DATA,DBG_BACKGROUND);
            a = (a + 1) & 0xFFFFF;
        }
    }

    for (int row = 0;row < GRID_HEIGHT;row++) {                                     // Copy the changes to the screen.
        for (int col = 0;col < GRID_WIDTH;col++) {
            if (work[row][col].character != dbgGrid[row][col].character ||
                        work[row][col].colours != dbgGrid[row][col].colours) dbgGrid[row][col] = work[row][col];
        }
    }
}
