// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      cpu_debugger.h
//      Purpose :   80186 debugger, on the board and in the runtime.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
//      Adapted from the c65-emulator's 4510 debugger (its frame, keys and screen).
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Compiled when CPU_DEBUGGER is defined (CPU_DEBUGGER = 1 in the application's
//      Makefile). The machine's MCHRunFrame() calls DBGExecute(), which runs the machine at
//      full speed through DBGMachineRun() until told to stop.
//
//      Breakpoints are 20 bit addresses the 80186 compares CS:IP with before each
//      instruction, while CPU86_LINE_BREAK is set (cpu86.breakAddress[], cpu86.breakHit) :
//      the BIOS is in ROM (in flash on the board), so it can't be patched.
//
//      It is always on : Scroll Lock stops the program. The
//      runtime's -debug option starts it stopped.
//
//      Keys, when stopped :
//          F1      Reset                       F7      Step one instruction
//          F2      Code view back to CS:IP     F8      Step over (CALL, INT, REP, LOOP)
//          F5, Esc Run                         F9      Breakpoint at the code view's top
//          0-9 A-F Into the code address (SSSS:OOOO : 8 digits set both) ; with SHIFT or
//                  CTRL, into the data address (5 digits, 20 bits).
//          TAB     Held : the Mindset's display instead.
//      Running : Scroll Lock stops (the only key it takes then).
//
//      The screen is drawn in the middle of the display's frame buffer, over what is there,
//      which is put back when it goes. While it shows, the application should not draw
//      (DBGIsShowing()).
//

#pragma once

#include <stdint.h>
#include <stdbool.h>

void DBGStartStopped(void);                                                         // Start in the debugger (-debug)
void DBGSetIdle(void (*function)(void));                                            // Called all the time while stopped
bool DBGIsStopped(void);
int DBGExecute(int cycles);                                                         // Run the machine, under the debugger
void DBGNewFrame(void);                                                             // The machine : a frame begins (CY counts from it)
bool DBGIsShowing(void);                                                            // The debugger's screen is on the display.
void DBGKeyPressed(uint8_t code);                                                   // For every key, as it goes down, that isn't the menu's

//
//      The machine's, which the debugger runs (components/mindset).
//
int DBGMachineRun(int cycles);                                                      // Run, full speed ; stops at breakpoints.
int DBGMachineStep(void);                                                           // One instruction.
void DBGMachineReset(void);                                                         // Reset.
uint8_t DBGMachinePeek(uint32_t address);                                           // Memory, no side effects.
