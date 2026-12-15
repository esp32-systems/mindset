// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      hid_module.h
//      Purpose :   Mouse and gamepad
//      Date :      9th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
 
#pragma once
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "common_module.h"
#include "usb_module.h"
#include "keyboard_module.h"

#define HID_MAX_GAMEPADS    (4)                                                     // Players 0-3.

typedef struct _GamePad {
    bool        connected;                                                          // A gamepad (false : player 0's keyboard stand in)
    int16_t     dx,dy;                                                              // D-pad : -1, 0 or 1 (+1 right, down)
    bool        a,b,x,y;                                                            // Buttons, as on a SNES pad : A right, B bottom,
} HIDGAMEPAD;                                                                       // X top, Y left.

void HIDInitialise(void);
APIX void HIDGetMouseStatus(int32_t *px,int32_t *py,int32_t *pButtons);
APIX void HIDGetMouseMovement(int32_t *pdx,int32_t *pdy);                           // Since it was last called.
APIX int32_t HIDGetMouseWheel(void);
APIX HIDGAMEPAD *HIDReadGamepad(uint32_t player);                                  // NULL if no pad (player 0 : the keyboard)
