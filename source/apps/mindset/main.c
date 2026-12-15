// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      main.c
//      Purpose :   The Mindset emulator. For now (stage 0 of documents/plan.md) only the
//                  skeleton : it starts the display and the USB devices, fills the screen
//                  with one colour, and logs each key typed. The machine itself is added
//                  stage by stage.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset.h"

//
//      The colour the screen is filled with, $RRGGBB. A dark blue, so that a screen which
//      is working can be told from one which is off (black) at a glance.
//
#define SKELETON_COLOUR     (0x000060)

/**
 * @brief      The emulator's main program : on the board it is started by the common part
 *             (as MainApplication), on the PC by the runtime's main().
 *
 * @return     0 when the runtime is closed. Never returns on the board.
 */
int MAINPROGRAM(void) {
    DSPInitialise();                                                                // The HDMI display (or window), all black.
    HIDInitialise();                                                                // The USB keyboard, mouse and gamepads.
    LOG("Mindset emulator : skeleton (%s)",COMPlatformName());                     // Which platform this is, for the log.

    DSPFillRect(0,0,DSP_WIDTH,DSP_HEIGHT,SKELETON_COLOUR);                          // Fill the whole screen,
    DSPFlush(0,DSP_HEIGHT);                                                         // and make it show (the board's cache).

    while (COMAppRunning()) {                                                       // Until the window is closed (the PC);
        COMUpdate();                                                                // for ever on the board. Keeps USB going.
        int key = KBDGetKey();                                                      // The next key typed, 0 if none.
        if (key != 0) {                                                             // Log it : its code, and the character
            LOG("Key %d '%c'",key,(key >= ' ' && key < 127) ? key : '.');           // if it is a printable one.
        }
    }
    return 0;
}
