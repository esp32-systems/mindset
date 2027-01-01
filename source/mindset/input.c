// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      input.c
//      Purpose :   The emulator's own keys.
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Ctrl-F11                The menu (ALT-F12 is the Mindset's ALT-RESET)
//      F8 to F10               The Mindset's own : they aren't used here
//      Ctrl-Escape             Reset
//      Ctrl-F12                Turbo, on or off : as fast as it will go
//
//      The keyboard gives each key here as it goes down. The Mindset's keys are read by the machine
//      (supervisor.c), as are the mouse and gamepads (controllers.c). Scroll Lock is the debugger's.
//

#include "mindset.h"
#include "input.h"
#include "menu.h"
#include "usb_keycodes.h"
#ifdef CPU_DEBUGGER
#include "cpu_debugger.h"
#endif

#define ANY_CTRL        (0x11)                                                      // Modifiers' bits
#define ANY_ALT         (0x44)

static volatile bool resetWanted = false,turboWanted = false;

/**
 * @brief      A key has gone down, or up. (This is in the keyboard's handler.)
 */
static void _KeyHandler(uint8_t code,uint8_t modifiers,bool isDown) {
    const bool ctrl = (modifiers & ANY_CTRL) != 0;
    if (!isDown) return;
    #ifdef CPU_DEBUGGER
    if (DBGIsStopped()) { DBGKeyPressed(code);return; }                             // They are the debugger's.
    #endif
    if (code == KEY_F12 && ctrl) { turboWanted = true;return; }
    if (code == KEY_F12 && (modifiers & ANY_ALT) != 0 && !MENIsOpen()) return;
    if (MENKey(code)) return;
    #ifdef CPU_DEBUGGER
    DBGKeyPressed(code);
    #endif
    if (ctrl && code == KEY_ESC) resetWanted = true;
}

void INPInitialise(void) { KBDSetKeyHandler(_KeyHandler); }

void INPUpdate(void) {
    if (resetWanted) { resetWanted = false;SUPKeyboardWait();MCHReset(); }
    if (turboWanted) { turboWanted = false;MCHSetSpeed(MCHGetSpeed() == 0 ? 1 : 0); }
}
