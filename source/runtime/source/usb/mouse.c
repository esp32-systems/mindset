// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      mouse.c
//      Purpose :   Mouse handler
//      Date :      4th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include "runtime.h"

//
//      The window takes the mouse when it is clicked in (that click does nothing else), as
//      the Mindset's pointer goes by how far the mouse moves, and the PC's would stop at the
//      edge of the screen. The middle button, or going to another window, lets it go.
//
static bool captured = false;                                                       // The window has it.
static bool clicking = false;                                                       // The click that took it isn't over.
static float owedX = 0,owedY = 0;                                                   // Parts of a count, carried.

/**
 * @brief      Take the mouse, or let it go.
 */
static void _SYSCapture(SDL_Window *window,bool take) {
    if (take == captured) return;
    if (!SDL_SetWindowRelativeMouseMode(window,take)) return;
    captured = take;
    clicking = take;
    owedX = owedY = 0;
    SDL_SetWindowTitle(window,take ? "Mindset (middle button lets the mouse go)" : "Mindset");
}

/**
 * @brief      Send a report, as a USB mouse does.
 *
 * @param[in]  dx     Movement right
 * @param[in]  dy     and down
 * @param[in]  wheel  Wheel movement, +ve away from the user, as in the USB report.
 */
static void _SYSReport(int dx,int dy,int wheel) {
    uint8_t packet[9];                                                              // The mouse packet.
    USBREPORT report;                                                               // The report.
    SDL_MouseButtonFlags buttons = SDL_GetMouseState(NULL,NULL);
    if (buttons == 0) clicking = false;
    if (!captured || clicking) buttons = 0;

    packet[0] = dx & 0xFF;packet[1] = (dx >> 8) & 0xFF;                             // Offsets
    packet[2] = dy & 0xFF;packet[3] = (dy >> 8) & 0xFF;
    packet[4] = wheel & 0xFF;packet[5] = (wheel >> 8) & 0xFF;                       // Wheel movement
    packet[6] = (buttons & SDL_BUTTON_LMASK) ? 0xFF:0x00;                           // LMB
    packet[7] = 0x00;                                                               // (The middle one is ours.)
    packet[8] = (buttons & SDL_BUTTON_RMASK) ? 0xFF:0x00;                           // RMB

    report.type = 'M';                                                              // Build the USB report.
    report.vid = report.pid = 0;report.device = report.instance = 0;
    report.data = packet;report.length = 9;
    USBDispatchPacket(&report);
}

/**
 * @brief      Handle an SDL mouse event, or the window losing the keyboard.
 */
void SYSMouseEvent(SDL_Window *window,const SDL_Event *event) {
    int dx = 0,dy = 0,wheel = 0;
    switch (event->type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (event->button.button == SDL_BUTTON_MIDDLE) _SYSCapture(window,false);
            else _SYSCapture(window,true);
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            _SYSCapture(window,false);break;
        case SDL_EVENT_MOUSE_MOTION:
            if (!captured) return;
            owedX += event->motion.xrel;owedY += event->motion.yrel;                // SDL 3 gives floats.
            dx = (int)owedX;dy = (int)owedY;
            owedX -= (float)dx;owedY -= (float)dy;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (!captured) return;
            wheel = event->wheel.integer_y;                                         // Whole clicks, +ve away from the user.
            if (event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) wheel = -wheel;   // Undo "natural" scrolling, as USB
            break;                                                                  // reports are not flipped.
        case SDL_EVENT_MOUSE_BUTTON_UP:
            break;
        default:
            return;
    }
    _SYSReport(dx,dy,wheel);
}
