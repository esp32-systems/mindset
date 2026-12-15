// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      main.c
//      Purpose :   The Mindset emulator : start the machine (library/machine) and run it in
//                  real time, sixty frames a second.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Options (the PC only : the board has no command line ; see help.txt) :
//
//          -fast            Flat out, not in real time
//          -seconds <n>     Stop after n seconds of machine time
//          -screenshot <f>  Then save the display as a PPM file
//          -wav <file>      Record the sound
//          -noconfig        Don't read (or write) mindset.cfg, the settings
//          -trace <count>   The first instructions, in MAME's trace layout, to compare,
//                           then stop
//          -replay <file>   MAME's IN values, for that comparison
//          -listing <dir>   Disassemblies of the ROMs, and stop
//          -type <text>     Type on the keyboard (\n is RETURN), after -typedelay
//                           seconds of machine time (60 if it isn't given)
//
//      While a disk is being used (MCHDiskBusy : the 8272, or the hard disk, in the last half
//      second of the Mindset's time) it runs flat out, as -fast, on the PC and the board.
//
//      Every five seconds it logs how busy it is (the share of real time spent running the
//      machine), where the 80186 is, and the I/O done (MCHLogIOSummary) : what the BIOS is
//      waiting on, until the devices are written.
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset.h"
#include "cpu80186.h"
#include "machine.h"
#include "listing.h"
#include "control_module.h"
#ifdef CPU_DEBUGGER
#include "cpu_debugger.h"
#endif

extern const uint8_t biosRom[],supervisorRom[],keyboardRom[],soundRom[];
                                                                                                      // Made from documents/roms by the
extern const uint32_t biosRom_size,supervisorRom_size,keyboardRom_size;             // Makefile (bin2c.py).

#define FRAME_US        (1000000 / MCH_FRAMES_PER_SECOND)                           // A frame, in microseconds
#define DSK_DRIVES_OPTION (2)                                                       // -disk0, -disk1
#define BOARD_DISK      "mindset/disk0.imd"                                         // The board's drive 0, on the SD card,
#define BOARD_CARTRIDGE "mindset/cart%d.%s"                                          // and its cartridges, 1 and 2, .rom or .ram.
#ifdef RUNTIME
#define CONFIG_FILE     "mindset.cfg"                                               // The settings : in the storage directory,
#else
#define CONFIG_FILE     "mindset/mindset.cfg"                                       // or with the board's disks.
#endif
#define REPORT_FRAMES   (MCH_FRAMES_PER_SECOND * 5)                                 // Logged every five seconds

/**
 * @brief      An option's argument : the word after it, or NULL if it isn't given (and
 *             always on the board, which has no command line).
 *
 * @param[in]  name  The option
 */
static const char *_Option(const char *name) {
    for (int i = 0;i + 1 < COMArgumentCount();i++) {
        if (strcmp(COMArgument(i),name) == 0) return COMArgument(i + 1);
    }
    return NULL;
}

/**
 * @brief      Is an option without an argument given ?
 */
static bool _Flag(const char *name) {
    for (int i = 0;i < COMArgumentCount();i++) {
        if (strcmp(COMArgument(i),name) == 0) return true;
    }
    return false;
}

/**
 * @brief      -trace : run instructions one at a time, printing each before it runs with
 *             the registers, as MAME's debugger trace does (its "trace" command, with a
 *             tracelog of the registers : see documents/status.md).
 *
 * @param[in]  count  Instructions
 */
static void _TraceMAME(int count) {
    for (int i = 0;i < count;i++) {
        char text[64];
        CPU86Disassemble(cpu86.seg[CPU86_CS],cpu86.ip,MCHPeek,text);
        printf("AX=%04X CX=%04X DX=%04X BX=%04X SP=%04X BP=%04X SI=%04X DI=%04X ES=%04X SS=%04X DS=%04X %05X: %s\n",
               cpu86.r.w[CPU86_AX],cpu86.r.w[CPU86_CX],cpu86.r.w[CPU86_DX],cpu86.r.w[CPU86_BX],
               cpu86.r.w[CPU86_SP],cpu86.r.w[CPU86_BP],cpu86.r.w[CPU86_SI],cpu86.r.w[CPU86_DI],
               cpu86.seg[CPU86_ES],cpu86.seg[CPU86_SS],cpu86.seg[CPU86_DS],
               (unsigned)CPU86Physical(cpu86.seg[CPU86_CS],cpu86.ip),text);
        MCHStep();
    }
}

/**
 * @brief      The disks, -disk0 and -disk1, and the cartridges, -cart1 and -cart2 (files in
 *             the storage directory, -storage) on the PC ; on the board, BOARD_DISK and
 *             BOARD_CARTRIDGE on the SD card, those that are there.
 */
static void _InsertDisks(void) {
    if (!STGIsAvailable()) {
        LOG("No storage : no disks");
        return;
    }
    #ifdef RUNTIME
    for (int d = 0;d < DSK_DRIVES_OPTION;d++) {
        char option[8];
        snprintf(option,sizeof(option),"-disk%d",d);
        const char *name = _Option(option);
        if (name != NULL) DSKInsert(d,name);
    }
    for (int c = 0;c < CAR_SLOTS;c++) {
        char option[8];
        snprintf(option,sizeof(option),"-cart%d",c + 1);
        const char *name = _Option(option);
        if (name != NULL && !CARInsert(c,name)) LOG("%s isn't a cartridge (.rom or .ram)",name);
    }
    #else
    DSKInsert(0,BOARD_DISK);
    for (int c = 0;c < CAR_SLOTS;c++) {
        for (int k = 0;k < 2 && CARName(c)[0] == '\0';k++) {
            char name[32];
            snprintf(name,sizeof(name),BOARD_CARTRIDGE,c + 1,k == 0 ? "rom" : "ram");
            int32_t h = FSOpen(name);                                               // (Only if it is there : a .ram that
            if (h < 0) continue;                                                    // isn't would be made.)
            FSClose(h);
            CARInsert(c,name);
        }
    }
    #endif
}

#ifdef RUNTIME
/**
 * @brief      -screenshot : save the display's frame buffer as a PPM file (binary, RGB).
 *
 * @param[in]  file  The file
 */
static void _Screenshot(const char *file) {
    FILE *f = fopen(file,"wb");
    uint8_t *fb = DSPGetFrameBuffer();
    if (f == NULL || fb == NULL) {
        LOG("Can't write %s",file);
        if (f != NULL) fclose(f);
        return;
    }
    fprintf(f,"P6\n%d %d\n255\n",DSP_WIDTH,DSP_HEIGHT);
    for (int i = 0;i < DSP_WIDTH * DSP_HEIGHT;i++) {                                // The frame buffer is blue, green,
        uint8_t *p = fb + i * DSP_BYTES_PER_PIXEL;                                  // red : PPM is red, green, blue.
        fputc(p[2],f);fputc(p[1],f);fputc(p[0],f);
    }
    fclose(f);
    LOG("Screenshot : %s",file);
}
#endif

/**
 * @brief      The emulator's main program : on the board it is started by the common part
 *             (as MainApplication), on the PC by the runtime's main().
 *
 * @return     0 when the runtime is closed. Never returns on the board.
 */
int MAINPROGRAM(void) {
    DSPInitialise();                                                                // The HDMI display (or window), all black.
    HIDInitialise();                                                                // The USB keyboard, mouse and gamepads.
    STGInitialise();                                                                // The storage : the SD card (or a directory).
    LOG("Mindset emulator (%s)",COMPlatformName());

    #ifdef RUNTIME
    const char *listing = _Option("-listing");                                      // -listing : the disassemblies, and stop.
    if (listing != NULL) {
        ListingWrite(listing);
        return 0;
    }
    #endif

    MCHROMS roms = {
        .bios = biosRom,.biosSize = biosRom_size,
        .supervisor = supervisorRom,.supervisorSize = supervisorRom_size,
        .keyboard = keyboardRom,.keyboardSize = keyboardRom_size,
        .sound = soundRom
    };
    SUPUseROMs(_Flag("-realroms"));
    MCHInitialise(&roms);
    const char *wave = _Option("-wav");                                             // -wav : the sound, in a file too.
    if (wave != NULL) MCHRecordSound(wave);
    const char *replay = _Option("-replay");
    if (replay != NULL) MCHSetReplay(replay);
    MCHLoadSettings(_Flag("-noconfig") ? NULL : CONFIG_FILE);                       // The settings, and the clock.
    MCHReset();                                                                     // CS:IP = FFFF:0000
    _InsertDisks();
    const char *type = _Option("-type");
    if (type != NULL) {
        const char *delay = _Option("-typedelay");
        MCHTypeText(type,delay != NULL ? atoi(delay) : 60);
    }
    const char *trace = _Option("-trace");
    if (trace != NULL) {                                                            // -trace : then stop (it is for
        _TraceMAME(atoi(trace));                                                    // comparing, run headless).
        return 0;
    }

    bool fast = _Flag("-fast");
    const char *seconds = _Option("-seconds");                                      // -seconds : stop then (PC only)
    uint32_t stopFrame = (seconds != NULL) ? (uint32_t)(atof(seconds) * MCH_FRAMES_PER_SECOND) : 0;
    uint64_t next = COMClockMicroseconds(),busy = 0,started = next;
    uint32_t frames = 0;
    while (COMAppRunning()) {
        CTLUpdate();                                                                // Commands from the PC (control.py)
        bool stopped = MENUUpdate() || CTLIsPaused();                               // The menu (F12) open, or paused.
        uint64_t now = COMClockMicroseconds();
        if (fast || stopped || MCHDiskBusy()) next = now;                           // Flat out : no waiting, also while a
        if (now >= next && !stopped) {                                              // disk is used. (Stopped : none, and
                                                                                    // no frames.)
            if (now - next > 10 * FRAME_US) next = now;                             // Too far behind : catch up.
            next += FRAME_US;
            MCHRunFrame();
            busy += COMClockMicroseconds() - now;
            #ifdef RUNTIME
            if (stopFrame != 0 && MCHFrameCount() >= stopFrame) {                  // -seconds : done (and -screenshot).
                const char *screenshot = _Option("-screenshot");
                if (screenshot != NULL) _Screenshot(screenshot);
                DSKFlush();CARFlush();HRDFlush();
                return 0;
            }
            #endif
            if (++frames == REPORT_FRAMES) {                                        // Every five seconds.
                uint64_t elapsed = COMClockMicroseconds() - started;
                LOG("%u%% busy, %u frames in %ums, at %04X:%04X%s, line %d",
                    (unsigned)(busy * 100 / (elapsed ? elapsed : 1)),(unsigned)frames,(unsigned)(elapsed / 1000),
                    cpu86.seg[CPU86_CS],cpu86.ip,cpu86.halted ? " (halted)" : "",MCHScanline());
                MCHLogIOSummary();
                frames = 0;busy = 0;started = COMClockMicroseconds();
            }
        }
        COMUpdate();                                                                // Keep USB (and the window) going.
    }
    DSKFlush();CARFlush();HRDFlush();                                                          // Disks, and RAM, written : saved.
    return 0;
}
