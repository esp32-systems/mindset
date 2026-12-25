// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      supervisor_function.c
//      Purpose :   What the supervisory 8042 and the keyboard's 8749 do, without their ROMs.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Written from the two programs (documents/disassembly ; the addresses here are theirs),
//      to give the 80186 the same bytes in the same order, at nearly the same times. The real
//      ROMs can be run instead (supervisor.c, SUPUseROMs), to compare them.
//
//      THE KEYBOARD (the 8749). Everything is done by its timer's interrupt, a tick, about
//      every 2ms. It counts ticks, and :
//
//          every 6     Looks at the 11 rows of keys. A key newly down, or up, is a code to
//                      send (80 added for up).
//          every 10    Reads the two connectors, for mice and joysticks, and sends five bytes
//                      if there is something new.
//          every 2     Sends the next byte waiting, if there is one.
//          every 1     Counts to the last key's repeat : 255 ticks, then every 25.
//
//      Bytes wait in a ring of 20. If keys fill it, it is emptied and one FF is sent.
//      Three keys at the corners of a rectangle look like four, so a row that shares two
//      columns with another has no new keys taken from it.
//
//      THE SUPERVISOR (the 8042). It has no buffer : a byte from the keyboard goes in its RAM
//      at 2C, sets bit 5 of the status, and asserts INT3, whether the last was taken or not.
//      A few bytes are its own : 70 (the keyboard has started) turns the power on, and 7E (its
//      switch) off. It keeps the time, and the alarm (bit 6 of the status), and answers the
//      80186 :
//
//          00-3F       Bits 1-0 : 0 read P1, 1 read P2, 2 and 3 the FDC's interrupt (0 or 1).
//                      Data written next goes to P1 (bit 0 clear) or P2.
//          80-BF       Read the RAM at 20 + the low bits ; data written next goes there.
//          40, 41      The key, or the alarm, has been taken. INT3 ends when both have.
//          60 (bits 6 and 5)   Turn the power off.
//
//      The real one takes about 100us to answer, and up to 2ms if a byte is coming from the
//      keyboard. This answers at once : the BIOS waits on the status, so it can't tell.
//
//      TIMING. Each of the 8749's instructions takes a fixed time, so each path through its
//      program costs the same every time it is taken : those costs are counted here (C_xxx),
//      so that its ticks, and the bytes it sends, come when the 8749's would. (Checked tick
//      by tick against its ROM, with keys, locks, mice and joysticks changing at random : the
//      same cycles, the same bytes, the same state.)
//
//      THE ONE DIFFERENCE. The real 8042 looks for a byte's start bit only between the
//      80186's commands. A byte that starts while it is answering a run of them is lost (or
//      misread, and FF is given). This takes every byte, so nothing is lost : a fault of the
//      real one is not copied.
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset_module_local.h"

#define LINES_PER_SECOND (MCH_LINES_PER_FRAME * MCH_FRAMES_PER_SECOND)

// *******************************************************************************************
//
//                                      The supervisor
//
// *******************************************************************************************

#define RAM_SIZE        (128)                                                       // Its RAM : what is at 20-3F is in
#define RAM_FLAGS       (0x20)                                                      // documents/hardware.md.
#define RAM_SECONDS     (0x22)
#define RAM_MINUTES     (0x23)
#define RAM_HOURS       (0x24)
#define RAM_WEEKDAY     (0x25)
#define RAM_DAY         (0x26)
#define RAM_MONTH       (0x27)
#define RAM_YEAR        (0x28)
#define RAM_ALARM       (0x29)                                                      // Seconds, minutes, hours.
#define RAM_KEY         (0x2C)

#define FLAG_WAKE       (0x02)                                                      // The alarm turns the power on.
#define FLAG_ALARM      (0x04)                                                      // The alarm is set.
#define FLAG_OFF_SOON   (0x08)                                                      // Turn off in a second or two.

#define STATUS_OBF      (0x01)                                                      // The status the 80186 reads : a reply
#define STATUS_COMMAND  (0x08)                                                      // (a command wasn't answered : F1, left set,)
#define STATUS_TICK     (0x10)                                                      // is there, the time is about to change,
#define STATUS_KEY      (0x20)                                                      // a key is, the alarm has gone off.
#define STATUS_ALARM    (0x40)

#define P1_OFF_BITS     (0x21)                                                      // The power off : P1 bits 0 and 5 high,
#define P1_POWER        (0x40)                                                      // 6 low.
#define P1_BLINK        (0x10)                                                      // Turned over each second, red LED off.
#define P1_SWITCH       (0x08)
#define P2_RED          (0x04)                                                      // The red LED (low is on).
#define P2_INT3         (0x80)                                                      // INT3 (low is asserted).

#define SUPERVISOR_HZ   (14318180 / 2 / 15)                                         // Its cycles a second.
#define TICK_CYCLES     (256 * 32)                                                  // Its timer, from 0 : 58 of these and one
#define LAST_TICK_CYCLES (66 * 32)                                                  // of these make a second.
#define TICKS           (59)
#define POWER_TICKS     (60)

static uint8_t ram[RAM_SIZE];
static uint8_t selected;                                                            // The last command, + 20 (its R0).
static uint8_t status;                                                              // STATUS_xxx, but OBF.
static bool unanswered;                                                             // STATUS_COMMAND.
static uint8_t reply;static bool replyWaiting;                                      // To the 80186.
static uint8_t p1,p2;                                                               // Its ports, as it drives them.
static int second;                                                                  // Ticks left of this second,
static int32_t toTick;                                                              // and cycles left of this tick.
static int powerOn;                                                                 // Ticks until the power comes on (0 : not).
static int rawBytes;                                                                // Bytes of a mouse report still to come.
static int64_t toArrive;static uint8_t arriving;                                    // A byte from the keyboard on its way, and the
                                                                                    // keyboard's cycles until it is there (0 none).
static int64_t owedSupervisor,owedKeyboard;                                         // Thousandths of a cycle, carried.

static void _SFNSetP2(uint8_t data) {
    if (data == p2) return;
    p2 = data;
    SUPWriteP2(data);                                                               // (The LEDs, module IDs and INT3.)
}

/**
 * @brief      Turn the power on, in a second (134, 1DA, 240) ; or off (24D, 139, 2C7).
 */
static void _SFNPowerOn(void) {
    powerOn = POWER_TICKS;
    _SFNSetP2(p2 & ~P2_RED);
}

static void _SFNPowerOff(void) {
    p1 = (uint8_t)((p1 & ~P1_POWER) | P1_OFF_BITS);
    _SFNSetP2(p2 | P2_RED);
}

/**
 * @brief      One more, back to a start at a limit.
 *
 * @return     true if it did.
 */
static bool _SFNCount(int address,uint8_t limit,uint8_t from) {
    if (++ram[address] != limit) return false;
    ram[address] = from;
    return true;
}

/**
 * @brief      How many days a month has, and one : 0 if there is no such month (300).
 */
static uint8_t _SFNMonthEnd(void) {
    static const uint8_t ends[16] = { 0,32,29,32,31,32,31,32,32,31,32,31,32,0,0,0 };
    uint8_t index = (uint8_t)(((ram[RAM_YEAR] & 3) << 4) + ram[RAM_MONTH]);
    if (index >= 64) return 0;                                                      // (Nothing is there in its ROM.)
    return ends[index & 15] + ((index & 0x3F) == 2 ? 1 : 0);                        // February, in years 0, 4, 8 ...
}

/**
 * @brief      A second has passed (116-1DE).
 */
static void _SFNSecond(void) {
    if (_SFNCount(RAM_SECONDS,60,0)) {
        if ((ram[RAM_FLAGS] & FLAG_OFF_SOON) == 0) {                                // (An odd use of the minute : the
            status &= ~1;                                                           // power goes off at the second one.)
        } else {
            status ^= 1;
            if ((status & 1) == 0) {
                _SFNPowerOff();
                ram[RAM_FLAGS] &= ~FLAG_OFF_SOON;
            }
        }
        if (_SFNCount(RAM_MINUTES,60,0) && _SFNCount(RAM_HOURS,24,0)) {
            _SFNCount(RAM_WEEKDAY,8,1);
            if (_SFNCount(RAM_DAY,_SFNMonthEnd(),1) && _SFNCount(RAM_MONTH,13,1)) ram[RAM_YEAR]++;
        }
    }
    status &= ~STATUS_TICK;
    if ((ram[RAM_FLAGS] & FLAG_ALARM) && memcmp(ram + RAM_SECONDS,ram + RAM_ALARM,3) == 0) {
        status |= STATUS_ALARM;
        _SFNSetP2(p2 & ~P2_INT3);
        if (ram[RAM_FLAGS] & FLAG_WAKE) _SFNPowerOn();
    }
}

/**
 * @brief      Its timer (00A-03C), and what its main loop then does.
 */
static void _SFNSupervisorTick(void) {
    toTick += TICK_CYCLES;
    if (--second == 1) {                                                            // The last is short, and the 80186 can see
        toTick += LAST_TICK_CYCLES - TICK_CYCLES;                                   // that the time is about to change.
        status |= STATUS_TICK;
        if (p2 & P2_RED) p1 ^= P1_BLINK;
    }
    if (powerOn != 0 && --powerOn == 0) p1 = (uint8_t)((p1 & ~0x20) | P1_POWER);
    if ((ram[RAM_FLAGS] & FLAG_WAKE) && (p1 & P1_SWITCH) == 0) _SFNPowerOn();
    if (second == 0) {
        second = TICKS;
        _SFNSecond();
    }
}

/**
 * @brief      A byte has come from the keyboard (232-264).
 */
static void _SFNReceive(uint8_t byte) {
    ram[RAM_KEY] = byte;
    if (rawBytes != 0) {                                                            // (A mouse's can be anything.)
        rawBytes--;
    } else if (byte == 0x70) {
        _SFNPowerOn();
        return;
    } else if (byte == 0x7E) {
        _SFNPowerOff();
        return;
    } else if ((byte & 0xF0) == 0x60) {
        rawBytes = 4;
    }
    status |= STATUS_KEY;
    _SFNSetP2(p2 & ~P2_INT3);
}

/**
 * @brief      The 80186 reads the reply (a0 0) or the status (1).
 */
uint8_t SFNHostRead(int a0) {
    if (a0 != 0) return (uint8_t)((status & 0xF0) | (replyWaiting ? STATUS_OBF : 0) | (unanswered ? STATUS_COMMAND : 0));
    replyWaiting = false;
    return reply;
}

/**
 * @brief      The 80186 writes data (a0 0) or a command (1) (278-2CF).
 */
void SFNHostWrite(int a0,uint8_t data) {
    unanswered = (a0 != 0) && (data & 0x40) != 0;
    if (a0 == 0) {
        if (selected & 0x80) ram[selected % RAM_SIZE] = data;
        else if (selected & 1) _SFNSetP2(data);
        else p1 = data;
        return;
    }
    if (toArrive > 0) {                                                             // A byte coming in : it is taken first
        toArrive = 0;                                                               // (278 : JNT0, CALL 200).
        _SFNReceive(arriving);
    }
    if (data & 0x40) {
        if (data & 0x20) { _SFNPowerOff();unanswered = false;return; }
        status &= (data & 1) ? ~STATUS_ALARM : ~STATUS_KEY;
        if ((status & (STATUS_KEY | STATUS_ALARM)) == 0) _SFNSetP2(p2 | P2_INT3);
        return;
    }
    selected = (uint8_t)(data + 0x20);
    if (selected & 0x80) reply = ram[selected % RAM_SIZE];
    else if (selected & 2) reply = FDCInterrupt() ? 0 : 1;
    else if (selected & 1) reply = p2;
    else reply = p1 & SUPReadP1();
    replyWaiting = true;
}

/**
 * @brief      Its RAM, for the time and the settings (settings.c).
 */
uint8_t *SFNRAM(void) {
    return ram;
}

// *******************************************************************************************
//
//                                      The keyboard
//
// *******************************************************************************************

#define KEYBOARD_HZ     (6000000 / 15)                                              // Its cycles a second.
#define ROWS            (11)
#define RING            (20)
#define ROW_CAPS        (6)                                                         // The two keys on the ninth column, and
#define ROW_SCROLL      (10)                                                        // the rows they are read with.
#define NINTH_COLUMN    (0x100)

//
//      The 8749's timer : a tick every 806.683 cycles on average (measured, running its ROM),
//      as its timer starts again as a tick starts, overflows 800 cycles later, and the tick is
//      taken as the instruction running then ends : so 806 or 807 cycles apart, but more if a
//      tick takes longer, as the next must wait for it to end.
//
#define CYCLES_TIMER    (806)                                                       // The whole cycles,
#define CYCLES_TIMER_FRACTION (683)                                                 // and the thousandths.
#define CYCLES_START    (962)                                                       // From the reset to the first tick,
#define CYCLES_GLITCH   (850)                                                       // and to the byte that isn't one (SFNReset).

//
//      The code of each key : its row times 8, and its column (the keyboard ROM's page 3, which
//      MOVP3 reads). The keyboard's count can go past the last key (in _SFNScan), and its ROM
//      then gives what follows the table, which is its own program : so that is here too.
//
static const uint8_t keyCodes[256] = {
    0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x43,0x44,0x54,0x55,0x56,0x57,0x01,0x02,
    0x3B,0x3C,0x3D,0x3E,0x3F,0x40,0x41,0x42,0x0B,0x0C,0x0D,0x29,0x2B,0x52,0x49,0x58,
    0x0F,0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19,0x1A,0x1B,0x0E,0x53,0x51,
    0x00,0x1D,0x1E,0x1F,0x20,0x21,0x22,0x23,0x24,0x25,0x26,0x27,0x28,0x1C,0x47,0x48,
    0x4F,0x38,0x2A,0x2C,0x2D,0x2E,0x2F,0x30,0x31,0x32,0x33,0x34,0x35,0x36,0x37,0x4B,
    0x50,0x4D,0x39,0x00,0x00,0x00,0x00,0x00,0x00,0xFB,0xC6,0x71,0xCB,0xFB,0x96,0x71,
    0xFF,0xA8,0xB9,0x34,0xF1,0xA0,0xBB,0x19,0x74,0xB7,0xF8,0xAF,0xDE,0x96,0x71,0x24,
    0x3F,0x83,0xFE,0xDF,0xC6,0xA5,0xFE,0xA8,0xF0,0xBA,0x08,0x85,0x8A,0x40,0x74,0xC0,
    0x9A,0xBF,0x74,0xC0,0x00,0x00,0x67,0xF6,0x8D,0x9A,0xBF,0x64,0x91,0x8A,0x40,0x95,
    0x00,0x74,0xC0,0xEA,0x86,0xB6,0x9B,0x9A,0xBF,0x64,0x9D,0x8A,0x40,0x74,0xC0,0x9A,
    0xBF,0x74,0xB7,0xF8,0xAE,0x83,0xC5,0xBE,0x20,0xBF,0x33,0xB8,0x20,0xBA,0x14,0x23,
    0x7E,0xA0,0x18,0xEA,0xB1,0x15,0x93,0x18,0xF8,0xD3,0x34,0x96,0xBF,0xB8,0x20,0x83,
    0xBC,0x19,0xEC,0xC2,0x83,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF
};
static const uint8_t lockCodes[2] = { 0x3A,0x46 };                                  // CAPS LOCK and SCROLL LOCK.

static uint8_t ring[RING];                                                          // Bytes to send : the next is taken from
static int ringOut,ringIn;                                                          // ringOut, and the next put in at ringIn.
static int toScan,toMouse,toSend;                                                   // Ticks until each is done.
static uint8_t keys[ROWS];                                                          // The keys down, as last sent.
static uint8_t locks;                                                               // The two locks (bits 0, 1).
static uint8_t lastKey;                                                             // The key that repeats,
static int toRepeat;                                                                // and the ticks until it does (0 : none).
static uint8_t mice[5];                                                             // The last report read.
static int64_t toKeyboardTick;                                                      // Cycles.
static int tickFraction;                                                            // Thousandths of a cycle (CYCLES_TIMER_FRACTION).

//
//      The cycles the 8749 takes. Every instruction's time is fixed (conditional jumps
//      included), so each path through its program costs the sum of its instructions, and
//      these are those sums, from the ROM. The addresses say which instructions. They matter
//      when it has much to do : a tick that runs over CYCLES_TIMER delays the next.
//
#define C_PUT           (8)                                                         // 3B7-3BF : the ring's next place,
#define C_PUT_WRAP      (2)                                                         // and 3BD, back to its start.
#define C_TICK          (14)                                                        // The interrupt, 007-011,
#define C_TICK_SCAN     (6)                                                         // 013-018 (but the scan),
#define C_TICK_MOUSE_IF (3)                                                         // 019-01A,
#define C_TICK_MOUSE    (6)                                                         // 01C-021 (but the connectors),
#define C_TICK_SEND_IF  (3)                                                         // 022-023,
#define C_TICK_SEND     (5)                                                         // 025-028 (but the sending),
#define C_TICK_END      (5)                                                         // 02A-02D (but the repeat).
#define C_SCAN_HEAD     (237)                                                       // 100-128 : the rows read,
#define C_SCAN_ROW      (14)                                                        // 12A-12C, 15A-162 : each row (but 15A-162,
#define C_SCAN_ROW_END  (10)                                                        // not done when the ring fills),
#define C_SCAN_TAIL     (38)                                                        // 164-1A6 : the locks (none changed).
#define C_ROW_CHANGED   (3)                                                         // 12E-12F
#define C_ROW_PRESSED   (4)                                                         // 131, 133 (but the ghost check)
#define C_ROW_SENT      (10)                                                        // 135-13D, and the CALL
#define C_ROW_RELEASED  (10)                                                        // 14E-156, and the CALL,
#define C_ROW_RELEASE_IF (5)                                                        // and 149-14C before it.
#define C_OVERFLOW      (12)                                                        // 13F-147, 1A6 : the ring filled (and 158, 2,
                                                                                    // first if it was by a release).
#define C_LOCK          (9)                                                         // 182-189 or 194-19B, a lock changed (2 less if
                                                                                    // it is now down ; and 16E or 176, 2, if it is).
#define C_GHOST         (21)                                                        // 1A7-1AC, 1C9-1D5 (or 1D6-1E3 : 1 more)
#define C_GHOST_FIRST   (1)                                                         // 1AE, when it is the first row
#define C_GHOST_ROW     (4)                                                         // 1AF-1B1 for another row,
#define C_GHOST_NEXT    (10)                                                        // then 1BE-1C7 to the next
#define C_GHOST_SKIP    (1)                                                         // 1C3, the row itself skipped
#define C_GHOST_BOTH    (3)                                                         // 1B3-1B4 : the two share columns
#define C_GHOST_BIT     (3)                                                         // 1B6-1B7 a bit, then 1BC (2) for a 0, or
                                                                                    // 1B9 (2) for a 1, then 1BB-1BC (3) if it
                                                                                    // is the first.
#define C_KEY_ZERO      (7)                                                         // 200-205, a column with no key
#define C_KEY           (32)                                                        // 200-22E, a key (but the put)
#define C_KEY_PRESSED   (3)                                                         // 220-221 ; or 215-21E released,
#define C_KEY_RELEASED  (10)                                                        // and 218 if it was the last pressed.
#define C_KEY_LAST      (2)
#define C_KEY_MORE      (3)                                                         // 230-231 ; or 233-235, the last.
#define C_KEY_END       (4)
#define C_MICE          (217)                                                       // 236-25C : both read, and nothing new ;
#define C_MICE_SEND     (43)                                                        // or sent (25D-26E, but the puts), less what
#define C_MICE_UNSEEN   (2)                                                         // is then not done : 24B,
#define C_MICE_BYTE     (13)                                                        // and 24D-258 for each byte not looked at.
#define C_SEND_NONE     (6)                                                         // 372-374, 3A5 : nothing to send ;
#define C_SEND          (718)                                                       // 372-3A5, one (but the put), 2 less if it
                                                                                    // has an odd number of ones.
#define C_REPEAT_NONE   (5)                                                         // 359-35A, 371
#define C_REPEAT_COUNT  (9)                                                         // 359-35E, 371
#define C_REPEAT        (24)                                                        // 359-371, repeated (but the put)

/**
 * @brief      Put a byte in the ring.
 *
 * @return     The cycles it took (3B7).
 */
static int _SFNPut(uint8_t byte) {
    ring[ringIn] = byte;
    ringIn = (ringIn + 1) % RING;
    return C_PUT + (ringIn == 0 ? C_PUT_WRAP : 0);
}

/**
 * @brief      The ring has been filled, so it looks empty : make it so, but for an FF (13F).
 *
 * @return     true if it was.
 */
static bool _SFNOverflowed(void) {
    if (ringIn != ringOut) return false;
    ring[0] = 0xFF;
    ringOut = 0;ringIn = 1;
    return true;
}

/**
 * @brief      Does a row have two keys in the same columns as another's (1A7) ? The rows are
 *             looked at in order, and it stops at the first that does.
 *
 * @param[out] cycles  Added to : what it took
 */
static bool _SFNGhosts(const uint8_t *down,int row,int *cycles) {
    *cycles += C_GHOST + (row == 0 ? C_GHOST_FIRST : 0);                           // (Its CALL is in C_ROW_PRESSED.)
    for (int r = 0;r < ROWS;r++) {
        if (r == row) continue;
        *cycles += C_GHOST_ROW + C_GHOST_NEXT + (r + 1 == row ? C_GHOST_SKIP : 0);
        uint8_t both = down[r] & down[row];
        if (both == 0) continue;
        *cycles += C_GHOST_BOTH;
        int ones = 0;
        for (int c = 0;c < 8;c++) {                                                 // (Bit by bit, to the second one.)
            *cycles += C_GHOST_BIT + 2;
            if ((both & (1 << c)) == 0) continue;
            if (++ones == 2) {                                                      // (Not to the next row ; and 1D6-1E3 is
                *cycles += 1 - C_GHOST_NEXT - (r + 1 == row ? C_GHOST_SKIP : 0);    // 1 longer than 1C9-1D5.)
                return true;
            }
            *cycles += 3;
        }
    }
    return false;
}

/**
 * @brief      Put in the codes for a row's keys (200).
 *
 * @param[in]      columns  The keys
 * @param[in]      pressed  or released
 * @param[in,out]  code     The count : column 0 is there, and it is left at the last key.
 * @param[out]     cycles   Added to : what it took
 *
 * @return     true if that filled the ring.
 */
static bool _SFNKeys(uint8_t columns,bool pressed,uint8_t *code,int *cycles) {
    uint8_t base = *code;
    for (int c = 0;c < 8 && (columns >> c) != 0;c++) {
        if ((columns & (1 << c)) == 0) {
            *cycles += C_KEY_ZERO;
            continue;
        }
        *code = (uint8_t)(base + c);
        uint8_t key = keyCodes[*code];
        *cycles += C_KEY;
        if (pressed) {
            lastKey = key;toRepeat = 255;
            *cycles += C_KEY_PRESSED;
        } else {
            *cycles += C_KEY_RELEASED;
            if (key == lastKey) { toRepeat = 0;*cycles += C_KEY_LAST; }
            key |= 0x80;
        }
        *cycles += _SFNPut(key) + (((columns >> c) > 1) ? C_KEY_MORE : C_KEY_END);
    }
    return _SFNOverflowed();
}

/**
 * @brief      Look at the keys (100-1A6).
 *
 * @return     The cycles it took.
 */
static int _SFNScan(void) {
    int cycles = C_SCAN_HEAD;
    uint8_t down[ROWS];
    for (int r = 0;r < ROWS;r++) down[r] = (uint8_t)~SUPRowColumns(r);
    uint8_t code = 0;                                                               // (R4 : it runs on from row to row.)
    for (int r = 0;r < ROWS;r++) {
        cycles += C_SCAN_ROW;
        if (down[r] != keys[r]) {
            cycles += C_ROW_CHANGED;
            uint8_t pressed = down[r] & ~keys[r];
            if (pressed != 0) {
                cycles += C_ROW_PRESSED;
                if (!_SFNGhosts(down,r,&cycles)) {
                    keys[r] |= pressed;
                    cycles += C_ROW_SENT;
                    if (_SFNKeys(pressed,true,&code,&cycles)) return cycles + C_OVERFLOW - C_SCAN_ROW_END;
                }
            }
            cycles += C_ROW_RELEASE_IF;
            uint8_t released = keys[r] & ~down[r];                                  // After a press in the same row, the count
            if (released != 0) {                                                    // goes on from the last key pressed, not
                keys[r] &= down[r];                                                 // from column 0, so the codes are wrong,
                cycles += C_ROW_RELEASED;                                           // and may go into the next row and move
                if (_SFNKeys(released,false,&code,&cycles))                                    // all the rows after it on one. The 8749
                    return cycles + 2 + C_OVERFLOW - C_SCAN_ROW_END;
            }                                                                       // does that (15A), so this does too.
        }
        code = (uint8_t)((code & 0xF8) + 8);
    }
    uint8_t now = ((SUPRowColumns(ROW_CAPS) & NINTH_COLUMN) ? 0 : 1) | ((SUPRowColumns(ROW_SCROLL) & NINTH_COLUMN) ? 0 : 2);
    cycles += C_SCAN_TAIL;
    for (int i = 0;i < 2;i++) {
        if (now & (1 << i)) cycles += 2;                                            // (16E, 176)
        if (((now ^ locks) & (1 << i)) == 0) continue;
        cycles += C_LOCK - ((now & (1 << i)) ? 2 : 0);
        cycles += _SFNPut(lockCodes[i] | ((now & (1 << i)) ? 0 : 0x80));
    }
    locks = now;
    return cycles;
}

/**
 * @brief      Read a connector (26F-29A) : its X and Y, and its buttons.
 */
static uint8_t _SFNReadConnector(uint8_t select,uint8_t *xy) {
    uint8_t idle = 0xBF,p = idle & ~select;                                         // (P2, with the serial line low.)
    CONSelect(idle,p);
    uint8_t x = CONRead(p) & 0x0F;
    x |= (uint8_t)(CONRead(p & ~0x08) << 4);
    uint8_t y = (uint8_t)(CONRead(p & ~0x18) << 4);
    uint8_t last = CONRead(p & ~0x10);
    xy[0] = x;xy[1] = y | (last & 0x0F);
    return (last >> 4) & 3;
}

/**
 * @brief      The mice and joysticks (236-2A7) : send them if the buttons have changed, or a
 *             byte has, or its halves differ (so it can't be a joystick, and is a movement).
 *             It stops looking at the first reason.
 *
 * @return     The cycles it took.
 */
static int _SFNMice(void) {
    uint8_t now[5];
    uint8_t a = _SFNReadConnector(0x20,now + 1),b = _SFNReadConnector(0x80,now + 3);
    now[0] = 0x60 | (a << 2) | b;
    int cycles = C_MICE;
    bool send = now[0] != mice[0];
    if (send) cycles -= C_MICE_UNSEEN + 4 * C_MICE_BYTE;
    for (int i = 1;i < 5 && !send;i++) {
        if ((now[i] >> 4) != (now[i] & 15)) send = true;
        else if (now[i] != mice[i]) { send = true;cycles += 4; }
        if (send) cycles -= C_MICE_UNSEEN + (4 - i) * C_MICE_BYTE + 4;
    }
    if (send) cycles += C_MICE_SEND;
    for (int i = 0;i < 5;i++) {
        mice[i] = now[i];
        if (send) cycles += _SFNPut(now[i]);
    }
    return cycles;
}

/**
 * @brief      The keyboard's timer (007-02D).
 *
 * @return     The cycles it took.
 */
static int _SFNKeyboardTick(void) {
    int cycles = C_TICK;
    if (--toScan == 0) {
        toScan = 6;
        cycles += C_TICK_SCAN + _SFNScan();
    }
    cycles += C_TICK_MOUSE_IF;
    if (--toMouse == 0) {
        toMouse = 10;
        cycles += C_TICK_MOUSE + _SFNMice();
    }
    cycles += C_TICK_SEND_IF;
    if (--toSend == 0) {
        toSend = 2;
        cycles += C_TICK_SEND;
        if (ringOut == ringIn) {
            cycles += C_SEND_NONE;
        } else {
            arriving = ring[ringOut];
            ringOut = (ringOut + 1) % RING;
            int ones = 0;
            for (int i = 0;i < 8;i++) ones += (arriving >> i) & 1;
            cycles += C_SEND - ((ones & 1) ? 2 : 0) + C_PUT + (ringOut == 0 ? C_PUT_WRAP : 0);
            toArrive = cycles;
        }
    }
    cycles += C_TICK_END;
    if (toRepeat == 0) {                                                            // (359)
        cycles += C_REPEAT_NONE;
    } else if (--toRepeat != 0) {
        cycles += C_REPEAT_COUNT;
    } else {
        cycles += C_REPEAT + _SFNPut(lastKey);
        toRepeat = 25;
        if (_SFNOverflowed()) cycles += C_OVERFLOW;                                // (36F, 2 : instead of 371's RET.)
    }
    return cycles;
}

// *******************************************************************************************
//
//                                          Running
//
// *******************************************************************************************

/**
 * @brief      Run both for a scanline.
 */
void SFNRunLine(void) {
    owedKeyboard += (int64_t)KEYBOARD_HZ * 1000 / LINES_PER_SECOND;
    int run = (int)(owedKeyboard / 1000);
    owedKeyboard -= (int64_t)run * 1000;
    if (toArrive > 0 && (toArrive -= run) <= 0) _SFNReceive(arriving);
    toKeyboardTick -= run;
    if (toKeyboardTick <= 0) {
        int took = _SFNKeyboardTick();
        int period = CYCLES_TIMER;
        tickFraction += CYCLES_TIMER_FRACTION;                                      // (806 cycles, or 807 often enough to
        if (tickFraction >= 1000) {                                                 // make the average right.)
            tickFraction -= 1000;
            period++;
        }
        toKeyboardTick += (took > period) ? took : period;
    }
    owedSupervisor += (int64_t)SUPERVISOR_HZ * 1000 / LINES_PER_SECOND;
    run = (int)(owedSupervisor / 1000);
    owedSupervisor -= (int64_t)run * 1000;
    toTick -= run;
    if (toTick <= 0) _SFNSupervisorTick();
}

/**
 * @brief      Both start (03D, 02E).
 */
void SFNReset(void) {
    memset(ram,0,sizeof(ram));
    memset(ram + 0x20,0x01,0x20);
    SETRestore(ram);                                                                // (As if it had been powered all along.)
    ram[RAM_FLAGS] = 0;
    selected = 0;status = 0;reply = 0;replyWaiting = unanswered = false;
    p1 = 0xBF;p2 = 0xFF;
    second = TICKS;toTick = TICK_CYCLES;
    powerOn = rawBytes = 0;
    owedSupervisor = owedKeyboard = 0;

    memset(ring,0x70,sizeof(ring));                                                 // 19 of these, to say that it has started.
    ringOut = 0;ringIn = RING - 1;
    toScan = 6;toMouse = 10;toSend = 1;
    memset(keys,0,sizeof(keys));
    memset(mice,0,sizeof(mice));
    locks = lastKey = 0;toRepeat = 0;
    toKeyboardTick = CYCLES_START;tickFraction = 0;
    arriving = 0;toArrive = CYCLES_GLITCH;                                          // (The line is high until the 8749 starts, so
                                                                                    // the 8042 takes it for a byte.)
}
