// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      debugger_local.h
//      Purpose :   80186 debugger internals.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once

typedef struct _DebuggerState {
    bool running;                                                                   // Running, not stopped
    bool showing;                                                                   // The debugger screen is shown
    uint16_t codeSegment,codeOffset;                                                // Top of the disassembly
    uint32_t dataAddress;                                                           // Start of the memory dump (20 bits)
    int32_t breakpoint;                                                             // The breakpoint (F9), -1 none
    int32_t stepBreakpoint;                                                         // Where step over stops, -1 none
} DEBUGGERSTATE;

extern DEBUGGERSTATE dbg;

//
//      The screen : a grid of characters, drawn by screen.c, shown by platform.c. 64
//      columns and 25 rows, with a blank one round the edge.
//
#define GRID_WIDTH      (66)
#define GRID_HEIGHT     (27)
#define CELL_WIDTH      (6)                                                         // Character cell, in font pixels (5 x 7 font)
#define CELL_HEIGHT     (8)

#define DBG_BACKGROUND  (0)                                                         // Colours (indices into dbgColours[])
#define DBG_ADDRESS     (1)
#define DBG_DATA        (2)
#define DBG_HIGHLIGHT   (3)
#define DBG_BREAKPOINT  (4)

typedef struct _DebuggerCell {
    uint8_t character;                                                              // $20-$7F
    uint8_t colours;                                                                // Foreground << 4 | background
} DBGCELL;

extern DBGCELL dbgGrid[GRID_HEIGHT][GRID_WIDTH];
extern const uint16_t dbgColours[5];                                                // 0xRGB, 4 bits each.
extern uint8_t debuggerFont[];                                                      // 5 x 7, $20-$7F

void DBGDrawScreen(void);                                                           // Fill the grid.
int DBGDisassemble(uint16_t segment,uint16_t offset,char *buffer);                  // One instruction : its length.
int32_t DBGStepOverAddress(uint16_t segment,uint16_t offset);                       // After a CALL etc. there, else -1.

//
//      The platform (platform.c).
//
void DBGPlatformStart(void);                                                        // First call of DBGExecute()
void DBGPlatformSound(bool on);                                                     // Sound on or off (stopped)
void DBGPlatformShow(void);                                                         // Show the grid, or take it off.
