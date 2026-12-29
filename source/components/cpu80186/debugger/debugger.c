// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      debugger.c
//      Purpose :   80186 debugger : keys, running, stopping, stepping and breakpoints.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
//      Adapted from the c65-emulator's 4510 debugger, which was modelled on the Neo6502
//      emulator's.
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Running, the machine runs at full speed (DBGMachineRun). The breakpoint and the step
//      over address are put in cpu86.breakAddress[], and CPU86_LINE_BREAK set, so the
//      80186 stops before an instruction at either (cpu86.breakHit). Scroll Lock is checked between
//      calls of DBGExecute(), so once a frame.
//
//      It is always on : while running, only Scroll Lock does anything (it stops the program), so a
//      program has the other keys. While stopped,
//      DBGExecute() waits here (keeping the display, USB and keys going) until it is told
//      to step or run ; F1 (reset), F2, F5, F7, F8, F9, TAB and the hex digits work then.
//

#include "common_module.h"
#include "keyboard_module.h"
#include "sound_module.h"
#include "usb_keycodes.h"
#include "cpu80186.h"
#include "cpu_debugger.h"
#include "debugger_local.h"

DEBUGGERSTATE dbg = {
    .running = true,
    .breakpoint = -1,
    .stepBreakpoint = -1
};

static bool startStopped = false,started = false;
static bool stepRequest = false,resetRequest = false,runRequest = false;
static bool runOnRelease = false;                                                   // Run when the key that asked is up.
static void (*idle)(void) = NULL;                                                   // Called while stopped
static uint32_t lastKeyCheck,lastDraw;

void DBGSetIdle(void (*function)(void)) { idle = function; }
bool DBGIsStopped(void) { return !dbg.running; }

/**
 * @brief      Start stopped, in the debugger, rather than running.
 */
void DBGStartStopped(void) {
    startStopped = true;
}

// *******************************************************************************************
//
//                                      Breakpoints
//
// *******************************************************************************************

/**
 * @brief      Give the CPU the break addresses, and turn the checking on if there are any.
 */
static void _DBGArm(void) {
    cpu86.breakAddress[0] = dbg.breakpoint;
    cpu86.breakAddress[1] = dbg.stepBreakpoint;
    if (dbg.breakpoint >= 0 || dbg.stepBreakpoint >= 0) {
        cpu86.lines |= CPU86_LINE_BREAK;
    } else {
        cpu86.lines &= ~CPU86_LINE_BREAK;
    }
}

/**
 * @brief      Turn the checking off (stopped, or stepping).
 */
static void _DBGDisarm(void) {
    cpu86.lines &= ~CPU86_LINE_BREAK;
    cpu86.breakHit = false;
}

/**
 * @brief      CS:IP as a 20 bit address.
 */
static int32_t _DBGPC(void) {
    return (int32_t)CPU86Physical(cpu86.seg[CPU86_CS],cpu86.ip);
}

// *******************************************************************************************
//
//                                  Running and stopping
//
// *******************************************************************************************

/**
 * @brief      Draw the screen, now, and show it (or take it off).
 */
static void _DBGRedraw(void) {
    DBGDrawScreen();
    DBGPlatformShow();
    lastDraw = COMClock();
}

/**
 * @return     true if the debugger's screen is on the display : the application should
 *             not draw.
 */
bool DBGIsShowing(void) {
    return dbg.showing;
}

/**
 * @brief      The code view at CS:IP.
 */
static void _DBGCodeAtPC(void) {
    dbg.codeSegment = cpu86.seg[CPU86_CS];
    dbg.codeOffset = cpu86.ip;
}

/**
 * @brief      Stop : sound off, the screen showing CS:IP.
 */
static void _DBGStop(void) {
    _DBGDisarm();
    dbg.running = false;
    dbg.stepBreakpoint = -1;
    _DBGCodeAtPC();
    DBGPlatformSound(false);
    dbg.showing = true;
    _DBGRedraw();
}

/**
 * @brief      Run one instruction (or take one interrupt), with no breakpoints.
 *
 * @return     Cycles
 */
static int _DBGStepOne(void) {
    _DBGDisarm();
    return DBGMachineStep();
}

/**
 * @brief      Start running (F5, or stepping over). If CS:IP is at a breakpoint, that
 *             instruction is run first, then the breakpoints are turned on.
 *
 * @return     Cycles run getting off the breakpoint.
 */
static int _DBGRun(void) {
    int cycles = 0;
    int32_t pc = _DBGPC();
    if (pc == dbg.breakpoint || pc == dbg.stepBreakpoint) cycles = _DBGStepOne();
    _DBGArm();
    dbg.running = true;
    dbg.showing = false;
    DBGPlatformShow();                                                              // The display back.
    DBGPlatformSound(true);
    return cycles;
}

// *******************************************************************************************
//
//                                          Keys
//
// *******************************************************************************************

static const uint8_t hexKeys[16] = {
    KEY_0,KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9,KEY_A,KEY_B,KEY_C,KEY_D,KEY_E,KEY_F
};
static volatile bool pressed[256];                                                  // Since they were last looked at : DBGKeyPressed()
static bool hit[256];                                                               // Those that were, at this look

/**
 * @brief      A key has been pressed. (This is in the keyboard's task.) It is kept until the debugger looks, so one that is
 *             let go again before that isn't missed.
 *
 * @param[in]  code  Its USB code
 */
void DBGKeyPressed(uint8_t code) { pressed[code] = true; }

/**
 * @brief      Take the keys pressed since last time, into hit[].
 */
static void _TakeKeys(void) {
    for (int i = 0;i < 256;i++) {
        hit[i] = pressed[i];
        if (hit[i]) pressed[i] = false;
    }
}

/**
 * @brief      Check the keys (at most once a millisecond), acting on those that have gone
 *             down : the keyboard state, as USB key codes, on the board and in the runtime.
 */
static void _DBGKeys(void) {
    uint32_t now = COMClock();
    if (now == lastKeyCheck) return;
    lastKeyCheck = now;
    bool keys[256];                                                                 // The keys down, by USB code.
    for (int i = 0;i < 256;i++) keys[i] = KBDIsUSBKeyDown(i);
    _TakeKeys();
    #define PRESSED(k)  (hit[k])
    bool changed = false;
    if (!dbg.running) {
        if (PRESSED(KEY_F1)) resetRequest = true;                                   // F1 : reset
        for (int i = 0;i < 16;i++) {                                                // Hex digits : into the code address
            if (PRESSED(hexKeys[i])) {                                              // (SSSS:OOOO, as 8 digits), or with
                if (KBDIsKeyDown(KBD_MODIFIER)) {                                   // SHIFT or CTRL the data address.
                    dbg.dataAddress = ((dbg.dataAddress << 4) | i) & 0xFFFFF;
                } else {
                    uint32_t a = ((uint32_t)dbg.codeSegment << 16) | dbg.codeOffset;
                    a = (a << 4) | i;
                    dbg.codeSegment = (uint16_t)(a >> 16);dbg.codeOffset = (uint16_t)a;
                }
                changed = true;
            }
        }
        if (PRESSED(KEY_F2)) { _DBGCodeAtPC();changed = true; }                     // F2 : back to CS:IP
        if (PRESSED(KEY_F5) || PRESSED(KEY_ESC) || PRESSED(KEY_SCROLLLOCK)) runOnRelease = true;
        if (runOnRelease && !keys[KEY_F5] && !keys[KEY_ESC] && !keys[KEY_SCROLLLOCK]) {
            runOnRelease = false;runRequest = true;                                 // Run once the key is up, so the
        }                                                                           // program doesn't see it.
        if (PRESSED(KEY_F7)) stepRequest = true;                                    // F7 : step
        if (PRESSED(KEY_F8)) {                                                      // F8 : step over a call
            dbg.stepBreakpoint = DBGStepOverAddress(cpu86.seg[CPU86_CS],cpu86.ip);
            if (dbg.stepBreakpoint < 0) stepRequest = true; else runRequest = true;
        }
        if (PRESSED(KEY_F9)) {                                                      // F9 : the breakpoint at the top of
            int32_t a = (int32_t)CPU86Physical(dbg.codeSegment,dbg.codeOffset);     // the code, or none if it was there.
            dbg.breakpoint = (dbg.breakpoint == a) ? -1 : a;
            changed = true;
        }
        if (PRESSED(KEY_UP) || PRESSED(KEY_DOWN)) {                                 // The memory, a screen up or down.
            dbg.dataAddress = (dbg.dataAddress + (PRESSED(KEY_UP) ? -0x60 : 0x60)) & 0xFFFFF;
            changed = true;
        }
        bool showing = !keys[KEY_TAB];                                              // TAB held : the display.
        if (showing != dbg.showing) { dbg.showing = showing;changed = true; }
    } else {
        if (PRESSED(KEY_SCROLLLOCK)) { _DBGStop();return; }
    }
    if (changed) _DBGRedraw();
}

// *******************************************************************************************
//
//                                      DBGExecute()
//
// *******************************************************************************************

/**
 * @brief      Run the machine, under the debugger.
 *
 * @param[in]  cycles  80186 cycles to run
 *
 * @return     Cycles run. When stopped it waits here, so it returns having run nothing
 *             only if the application has been closed, or when it stops.
 */
int DBGExecute(int cycles) {
    if (!started) {                                                                 // First time : set up, stopping if -debug.
        started = true;
        DBGPlatformStart();
        if (startStopped) _DBGStop();
    }
    _DBGKeys();
    int done = 0;
    while (true) {
        if (resetRequest) {                                                         // F1
            resetRequest = false;
            DBGMachineReset();
            _DBGCodeAtPC();
            if (dbg.running) _DBGArm(); else _DBGRedraw();
        }
        if (dbg.running) break;
        if (runRequest) {                                                           // F5, F8 on a call
            runRequest = false;
            done += _DBGRun();
            break;
        }
        if (stepRequest) {                                                          // F7, F8 not on a call
            stepRequest = false;
            done += _DBGStepOne();
            _DBGCodeAtPC();
            _DBGRedraw();
            return done;
        }
        if (!COMAppRunning()) return cycles;                                        // Closed : let the application end.
        COMUpdate();                                                                // Display, USB, keys.
        if (idle != NULL) idle();
        _DBGKeys();
        if (COMClock() - lastDraw >= 100) _DBGRedraw();                             // Keep it current.
    }
    done += DBGMachineRun(cycles);                                                  // Full speed.
    if (cpu86.breakHit) {                                                           // Stopped at a breakpoint.
        cpu86.breakHit = false;
        _DBGStop();
    }
    return done;
}
