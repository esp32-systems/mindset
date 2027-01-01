// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      control.c
//      Purpose :   Control of the Mindset from the PC, over the serial link.
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A program on the PC (source/scripts/control.py) sends commands over the serial
//      link : on the board the USB-C port the log uses, in the runtime a TCP port (-control).
//      They are done by CTLUpdate(), between the Mindset's frames.
//
//      A command is a line of text : a word, then its arguments, separated by spaces. Every
//      number, and every name or data, is in hex (names and data as two digits a byte), so
//      nothing needs quoting. The reply is a line : "OK", perhaps followed by a space and
//      the answer, or "ERR" and a message.
//
//      HELLO                       Start : the log is turned off. OK MINDSETCONTROL <version>
//      BYE                         End : the log is turned on again (also after 10s silence).
//      STATUS                      OK <paused> <frames to run> <frames run> <typing> <disk in use>
//      DIR <dir>                   OK <entries> : each <D or F>:<size>:<name>, comma separated
//      READ <file> <offset> <n>    OK <data> : up to n bytes (n up to 4096) from offset
//      WRITE <file> <offset> <data>   Write into an existing file (extending it at its end)
//      CREATE <file>               A new empty file (replacing any)
//      DELETE <file>               Delete a file, or an empty directory
//      RENAME <old> <new>
//      MKDIR <dir>
//      MOUNT <drive> <file>        Drive 0 or 1 : a disk image (.imd, or a plain image)
//      UNMOUNT <drive>             Take the disk out (written back if it has changed)
//      DISK <drive>                OK <file> : the image in it (nothing if empty)
//      HARD                        OK <count> : the hard disks there are (/hd0 on)
//      CART <slot> <file>          Slot 0 or 1 : a cartridge (.rom or .ram ; a .ram that isn't
//                                  there is made, new)
//      UNCART <slot>               Take it out (its RAM saved)
//      INSLOT <slot>               OK <file> : what is in it (nothing if empty)
//      REGS                        OK AX BX CX DX SI DI BP SP CS DS ES SS IP FLAGS
//      SETREG <reg> <value>        Any of those
//      PEEK <address> <n>          OK <data> : up to 4096 bytes, at 20 bit addresses, as the 80186 sees them
//      POKE <address> <data>       As if the 80186 did (only RAM can be written)
//      TYPE <text>                 Type it (up to 255 characters, with -type's escapes ; wait until STATUS says done)
//      MOUSE <x> <y> <buttons>     Move it (16 bits, signed), and hold its buttons (bit 0 left, bit 2 right)
//      TIME [seconds]              Set the clock (since 1970, UTC). OK <the local time, year first, decimal>
//      RUN <frames>                Run that many frames, then pause
//      RESET                       Reset it (the disks stay in)
//      PAUSE, RESUME               Stop and start it
//      KEYS <modifiers> [codes]    Hold these USB keys (hex pairs, 6 at most), until the next KEYS
//      MENU                        OK, and if the menu is open the row chosen and its text, 40 x 20
//      SOUND                       OK <data> : the last 10ms played, 16 bit samples, left, right
//      LINE <y>                    OK <count><colour>... : a line of the display (720), count 3
//                                  digits, colour 6 (red, green, blue) ; or = as the one above
//      SPEED [n]                   Speed : 1-16 times, 0 flat out. OK <speed>
//      STATS                       OK <us> <80186's cycles since the reset> <us busy> <frames> <free memory>
//      TASKS                       OK <name>:<core>:<us>, ... since the last TASKS (the board)
//

#include <string.h>
#include <ctype.h>
#include "control_module.h"
#include "mindset_module.h"
#include "cpu80186.h"
#include "clock_module.h"
#include "keyboard_module.h"
#include "sound_module.h"
#include "storage_module.h"
#include "display_module.h"

#define VERSION         (1)
#define MAX_DATA        (4096)                                                      // Bytes a command or reply carries
#define LINE_SIZE       (DSP_WIDTH * 9 + 64)                                        // (A LINE, with every pixel different)
#define TIMEOUT_MS      (10000)                                                     // Silence : the log comes back.
#define TIME_SLICE_MS   (20)                                                        // Longest CTLUpdate() runs for

static char command[LINE_SIZE];                                                     // The line coming in
static int commandLength = 0;
static char reply[LINE_SIZE];                                                       // The line going out
static uint8_t data[MAX_DATA];
static bool connected = false;
static uint32_t lastCommand;
static char typed[256];                                                             // TYPE's text (MCHTypeText keeps a pointer to it)

// *******************************************************************************************
//
//                                      Arguments
//
// *******************************************************************************************

static char *arguments[4];
static int argumentCount;

#define CTL_OWN_Zero
#define CTL_OWN_Report
#define CTL_OWN_Profile
#define CTL_OWN_Network
#define CTL_NO_Zero
#define CTL_NO_Report
#define CTL_NO_Profile
#define CTL_NO_Network
static bool waiting = false;                                                        // For the ROMs : there is no machine
static const CTLMENU *menu = NULL;
static const int segments[] = { CPU86_CS,CPU86_DS,CPU86_ES,CPU86_SS };
static const int order[] = { CPU86_AX,CPU86_BX,CPU86_CX,CPU86_DX,CPU86_SI,CPU86_DI,CPU86_BP,CPU86_SP };
#include "control_shared.h"

// *******************************************************************************************
//
//                                      Mindset commands
//
// *******************************************************************************************

/**
 * @brief      MOUNT (a disk in) and UNMOUNT (out).
 */
static void _Mount(bool in) {
    uint32_t drive;
    char name[FS_MAXFILENAMESIZE+1];
    if (!_Number(1,&drive) || drive >= 2 || (in && !_Name(2,name))) { _Error("arguments",0);return; }
    if (!in) {
        DSKEject((int)drive);
    } else if (!DSKInsert((int)drive,name)) {
        _Error("not a disk image",0);
        return;
    }
    _Reply("OK");
}

/**
 * @brief      DISK : the image in a drive.
 */
static void _Disk(void) {
    uint32_t drive;
    if (!_Number(1,&drive) || drive >= 2) { _Error("drive",0);return; }
    const char *name = DSKName((int)drive);
    _Reply("OK ");
    _AddHex((const uint8_t *)name,(int)strlen(name));
}

/**
 * @brief      CART (a cartridge in) and UNCART (out), and INSLOT : what is there.
 */
static void _Cartridge(bool in) {
    uint32_t slot;
    char name[FS_MAXFILENAMESIZE+1];
    if (!_Number(1,&slot) || slot >= CAR_SLOTS || (in && !_Name(2,name))) { _Error("arguments",0);return; }
    if (!in) {
        CAREject((int)slot);
    } else if (!CARInsert((int)slot,name)) {
        _Error("not a cartridge",0);
        return;
    }
    _Reply("OK");
}

static void _InSlot(void) {
    uint32_t slot;
    if (!_Number(1,&slot) || slot >= CAR_SLOTS) { _Error("slot",0);return; }
    const char *name = CARName((int)slot);
    _Reply("OK ");
    _AddHex((const uint8_t *)name,(int)strlen(name));
}

static void _Status(void) {
    _Reply("OK");
    _AddText(" %d",MCHIsPaused());_AddText(" %X",MCHFramesLeft());_AddText(" %X",MCHFramesRun());
    _AddText(" %d",MCHIsTyping());_AddText(" %d",MCHDiskBusy());
}

/**
 * @brief      REGS : the 80186's registers.
 */
static void _Registers(void) {
    _Reply("OK");
    for (int i = 0;i < 8;i++) _AddText(" %04X",cpu86.r.w[order[i]]);
    for (int i = 0;i < 4;i++) _AddText(" %04X",cpu86.seg[segments[i]]);
    _AddText(" %04X",cpu86.ip);
    _AddText(" %04X",cpu86.flags);
}

static void _SetRegister(void) {
    static const char *names[] = { "AX","BX","CX","DX","SI","DI","BP","SP","CS","DS","ES","SS" };
    uint32_t value;
    if (argumentCount < 3 || !_Number(2,&value) || value > 0xFFFF) { _Error("arguments",0);return; }
    char *name = arguments[1];
    for (char *p = name;*p != '\0';p++) *p = toupper(*p);
    _Reply("OK");
    for (int i = 0;i < 12;i++) {
        if (strcmp(name,names[i]) != 0) continue;
        if (i < 8) cpu86.r.w[order[i]] = value; else cpu86.seg[segments[i - 8]] = value;
        return;
    }
    if (strcmp(name,"IP") == 0) cpu86.ip = value;
    else if (strcmp(name,"FLAGS") == 0) cpu86.flags = (value & CPU86_F_MASK) | CPU86_F_FIXED;
    else _Error("register",0);
}

static void _Peek(void) {
    uint32_t address,count;
    if (!_Number(1,&address) || !_Number(2,&count) || count > MAX_DATA) { _Error("arguments",0);return; }
    for (uint32_t i = 0;i < count;i++) data[i] = MCHPeek((address + i) & 0xFFFFF);
    _Reply("OK ");
    _AddHex(data,count);
}

static void _Poke(void) {
    uint32_t address;
    int count = _Bytes(2,data,MAX_DATA);
    if (!_Number(1,&address) || count < 0) { _Error("arguments",0);return; }
    for (int i = 0;i < count;i++) MCHPoke((address + i) & 0xFFFFF,data[i]);
    _Reply("OK");
}

/**
 * @brief      TYPE : text for the keyboard (-type's escapes : \n \c \r \p).
 */
static void _Type(void) {
    int count = _Bytes(1,(uint8_t *)typed,sizeof(typed) - 1);
    if (count < 0) { _Error("text",0);return; }
    typed[count] = '\0';
    MCHTypeText(typed,0);
    _Reply("OK");
}

/**
 * @brief      MOUSE : move it, by X and Y (hex, 16 bits, signed), and hold its buttons
 *             (bit 0 left, bit 2 right) from now on.
 */
static void _Mouse(void) {
    uint32_t x,y,buttons;
    if (!_Number(1,&x) || !_Number(2,&y) || !_Number(3,&buttons)) { _Error("arguments",0);return; }
    MCHMoveMouse((int16_t)x,(int16_t)y,(uint8_t)buttons);
    _Reply("OK");
}

/**
 * @brief      TIME : set the clock (seconds since 1970, UTC), or with no argument, only ask.
 *             The reply is the local time, year month day hour minute second (decimal), or
 *             nothing if it isn't known.
 */
static void _Time(void) {
    uint32_t utc;
    if (argumentCount > 1) {
        if (!_Number(1,&utc)) { _Error("arguments",0);return; }
        CLKSetTime(utc);
    }
    struct tm t;
    _Reply("OK");
    if (!CLKGetTime(&t)) return;
    _AddText(" %04u",(uint32_t)(t.tm_year + 1900));
    _AddText(" %02u",(uint32_t)(t.tm_mon + 1));
    _AddText(" %02u",(uint32_t)t.tm_mday);
    _AddText(" %02u",(uint32_t)t.tm_hour);
    _AddText(" %02u",(uint32_t)t.tm_min);
    _AddText(" %02u",(uint32_t)t.tm_sec);
}

static void _Speed(void) {
    uint32_t n;
    if (argumentCount > 1) {
        if (!_Number(1,&n) || n > MCH_MAX_SPEED) { _Error("arguments",0);return; }
        MCHSetSpeed(n);
    }
    _Reply("OK");_AddText(" %X",MCHGetSpeed());
}

static void _AddHex64(int64_t v) {                                                  // " <hex>", or " -1"
    int n = strlen(reply);
    if (v < 0) snprintf(reply + n,LINE_SIZE - n," -1");
    else snprintf(reply + n,LINE_SIZE - n," %llX",(unsigned long long)v);
}

static void _Statistics(void) {
    _Reply("OK");
    _AddHex64(COMClockMicroseconds());_AddHex64(MCHCyclesNow());_AddHex64(MCHTimeBusy());
    _AddText(" %X",MCHFramesRun());_AddText(" %X",COMGetFreeSystemMemory());
}

void CTLSetMenu(const CTLMENU *m) { menu = m; }

static void _Menu(void) {
    _Reply("OK");
    if (menu == NULL || !menu->isOpen()) return;
    _AddText(" %X ",menu->selected());
    for (int row = 0;row < menu->rows;row++) _AddHex((const uint8_t *)menu->text(row),menu->columns);
}

static void _Run(void) {
    uint32_t frames;
    if (!_Number(1,&frames)) { _Error("arguments",0);return; }
    MCHRunFrames(frames);
    _Reply("OK");
}

// *******************************************************************************************
//
//                                      Commands
//
// *******************************************************************************************

static void _Execute(void) {
    argumentCount = 0;                                                              // Split into words.
    char *p = command;
    while (*p != '\0' && argumentCount < 4) {
        while (*p == ' ') p++;
        if (*p == '\0') break;
        arguments[argumentCount++] = p;
        while (*p != ' ' && *p != '\0') p++;
        if (*p == ' ') *p++ = '\0';
    }
    if (argumentCount == 0) return;                                                 // (Blank : no reply.)
    char *word = arguments[0];
    for (char *q = word;*q != '\0';q++) *q = toupper(*q);
    if (strcmp(word,"HELLO") == 0) {
        connected = true;COMSetLogging(false);
        snprintf(reply,LINE_SIZE,"OK MINDSETCONTROL %d",VERSION);
    } else if (!connected) {                                                        // Anything else first : ignored.
        return;
    } else if (waiting && strcmp(word,"STATUS") == 0) { _Reply("OK 1 0 0 0 0");         // Paused
    } else if (waiting && !_IsForFiles(word)) { _Error("it isn't ready",0);
    } else if (strcmp(word,"BYE") == 0) { _Reply("OK"); }
    else if (strcmp(word,"STATUS") == 0) _Status();
    else if (strcmp(word,"MOUNT") == 0) _Mount(true);
    else if (strcmp(word,"UNMOUNT") == 0) _Mount(false);
    else if (strcmp(word,"DISK") == 0) _Disk();
    else if (strcmp(word,"HARD") == 0) { _Reply("OK");_AddText(" %X",(uint32_t)HRDCount()); }
    else if (strcmp(word,"CART") == 0) _Cartridge(true);
    else if (strcmp(word,"UNCART") == 0) _Cartridge(false);
    else if (strcmp(word,"INSLOT") == 0) _InSlot();
    else if (strcmp(word,"TIME") == 0) _Time();
    else if (strcmp(word,"MOUSE") == 0) _Mouse();
    else if (strcmp(word,"MENU") == 0) _Menu();
    else if (strcmp(word,"REGS") == 0) _Registers();
    else if (strcmp(word,"SETREG") == 0) _SetRegister();
    else if (strcmp(word,"PEEK") == 0) _Peek();
    else if (strcmp(word,"POKE") == 0) _Poke();
    else if (strcmp(word,"TYPE") == 0) _Type();
    else if (strcmp(word,"RUN") == 0) _Run();
    else if (strcmp(word,"SPEED") == 0) _Speed();
    else if (strcmp(word,"STATS") == 0) _Statistics();
    else if (strcmp(word,"RESET") == 0) { MCHReset();_Reply("OK"); }
    else if (strcmp(word,"PAUSE") == 0) { MCHPause(true);_Reply("OK"); }
    else if (strcmp(word,"RESUME") == 0) { MCHPause(false);_Reply("OK"); }
    else if (_SharedCommand(word)) { }
    else _Error("unknown command",0);
    strcat(reply,"\n");
    COMSerialWriteBlock((const uint8_t *)reply,strlen(reply));
    if (strcmp(word,"BYE") == 0) { connected = false;COMSetLogging(true); }
}

/**
 * @brief      Do any commands that have come in, for up to 20ms.
 */
void CTLUpdate(void) {
    uint32_t start = COMClock();
    int c;
    while (COMClock() - start < TIME_SLICE_MS && (c = COMSerialRead()) >= 0) {
        if (c == '\n' || c == '\r') {
            command[commandLength] = '\0';
            if (commandLength > 0) {
                _Execute();
                lastCommand = COMClock();                                           // (Afterwards, as some take a while.)
            }
            commandLength = 0;
        } else if (commandLength < LINE_SIZE - 1) {
            command[commandLength++] = c;
        }
    }
    if (connected && COMClock() - lastCommand > TIMEOUT_MS) {                       // Gone quiet : the log back.
        connected = false;COMSetLogging(true);
    }
}
