// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      supervisor.c
//      Purpose :   The Mindset : the supervisory 8042 and the keyboard's 8749, how they are
//                  wired : to each other, to the 80186 and to the keyboard ; and running their
//                  own ROMs.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Usually their ROMs aren't run : supervisor_function.c does what they do, with much less
//      work. SUPUseROMs(true) runs them (-realroms on the PC), to compare the two. The keys,
//      INT3, the LEDs and the 80186's ports are here for both.
//
//      The wiring (documents/hardware.md, "The Supervisory 8042 and the Keyboard") :
//
//      The supervisory 8042
//          Host side       The 80186 at 8280 (A0 0 : data) and 8282 (A0 1 : status /
//                          command), on the low byte of the bus.
//          P2 bits 0-2     The yellow, green and red LEDs (low is on) : logged.
//          P2 bit 6        Low : the module bays show their ID bytes.
//          P2 bit 7        INT3 to the 80186 (low is asserted).
//          T0              The serial line from the keyboard.
//          T1              The FDC's interrupt, inverted (high until stage 7).
//          P1, P2 in       Read FF (as MAME has them).
//
//      The keyboard's 8749
//          P1, P2 bits 0-2 The 11 rows of the key matrix (low selects a row).
//          BUS, T1         The 9 columns of the rows selected (low is a key down).
//          P2 bits 5, 7    Low : the left and right connectors, for a mouse or a joystick
//                          (controllers.c).
//          P2 bit 6        The serial line to the 8042's T0.
//
//      The serial line : the keyboard sends a bit about every 60 of its machine cycles
//      (150us, two and a bit scanlines), and the 8042 polls T0 for it. Run a scanline each
//      in turn, the 8042 would see an edge up to a line late. So the keyboard runs first,
//      and each change of P2 bit 6 is kept with where it fell in the line (its cycle in
//      the line, of the cycles the keyboard ran this line) ; then the 8042 runs, and a
//      read of T0 gives the level at the same point of the line in the 8042's time.
//
//      The key matrix (the keys at each row and column) is MAME's input list, the Mindset's
//      keys put on a PC keyboard by position, but for CAPS LOCK and SCROLL LOCK : MAME has
//      them on rows 5 and 9, and the 8749's program reads them on 6 and 10 (16A-178). Those a PC keyboard hasn't : SYS CONFIG is
//      F11, RESET F12, START right ALT, BREAK right CTRL.
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset_module_local.h"
#include "keyboard_module.h"
#include "usb_keycodes.h"

#define SUPERVISOR_HZ   (14318180 / 2 / 15)                                         // Machine cycles a second
#define KEYBOARD_HZ     (6000000 / 15)
#define LINES_PER_SECOND (MCH_LINES_PER_FRAME * MCH_FRAMES_PER_SECOND)

#define ROWS            (11)                                                        // The key matrix
#define COLUMNS         (9)
#define EDGE_MAX        (64)                                                        // Serial line changes kept a line

static MCS48STATE supervisor;                                                       // The supervisory 8042 (UPI-41)
static MCS48STATE keyboard;                                                         // The keyboard's 8749 (8048 family)
static int64_t owedSupervisor,owedKeyboard;                                         // Thousandths of a cycle, carried.

static bool useROMs;                                                                // Run their ROMs, or supervisor_function.c ?
static uint16_t rowKeys[ROWS];                                                      // Each row's columns, low for a key down
static uint8_t typedKey,typedShift;                                                 // A key MCHTypeText() has down (0 none),
                                                                                    // and SHIFT or ALT with it.
static uint8_t keyboardP2;                                                          // The 8749's P2, as it drives it,
static uint8_t supervisorP2;                                                        // and the 8042's.
static bool gcpInterrupt;                                                           // The GCP's interrupt (gcp.c), which
                                                                                    // shares INT3 and reads on P1 bit 7.

//
//      The serial line, this line.
//
static bool serialStart;                                                            // Its level as the line started,
static struct { uint32_t at;bool level; } edges[EDGE_MAX];                          // and each change : the keyboard's cycle
static int edgeCount;                                                               // in the line, and the new level.
static bool serialNow;                                                              // Its level as the keyboard last left it.
static uint64_t keyboardLineStart,supervisorLineStart;                              // Each CPU's cycle count as the line began,
static uint32_t keyboardLineCycles;                                                 // and the cycles the keyboard ran in it,
static uint32_t supervisorLineCycles;                                               // and the 8042 is running in it.

static int _SUPLineCycles(int64_t *owed,int64_t hz);

// *******************************************************************************************
//
//                                      The key matrix
//
// *******************************************************************************************

//
//      The USB key at each row (0-10) and column (0-8) ; 0 for none.
//
static const uint8_t keyMatrix[ROWS][COLUMNS] = {
    { KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9,0 },
    { KEY_F9,KEY_F10,KEY_RIGHTALT,KEY_PAUSE,KEY_F11,KEY_F12,KEY_ESC,KEY_1,0 }, // START, PAUSE, SYS CONFIG, RESET (F12, with ALT)
    { KEY_F1,KEY_F2,KEY_F3,KEY_F4,KEY_F5,KEY_F6,KEY_F7,KEY_F8,0 },
    { KEY_0,KEY_MINUS,KEY_EQUAL,KEY_GRAVE,KEY_BACKSLASH,KEY_INSERT,KEY_PAGEUP,KEY_RIGHTCTRL,0 },   // ... BREAK
    { KEY_TAB,KEY_Q,KEY_W,KEY_E,KEY_R,KEY_T,KEY_Y,KEY_U,0 },
    { KEY_I,KEY_O,KEY_P,KEY_LEFTBRACE,KEY_RIGHTBRACE,KEY_BACKSPACE,KEY_DELETE,KEY_PAGEDOWN,0 },
    { 0,KEY_LEFTCTRL,KEY_A,KEY_S,KEY_D,KEY_F,KEY_G,KEY_H,KEY_CAPSLOCK },
    { KEY_J,KEY_K,KEY_L,KEY_SEMICOLON,KEY_APOSTROPHE,KEY_ENTER,KEY_HOME,KEY_UP,0 },
    { KEY_END,KEY_LEFTALT,KEY_LEFTSHIFT,KEY_Z,KEY_X,KEY_C,KEY_V,KEY_B,0 },
    { KEY_N,KEY_M,KEY_COMMA,KEY_DOT,KEY_SLASH,KEY_RIGHTSHIFT,KEY_KPASTERISK,KEY_LEFT,0 },
    { KEY_DOWN,KEY_RIGHT,KEY_SPACE,0,0,0,0,0,KEY_NUMLOCK } // PRINT SCREEN is on the keypad's *, and SCROLL LOCK on
                                                                                    // Num Lock : those two are the emulator's.
};

/**
 * @brief      Read the PC's keyboard into the matrix : once a frame (the 8749 scans it
 *             many times a frame, so it is looked up once here, not at every scan).
 */
static bool waitForRelease = false;                                                 // Until every key has gone up
void SUPKeyboardWait(void) { waitForRelease = true; }

void SUPUpdateKeys(void) {
    const bool alt = KBDIsUSBKeyDown(KEY_LEFTALT) || KBDIsUSBKeyDown(KEY_RIGHTALT);
    if (waitForRelease) {
        waitForRelease = false;
        for (int i = 0;i < 256;i++) if (KBDIsUSBKeyDown((uint8_t)i)) waitForRelease = true;
    }
    for (int r = 0;r < ROWS;r++) {
        uint16_t columns = 0x1FF;
        for (int c = 0;c < COLUMNS;c++) {
            uint8_t key = keyMatrix[r][c];
            bool real = KBDIsUSBKeyDown(key);
            if (key == KEY_F12 && !alt) real = false;                               // (F12 alone is the menu.)
            bool down = (key != 0) && ((real && !waitForRelease) || key == typedKey || key == typedShift);
            if (down) columns &= ~(1 << c);
        }
        rowKeys[r] = columns;
    }
}

/**
 * @brief      Hold a key down, or none, in the matrix : for MCHTypeText().
 *
 * @param[in]  key    The USB key (0 none)
 * @param[in]  shift  With left SHIFT
 */
void SUPTypeKey(uint8_t key,uint8_t modifier) {
    typedKey = key;
    typedShift = (key != 0) ? modifier : 0;                                         // (SHIFT, ALT, or 0.)
}

/**
 * @brief      What the 8749 reads on its columns (BUS bits 0-7, T1 bit 8) : the keys of
 *             every row selected, and the connectors selected, ANDed.
 *
 * @return     9 bits, low for a key down.
 */
static uint16_t _SUPKeyScan(void) {
    uint16_t select = (MCS48PortOutput(&keyboard,MCS48_PORT_P2) << 8) | MCS48PortOutput(&keyboard,MCS48_PORT_P1);
    uint16_t columns = 0x1FF;
    for (int r = 0;r < ROWS;r++) {
        if ((select & (1 << r)) == 0) columns &= rowKeys[r];
    }
    if ((select & 0xA000) != 0xA000) columns &= 0x100 | CONRead((uint8_t)(select >> 8));
    return columns;
}

// *******************************************************************************************
//
//                                  The keyboard's 8749 pins
//
// *******************************************************************************************

/**
 * @brief      The 8749 reads its BUS (the columns) ; its ports read as they are driven.
 */
static uint8_t _SUPKeyboardRead(MCS48STATE *cpu,int port) {
    (void)cpu;
    return (port == MCS48_PORT_BUS) ? (uint8_t)_SUPKeyScan() : 0xFF;
}

/**
 * @brief      The 8749 writes a port : a change of P2 bit 6 is a change of the serial line,
 *             kept with where in the line it fell.
 */
static void _SUPKeyboardWrite(MCS48STATE *cpu,int port,uint8_t data) {
    if (port != MCS48_PORT_P2) return;
    CONSelect(keyboardP2,data);                                                     // (The mouse is read from here.)
    keyboardP2 = data;
    bool level = (data & 0x40) != 0;
    if (level == serialNow) return;
    serialNow = level;
    if (edgeCount < EDGE_MAX) {
        edges[edgeCount].at = (uint32_t)(cpu->totalCycles - keyboardLineStart);
        edges[edgeCount].level = level;
        edgeCount++;
    }
}

/**
 * @brief      The 8749's test inputs : T1 is the ninth column ; T0 and INT aren't wired.
 */
static bool _SUPKeyboardTest(MCS48STATE *cpu,int pin) {
    (void)cpu;
    if (pin == 1) return (_SUPKeyScan() & 0x100) != 0;
    return pin != 2;
}

// *******************************************************************************************
//
//                                  The supervisory 8042 pins
//
// *******************************************************************************************

/**
 * @brief      The level of the serial line at the 8042's point in this line : the changes
 *             the keyboard made up to the same fraction of its line.
 */
static bool _SUPSerialLevel(void) {
    uint64_t here = supervisor.totalCycles - supervisorLineStart;                   // The 8042's cycle in the line.
    bool level = serialStart;
    for (int i = 0;i < edgeCount;i++) {                                             // at <= here, as fractions of each's
        if ((uint64_t)edges[i].at * supervisorLineCycles > here * keyboardLineCycles) break;  // line.
        level = edges[i].level;
    }
    return level;
}

/**
 * @brief      The 8042's test inputs : T0 the serial line, T1 the FDC's interrupt latch
 *             (inverted, low while it is set) *(MAME)*.
 */
static bool _SUPSupervisorTest(MCS48STATE *cpu,int pin) {
    (void)cpu;
    if (pin == 0) return _SUPSerialLevel();
    if (pin == 1) return !FDCInterrupt();
    return true;
}

/**
 * @brief      The 8042's ports, read : FF, but for P1 bit 7, the GCP's interrupt (low
 *             while it is asserted). The BIOS's INT3 handler asks the 8042 for its P1
 *             (host command 00, the 8042's code at 29D) and takes bit 7 low as "the GCP
 *             interrupted" (F800:1527-1535).
 */
static uint8_t _SUPSupervisorRead(MCS48STATE *cpu,int port) {
    (void)cpu;
    return (port == MCS48_PORT_P1) ? SUPReadP1() : 0xFF;
}

uint8_t SUPReadP1(void) {
    return gcpInterrupt ? 0x7F : 0xFF;
}

/**
 * @brief      INT3 : the 8042's P2 bit 7 (low asserted) or the GCP's interrupt, which
 *             share it (the Developer's Guide, table 2-1 : "Keyboard/GCP").
 */
static void _SUPUpdateINT3(void) {
    P186SetInput(3,(supervisorP2 & 0x80) == 0 || gcpInterrupt);
}

/**
 * @brief      The GCP's interrupt, asserted or cleared (gcp.c).
 */
void SUPSetGCPInterrupt(bool on) {
    gcpInterrupt = on;
    _SUPUpdateINT3();
}

/**
 * @brief      The 8042 writes a port : P2 drives the LEDs (logged as they change), the
 *             module ID mode, and INT3.
 */
static void _SUPSupervisorWrite(MCS48STATE *cpu,int port,uint8_t data) {
    (void)cpu;
    if (port == MCS48_PORT_P2) SUPWriteP2(data);
}

void SUPWriteP2(uint8_t data) {
    uint8_t changed = data ^ supervisorP2;
    supervisorP2 = data;
    if (changed & 0x07) {
        LOG("LEDs : yellow %s, green %s, red %s",(data & 1) ? "off" : "on",(data & 2) ? "off" : "on",(data & 4) ? "off" : "on");
    }
    if (changed & 0x80) _SUPUpdateINT3();                                           // INT3, low asserted.
}

/**
 * @brief      Are the module bays showing their ID bytes (the 8042's P2 bit 6 low) ?
 */
bool SUPModuleIDMode(void) {
    return (supervisorP2 & 0x40) == 0;
}

// *******************************************************************************************
//
//                                      The 80186's side
//
// *******************************************************************************************

/**
 * @brief      The 80186 reads 8280-8283 : the 8042's data (8280) or status (8282) ; the
 *             odd ports are the high byte, which nothing drives.
 */
uint8_t SUPHostRead(uint16_t port) {
    if (port & 1) return 0xFF;
    int a0 = (port >> 1) & 1;
    return useROMs ? MCS48HostRead(&supervisor,a0) : SFNHostRead(a0);
}

/**
 * @brief      The 80186 writes 8280 (data) or 8282 (a command).
 */
void SUPHostWrite(uint16_t port,uint8_t data) {
    if (port & 1) return;
    int a0 = (port >> 1) & 1;
    if (useROMs) MCS48HostWrite(&supervisor,a0,data); else SFNHostWrite(a0,data);
}

// *******************************************************************************************
//
//                                          Running
//
// *******************************************************************************************

/**
 * @brief      Run both for a scanline : the keyboard first (its serial line's changes
 *             kept), then the 8042 (which reads them in step).
 */
void SUPRunLine(void) {
    if (!useROMs) {
        SFNRunLine();
        return;
    }
    serialStart = serialNow;
    edgeCount = 0;
    keyboardLineStart = keyboard.totalCycles;
    int wanted = _SUPLineCycles(&owedKeyboard,KEYBOARD_HZ);
    MCS48Execute(&keyboard,wanted);
    keyboardLineCycles = (uint32_t)(keyboard.totalCycles - keyboardLineStart);
    owedKeyboard -= ((int64_t)keyboardLineCycles - wanted) * 1000;                  // (The last instruction may go over : it
    if (keyboardLineCycles == 0) keyboardLineCycles = 1;                            // comes off the next line.)
    supervisorLineStart = supervisor.totalCycles;
    supervisorLineCycles = (uint32_t)_SUPLineCycles(&owedSupervisor,SUPERVISOR_HZ);
    MCS48Execute(&supervisor,(int)supervisorLineCycles);
    owedSupervisor -= ((int64_t)(supervisor.totalCycles - supervisorLineStart) - supervisorLineCycles) * 1000;
}

/**
 * @brief      A CPU's cycles for the next scanline, the fraction carried.
 */
static int _SUPLineCycles(int64_t *owed,int64_t hz) {
    *owed += hz * 1000 / LINES_PER_SECOND;
    int run = (int)(*owed / 1000);
    *owed -= (int64_t)run * 1000;
    return run;
}

/**
 * @brief      Run their ROMs, or do as they do without. It takes effect at the next reset, so
 *             call it before that.
 */
void SUPUseROMs(bool on) {
    useROMs = on;
}

/**
 * @brief      The keys of a row : 9 bits, low for a key down.
 */
uint16_t SUPRowColumns(int row) {
    return rowKeys[row];
}

/**
 * @brief      Set up both chips : their ROMs and their pins. Once.
 */
void SUPInitialise(const MCHROMS *roms) {
    supervisor.kind = MCS48_UPI41;supervisor.name = "supervisor";
    supervisor.rom = roms->supervisor;supervisor.romSize = (uint16_t)roms->supervisorSize;
    supervisor.readPort = _SUPSupervisorRead;supervisor.writePort = _SUPSupervisorWrite;
    supervisor.readTest = _SUPSupervisorTest;
    keyboard.kind = MCS48_8048;keyboard.name = "keyboard";
    keyboard.rom = roms->keyboard;keyboard.romSize = (uint16_t)roms->keyboardSize;
    keyboard.readPort = _SUPKeyboardRead;keyboard.writePort = _SUPKeyboardWrite;
    keyboard.readTest = _SUPKeyboardTest;
    for (int r = 0;r < ROWS;r++) rowKeys[r] = 0x1FF;
}

//
//      The 8042 keeps the time and the settings (settings.c). The real one is always powered,
//      so it has them when the machine is turned on ; here its program starts each time, and
//      fills them with 01.
//
#define FIRST_FILLED        (0x20)                                                  // What it fills, and with what (04C),
#define LAST_FILLED         (0x3F)
#define FILLED              (0x01)
#define START_CYCLES        (20000)                                                 // Far more than it takes to get there.

/**
 * @brief      Run the 8042 until it has filled its RAM, then put back what it should have kept.
 */
static void _SUPRestore(void) {
    memset(supervisor.ram + FIRST_FILLED,0,LAST_FILLED - FIRST_FILLED + 1);
    for (int i = 0;i < START_CYCLES;i++) {
        MCS48Execute(&supervisor,1);
        if (supervisor.ram[LAST_FILLED] == FILLED) {                                // (It goes upwards.)
            SETRestore(supervisor.ram);
            return;
        }
    }
    LOG("The supervisory 8042 didn't start : no settings or time");
}

/**
 * @brief      Once a frame : the time and the settings.
 *
 * @return     true if the machine must be reset (SHIFT was held at power up).
 */
bool SUPUpdateSettings(void) {
    return SETUpdate(useROMs ? supervisor.ram : SFNRAM());
}

/**
 * @brief      Reset both : their ports all high (INT3 off, the LEDs off, the serial line
 *             high).
 */
void SUPReset(void) {
    MCS48Reset(&supervisor);
    MCS48Reset(&keyboard);
    owedSupervisor = owedKeyboard = 0;
    supervisorP2 = keyboardP2 = 0xFF;
    CONReset();
    serialNow = serialStart = true;
    edgeCount = 0;
    gcpInterrupt = false;
    P186SetInput(3,false);
    if (useROMs) _SUPRestore(); else SFNReset();
}
