// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      controllers.c
//      Purpose :   The mouse and joysticks in the keyboard's two connectors
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The keyboard has two connectors, the same as each other, which its 8749 reads every
//      20ms or so (its ROM, 236-298). It selects one, with P2 bit 5 low (the left one, the
//      BIOS's device A) or P2 bit 7 low (the right one, device B), and reads its bus four
//      times :
//
//          P2 bit 4        High : the X axis ; low : the Y axis
//          P2 bit 3        High : the low half of it ; low : the high half
//          Bus bits 0-3    That half
//          Bus bits 4-5    Buttons 1 and 2, low when pressed
//
//      A mouse gives how far it has moved on each axis since it was last read, a signed byte
//      (right and down are positive). A joystick gives its switches, low when closed, for
//      either half of either axis : bit 0 up, 1 down, 2 left, 3 right.
//
//      The 8749 sends the 8042 five bytes (60 + the buttons, A's X and Y, B's X and Y) if
//      the buttons have changed, or if any byte is one that only a mouse moving could give
//      (its halves differ), or if any is not what it was. So a mouse moving by the same
//      number each time, if that is FF, 11, 22 ..., would stop being sent. Such a movement is
//      held back for one read here (a 0 goes instead), and is in the next.
//
//      What is plugged in : the PC's mouse in the right connector and the first gamepad in
//      the left, as the Service Manual's diagnostics want them (3-7) ; mindset.cfg can have
//      them the other way round. With no gamepad, the numeric keypad is the joystick. A
//      second gamepad goes in the mouse's connector, instead of the mouse.
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset_module_local.h"
#include "hid_module.h"
#include "keyboard_module.h"
#include "usb_keycodes.h"

#define SELECT_A        (0x20)                                                      // P2, low to select each connector,
#define SELECT_B        (0x80)
#define SELECT_X        (0x10)                                                      // high for X,
#define SELECT_LOW      (0x08)                                                      // and high for the low half.

#define NOTHING         (0x3F)                                                      // Nothing closed or pressed.
#define BUTTON_1        (0x10)
#define BUTTON_2        (0x20)
#define SWITCH_UP       (0x01)
#define SWITCH_DOWN     (0x02)
#define SWITCH_LEFT     (0x04)
#define SWITCH_RIGHT    (0x08)

#define PENDING_LIMIT   (2000)                                                      // The most movement kept waiting.

static uint8_t joystick[2];                                                         // Each's switches and buttons, as read.
static bool secondPad;                                                              // The second is there (not the mouse).
static uint8_t mouseButtons;                                                        // The mouse's, as read (bits 4-5).
static int32_t pending[2];                                                          // Its movement, X and Y, in hundredths.
static uint8_t latched[2];                                                          // What it is giving now.
static int32_t injectedX,injectedY;                                                 // From MCHMoveMouse().
static uint8_t injectedButtons;

/**
 * @brief      A gamepad's switches and buttons, as the connector has them.
 */
static uint8_t _CONPad(const HIDGAMEPAD *pad) {
    uint8_t s = NOTHING;
    if (pad->dy < 0) s &= ~SWITCH_UP;
    if (pad->dy > 0) s &= ~SWITCH_DOWN;
    if (pad->dx < 0) s &= ~SWITCH_LEFT;
    if (pad->dx > 0) s &= ~SWITCH_RIGHT;
    if (pad->b || pad->y) s &= ~BUTTON_1;                                           // (The bottom and left buttons,
    if (pad->a || pad->x) s &= ~BUTTON_2;                                           // and the right and top.)
    return s;
}

/**
 * @brief      The numeric keypad as a joystick : 8 2 4 6 and the corners, 0 and . the buttons.
 */
static uint8_t _CONKeypad(void) {
    static const struct { uint8_t key,closes; } keys[] = {
        { KEY_KP8,SWITCH_UP },{ KEY_KP2,SWITCH_DOWN },{ KEY_KP4,SWITCH_LEFT },{ KEY_KP6,SWITCH_RIGHT },
        { KEY_KP7,SWITCH_UP|SWITCH_LEFT },{ KEY_KP9,SWITCH_UP|SWITCH_RIGHT },
        { KEY_KP1,SWITCH_DOWN|SWITCH_LEFT },{ KEY_KP3,SWITCH_DOWN|SWITCH_RIGHT },
        { KEY_KP0,BUTTON_1 },{ KEY_KPDOT,BUTTON_2 }
    };
    uint8_t s = NOTHING;
    for (int i = 0;i < (int)(sizeof(keys)/sizeof(keys[0]));i++) {
        if (KBDIsUSBKeyDown(keys[i].key)) s &= ~keys[i].closes;
    }
    return s;
}

/**
 * @brief      Add movement to what is waiting, at the speed mindset.cfg gives.
 */
static void _CONMoved(int axis,int32_t distance) {
    int32_t p = pending[axis] + distance * SETMouseSpeed();
    if (p > PENDING_LIMIT * 100) p = PENDING_LIMIT * 100;
    if (p < -PENDING_LIMIT * 100) p = -PENDING_LIMIT * 100;
    pending[axis] = p;
}

/**
 * @brief      Read the real mouse and gamepads : once a frame.
 */
void CONUpdate(void) {
    HIDGAMEPAD *pad = HIDReadGamepad(0);                                            // (Player 0's stand in, letters on the
    joystick[0] = (pad != NULL && pad->connected) ? _CONPad(pad) : _CONKeypad();    // keyboard, isn't used : it would type.)
    pad = HIDReadGamepad(1);
    secondPad = (pad != NULL && pad->connected);
    if (secondPad) joystick[1] = _CONPad(pad);

    int32_t dx,dy,buttons;
    static int32_t lastX = 0,lastY = 0;                                             // (It gives the total, ever.)
    int32_t x = lastX,y = lastY;
    HIDGetMouseMovement(&x,&y);
    dx = x - lastX;dy = y - lastY;
    lastX = x;lastY = y;
    HIDGetMouseStatus(NULL,NULL,&buttons);
    _CONMoved(0,dx + injectedX);_CONMoved(1,dy + injectedY);
    injectedX = injectedY = 0;
    buttons |= injectedButtons;
    mouseButtons = BUTTON_1 | BUTTON_2;
    if (buttons & 1) mouseButtons &= ~BUTTON_1;                                     // Left is 1,
    if (buttons & 4) mouseButtons &= ~BUTTON_2;                                     // right is 2.
}

/**
 * @brief      Move the mouse, as if the real one had (control.py's mouse command).
 *
 * @param[in]  dx       Right
 * @param[in]  dy       Down
 * @param[in]  buttons  Held down from now on : bit 0 left, bit 2 right
 */
void MCHMoveMouse(int32_t dx,int32_t dy,uint8_t buttons) {
    injectedX += dx;injectedY += dy;
    injectedButtons = buttons;
}

/**
 * @brief      Is a connector the mouse's ?
 */
static bool _CONIsMouse(bool left) {
    return left == SETMouseOnLeft() && !secondPad;
}

/**
 * @brief      The 8749 has changed its P2 : as it selects the mouse, the movement waiting
 *             becomes what the mouse gives, until it is selected again.
 *
 * @param[in]  was   P2 before
 * @param[in]  now   and after
 */
void CONSelect(uint8_t was,uint8_t now) {
    uint8_t fallen = was & ~now;
    if (!((fallen & SELECT_A) && _CONIsMouse(true)) && !((fallen & SELECT_B) && _CONIsMouse(false))) return;
    for (int axis = 0;axis < 2;axis++) {
        int32_t n = pending[axis] / 100;                                            // (Towards 0 : the rest waits.)
        if (n > 127) n = 127;
        if (n < -127) n = -127;
        uint8_t byte = (uint8_t)n;
        if (byte != 0 && byte == latched[axis] && (byte >> 4) == (byte & 15)) n = 0;// The 8749 wouldn't send it : next time.
        latched[axis] = (uint8_t)n;
        pending[axis] -= n * 100;
    }
}

/**
 * @brief      What the connectors selected put on the 8749's bus.
 *
 * @param[in]  p2    The 8749's P2
 *
 * @return     The 8 bits : FF if neither is selected
 */
uint8_t CONRead(uint8_t p2) {
    uint8_t bus = 0xFF;
    for (int c = 0;c < 2;c++) {
        bool left = (c == 0);
        if (p2 & (left ? SELECT_A : SELECT_B)) continue;
        if (_CONIsMouse(left)) {
            uint8_t byte = latched[(p2 & SELECT_X) ? 0 : 1];
            uint8_t half = (p2 & SELECT_LOW) ? (byte & 15) : (byte >> 4);
            bus &= 0xC0 | mouseButtons | half;
        } else {
            bus &= 0xC0 | joystick[left == SETMouseOnLeft() ? 1 : 0];               // (The second pad is in the mouse's.)
        }
    }
    return bus;
}

/**
 * @brief      The machine has been reset : no movement is waiting.
 */
void CONReset(void) {
    pending[0] = pending[1] = 0;
    latched[0] = latched[1] = 0;
    joystick[0] = joystick[1] = NOTHING;
    mouseButtons = BUTTON_1 | BUTTON_2;
    secondPad = false;
}
