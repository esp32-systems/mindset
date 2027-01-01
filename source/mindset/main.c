// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      main.c
//      Purpose :   The Mindset emulator
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Runs the Mindset in real time, a frame (a 60th of a second) at a time. Scroll Lock stops it, in the
//      debugger (the runtime's -debug starts it stopped), and Print Screen opens the menu. In the runtime
//      the options in help.txt can be given.
//
//      Every five seconds it logs how busy it is (the share of real time spent running the machine), where
//      the 80186 is, and the I/O done (MCHLogIOSummary).
//

#include "mindset.h"
#include "cpu80186.h"
#include "input.h"
#include "menu.h"
#include "roms_module.h"
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#ifdef CPU_DEBUGGER
#include "cpu_debugger.h"
#endif

static ROMFILE romFiles[] = {                                                       // In /systems/roms/mindset
    { "bios-1.7.rom",0x8000,NULL },
    { "supervisor-8042.rom",0x0800,NULL },
    { "keyboard-8749-3.0.rom",0x0800,NULL },
    { "sound-8042.rom",0x0800,NULL },
    { NULL,0,NULL }
};

#ifdef RUNTIME
#define CONFIG_FILE     "/mindset.cfg"
#else
#define CONFIG_FILE     "/software/mindset/mindset.cfg"                             // The rest of the card is for other things.
#endif
#define REPORT_US       (5000000)
#define TYPE_AFTER      (60)                                                        // Seconds, for -type : DOS has started

static const char *screenshot = NULL,*dumpFile = NULL;
static int framesOption = 0;

/**
 * @brief      An option's argument : the word after it, or NULL if it isn't given (and always on the board,
 *             which has no command line).
 */
static const char *_Option(const char *name) {
    for (int i = 0;i < COMArgumentCount();i++) if (strcmp(COMArgument(i),name) == 0) return COMArgument(i + 1);
    return NULL;
}

static bool _Flag(const char *name) {
    for (int i = 0;i < COMArgumentCount();i++) if (strcmp(COMArgument(i),name) == 0) return true;
    return false;
}

/**
 * @brief      The options that are done once the machine is there, over the settings.
 */
static void _Options(void) {
    const char *value;
    static const char *drives[] = { "-load","-disk0","-disk1" },*slots[] = { "-cart1","-cart2" };
    for (int i = 0;i < 3;i++) {
        if ((value = _Option(drives[i])) != NULL && !DSKInsert(i == 2 ? 1 : 0,value)) LOG("%s isn't a disk image",value);
    }
    for (int i = 0;i < CAR_SLOTS;i++) {
        if ((value = _Option(slots[i])) != NULL && !CARInsert(i,value)) LOG("%s isn't a cartridge (.rom or .ram)",value);
    }
    if ((value = _Option("-type")) != NULL) {
        const char *delay = _Option("-typedelay");
        MCHTypeText(value,delay != NULL ? atoi(delay) : TYPE_AFTER);
    }
    if ((value = _Option("-speed")) != NULL) MCHSetSpeed((strcasecmp(value,"max") == 0) ? 0 : atoi(value));
    if ((value = _Option("-frames")) != NULL) framesOption = atoi(value);
    screenshot = _Option("-screenshot");
    dumpFile = _Option("-dump");
}

#ifdef RUNTIME
/**
 * @brief      -trace : run instructions one at a time, printing each before it runs with the registers, as
 *             MAME's debugger does (its "trace" command, with a tracelog of the registers).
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
#endif

/**
 * @brief      Save the display, for -screenshot : a PPM file, red, green and blue bytes (the
 *             frame buffer is blue, green, red).
 *
 * @return     false if it can't be.
 */
static bool _SavePicture(void) {
    FILE *f = fopen(screenshot,"wb");
    if (f == NULL) { LOG("Can't write %s",screenshot);return false; }
    fprintf(f,"P6\n%d %d\n255\n",DSP_WIDTH,DSP_HEIGHT);
    const uint8_t *p = DSPGetFrameBuffer();
    for (int i = 0;i < DSP_WIDTH * DSP_HEIGHT;i++,p += 3) { fputc(p[2],f);fputc(p[1],f);fputc(p[0],f); }
    return fclose(f) == 0;
}

/**
 * @brief      Save memory, for -dump : all of the 80186's 1M, then its registers (AX CX DX BX SP BP SI DI, ES CS
 *             SS DS, IP and the flags, 16 bits each).
 *
 * @return     false if it can't be.
 */
static bool _SaveMemory(void) {
    FILE *f = fopen(dumpFile,"wb");
    if (f == NULL) { LOG("Can't write %s",dumpFile);return false; }
    for (uint32_t a = 0;a < 0x100000;a++) fputc(MCHPeek(a),f);
    fwrite(cpu86.r.w,1,sizeof(cpu86.r.w),f);fwrite(cpu86.seg,1,sizeof(cpu86.seg),f);
    fwrite(&cpu86.ip,1,sizeof(cpu86.ip),f);fwrite(&cpu86.flags,1,sizeof(cpu86.flags),f);
    return fclose(f) == 0;
}

/**
 * @brief      Get its ROMs, from the storage : it waits until they are there.
 *
 * @return     false if they never will be, or it is being closed.
 */
static bool _LoadROMs(MCHROMS *roms) {
    CTLSetWaiting(true);
    if (!ROMLoad("mindset",romFiles,CTLUpdate)) return false;
    CTLSetWaiting(false);
    roms->bios = romFiles[0].data;roms->biosSize = romFiles[0].size;
    roms->supervisor = romFiles[1].data;roms->supervisorSize = romFiles[1].size;
    roms->keyboard = romFiles[2].data;roms->keyboardSize = romFiles[2].size;
    roms->sound = romFiles[3].data;
    return true;
}

/**
 * @brief      Log how it is doing, every five seconds.
 */
static void _Report(void) {
    static uint64_t started = 0,busy = 0;
    static uint32_t frames = 0;
    const uint64_t elapsed = COMClockMicroseconds() - started;
    if (elapsed < REPORT_US) return;
    if (started != 0) {
        LOG("%u%% busy, %u frames in %ums, at %04X:%04X%s, line %d",(unsigned)((MCHTimeBusy() - busy) * 100 / elapsed),
            (unsigned)(MCHFramesRun() - frames),(unsigned)(elapsed / 1000),
            cpu86.seg[CPU86_CS],cpu86.ip,cpu86.halted ? " (halted)" : "",MCHScanline());
        MCHLogIOSummary();
    }
    started += elapsed;busy = MCHTimeBusy();frames = MCHFramesRun();
}

/**
 * @brief      Run the Mindset.
 *
 * @return     Never returns on the board.
 */
int MAINPROGRAM(void) {
    static MCHROMS roms;
    DSPInitialise();
    HIDInitialise();
    STGInitialise();
    if (!_LoadROMs(&roms)) return 1;
    #ifdef RUNTIME
    const char *listing = _Option("-listing");
    if (listing != NULL) { MCHWriteListings(&roms,listing);return 0; }
    const char *replay = _Option("-replay");
    if (replay != NULL) MCHSetReplay(replay);
    #endif
    static const CTLMENU menu = { MEN_ROWS,MEN_COLUMNS,MENIsOpen,MENGetSelected,MENGetText };
    CTLSetMenu(&menu);INPInitialise();
    SUPUseROMs(_Flag("-realroms"));
    MCHInitialise(&roms);
    const char *wave = _Option("-wav");
    if (wave != NULL) MCHRecordSound(wave);
    MCHLoadSettings(_Flag("-noconfig") ? NULL : CONFIG_FILE);                       // The settings, and the clock
    MCHReset();
    SETInsertMedia();
    _Options();
    #ifdef RUNTIME
    const char *trace = _Option("-trace");
    if (trace != NULL) { _TraceMAME(atoi(trace));return 0; }
    #endif
    #ifdef CPU_DEBUGGER
    DBGSetIdle(CTLUpdate);                                                          // Commands work in the debugger too.
    #endif
    LOG("Mindset : Print Screen the menu, Scroll Lock the debugger");
    MCHStartClock();
    while (COMAppRunning()) {
        CTLUpdate();                                                                // Commands from control.py
        if (MENUpdate()) { COMUpdate();continue; }                                  // It is open : the Mindset is stopped
        INPUpdate();
        const bool frame = MCHUpdate();
        if (frame && framesOption > 0 && (int)MCHFramesRun() >= framesOption) break;
        _Report();
        COMUpdate();                                                                // Keep USB (and the window) going.
    }
    DSKFlush();CARFlush();HRDFlush();                                               // Disks, and RAM, written : saved.
    if (screenshot != NULL && !_SavePicture()) return 1;
    if (dumpFile != NULL && !_SaveMemory()) return 1;
    return 0;
}
