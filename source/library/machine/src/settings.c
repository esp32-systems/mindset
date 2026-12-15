// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      settings.c
//      Purpose :   What the Mindset remembers while it is off : its settings, and the time
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The real machine's supervisory 8042 stays powered while the Mindset is plugged in,
//      and keeps these in its RAM (read from its ROM, and the BIOS's INT EEH, AH = 08-11) :
//
//          21      0 if the time is right, 1 if it has been lost
//          22-24   Seconds, minutes, hours (0-23)
//          25      Day of the week, 1 (Sunday) to 7
//          26-28   Day (1-31), month (1-12), year
//          3D      Bit 5 the settings are valid, 6 the beeper is on, 4 a television (not a
//                  monitor), 3-2 cartridge 2's place in the order programs are looked for, and
//                  1-0 cartridge 1's (0 to 2 : the disk has the one left over)
//          3E      The screen's position
//
//      All are plain numbers, not BCD. The 8042's program fills them with 01 when it starts,
//      so then (SETRestore) they are put back : the settings from the config file, and the
//      time from the clock module. (On the board the time may come later, from the network :
//      SETUpdate puts it in then.) After that the Mindset's clock runs by itself, so a time
//      set on it (DOS's TIME) lasts until the next reset.
//
//      The year : DOS's clock driver takes 1900 + the byte, and only 80 to 127. So 2026 is
//      126, and after 2027 DOS will say 1980 whatever is done here.
//
//      The config file is text, one "name = value" a line, and # for a comment. It is written
//      when SYS CONFIG changes a setting, and at the start if there isn't one.
//
//      SHIFT held down as the machine starts ignores the file. The machine doesn't wait to
//      see (on the board, the USB keyboard takes a while to be found) : if SHIFT is down in
//      the first few seconds, it starts again with the settings it would have had without it.
//
// *******************************************************************************************
// *******************************************************************************************

#include <ctype.h>
#include "machine_local.h"
#include "clock_module.h"
#include "keyboard_module.h"
#include "usb_keycodes.h"
#include "storage_module.h"

#define RAM_TIME_LOST       (0x21)                                                  // The 8042's RAM, as above.
#define RAM_SECONDS         (0x22)
#define RAM_MINUTES         (0x23)
#define RAM_HOURS           (0x24)
#define RAM_WEEKDAY         (0x25)
#define RAM_DAY             (0x26)
#define RAM_MONTH           (0x27)
#define RAM_YEAR            (0x28)
#define RAM_SETTINGS        (0x3D)
#define RAM_POSITION        (0x3E)

#define SETTINGS_VALID      (0x20)
#define SETTINGS_BEEPER     (0x40)
#define SETTINGS_TV         (0x10)

#define DEFAULT_SETTINGS    (0x24)                                                  // A monitor, no beeper, cartridge 1,
#define DEFAULT_POSITION    (0x6D)                                                  // cartridge 2, disk ; as SYS CONFIG starts.
#define DEFAULT_ZONE        "GMT0BST,M3.5.0/1,M10.5.0"                              // The UK.
#define DEFAULT_SPEED       (50)                                                    // Today's mice count finer than 1984's.
#define DEFAULT_SERVER      "pool.ntp.org"

#define SHIFT_FRAMES        (5 * MCH_FRAMES_PER_SECOND)                             // How long SHIFT is looked for,
#define SAVE_FRAMES         (1 * MCH_FRAMES_PER_SECOND)                             // and a change must last to be saved.

#define FILE_SIZE           (2048)                                                  // The most of the file that is read.

static const char *fileName = NULL;                                                 // The config file (NULL : none).
static uint8_t settings = DEFAULT_SETTINGS,position = DEFAULT_POSITION;             // As they are now,
static uint8_t savedSettings,savedPosition;                                         // and in the file.
static char zone[64] = DEFAULT_ZONE,server[64] = DEFAULT_SERVER;
static bool mouseOnLeft = false;                                                    // The mouse's connector,
static int mouseSpeed = DEFAULT_SPEED;                                              // and its speed, a percentage.
static uint32_t timesSet;                                                           // CLKTimesSet() when the time was put in.
static uint32_t frames;                                                             // Since the start (not a reset).
static int changedFrames;                                                           // How long they have differed.
static bool ignored;                                                                // SHIFT was held.

// *******************************************************************************************
//
//                                      The config file
//
// *******************************************************************************************

static void _SETWrite(void);

/**
 * @brief      Take one setting from the file. What isn't understood is left as it was.
 */
static void _SETTake(const char *name,const char *value) {
    if (strcmp(name,"display") == 0) {
        if (strcmp(value,"tv") == 0) settings |= SETTINGS_TV;
        if (strcmp(value,"monitor") == 0) settings &= ~SETTINGS_TV;
    } else if (strcmp(name,"beeper") == 0) {
        if (strcmp(value,"on") == 0) settings |= SETTINGS_BEEPER;
        if (strcmp(value,"off") == 0) settings &= ~SETTINGS_BEEPER;
    } else if (strcmp(name,"cart1") == 0 || strcmp(name,"cart2") == 0) {
        int place = atoi(value),shift = (name[4] == '2') ? 2 : 0;
        if (place >= 1 && place <= 3) settings = (uint8_t)((settings & ~(3 << shift)) | ((place - 1) << shift));
    } else if (strcmp(name,"position") == 0) {
        char *end;
        long n = strtol(value,&end,16);
        if (end != value && n >= 0 && n <= 0xFF) position = (uint8_t)n;
    } else if (strcmp(name,"timezone") == 0) {
        snprintf(zone,sizeof(zone),"%s",value);
    } else if (strcmp(name,"mouse") == 0) {
        if (strcmp(value,"left") == 0) mouseOnLeft = true;
        if (strcmp(value,"right") == 0) mouseOnLeft = false;
    } else if (strcmp(name,"mousespeed") == 0) {
        int n = atoi(value);
        if (n >= 1 && n <= 1000) mouseSpeed = n;
    } else if (strcmp(name,"timeserver") == 0) {
        snprintf(server,sizeof(server),"%s",value);
    } else {
        LOG("%s : %s isn't a setting",fileName,name);
    }
}

bool SETMouseOnLeft(void) { return mouseOnLeft; }
int32_t SETMouseSpeed(void) { return mouseSpeed; }

/**
 * @brief      Remove the spaces at both ends of some text.
 */
static char *_SETTrim(char *text) {
    while (isspace((unsigned char)*text)) text++;
    char *end = text + strlen(text);
    while (end > text && isspace((unsigned char)end[-1])) *--end = '\0';
    return text;
}

/**
 * @brief      Read the file.
 *
 * @return     false if there isn't one.
 */
static bool _SETRead(void) {
    static char text[FILE_SIZE + 1];
    int32_t h = FSOpen((char *)fileName);
    if (h < 0) return false;
    int32_t size = FSRead(h,text,FILE_SIZE);
    FSClose(h);
    text[size > 0 ? size : 0] = '\0';
    bool complete = strstr(text,"mousespeed") != NULL;                              // (From before it had the mouse ?)
    char *line = text;
    while (line != NULL) {
        char *next = strchr(line,'\n');
        if (next != NULL) *next++ = '\0';
        char *comment = strchr(line,'#');
        if (comment != NULL) *comment = '\0';
        char *equals = strchr(line,'=');
        if (equals != NULL) {
            *equals = '\0';
            _SETTake(_SETTrim(line),_SETTrim(equals + 1));
        }
        line = next;
    }
    int cart1 = settings & 3,cart2 = (settings >> 2) & 3;
    if (cart1 == cart2) {                                                           // Two in one place : as they start.
        LOG("%s : cart1 and cart2 can't be the same",fileName);
        settings = (uint8_t)((settings & ~0x0F) | (DEFAULT_SETTINGS & 0x0F));
    }
    if (!complete) _SETWrite();                                                     // Put in what it hasn't.
    return true;
}

/**
 * @brief      Write the file.
 */
static void _SETWrite(void) {
    savedSettings = settings;savedPosition = position;                              // (Tried once, even if it fails.)
    if (fileName == NULL || !STGIsAvailable()) return;
    static char text[FILE_SIZE];
    int size = snprintf(text,sizeof(text),
        "# The Mindset's settings. SYS CONFIG (ALT-F11) changes the first five. Hold SHIFT\n"
        "# down at power up to ignore this file.\n"
        "display = %-10s # monitor or tv\n"
        "beeper = %-11s # on or off\n"
        "cart1 = %-12d # Where programs are looked for : cartridge 1 is 1st, 2nd or 3rd,\n"
        "cart2 = %-12d # cartridge 2 likewise, and the disk is the one left.\n"
        "position = %02X        # The screen's position (hex)\n"
        "mouse = %-12s # The keyboard connector it is in, right or left (the joystick has the other)\n"
        "mousespeed = %-7d # A percentage\n"
        "# The board's clock : the time zone (as POSIX's TZ), and the NTP server asked if a\n"
        "# network cable is plugged in (nothing after the = for none).\n"
        "timezone = %s\n"
        "timeserver = %s\n",
        (settings & SETTINGS_TV) ? "tv" : "monitor",(settings & SETTINGS_BEEPER) ? "on" : "off",
        (settings & 3) + 1,((settings >> 2) & 3) + 1,position,
        mouseOnLeft ? "left" : "right",mouseSpeed,zone,server);
    int32_t e = FSCreate((char *)fileName);
    int32_t h = (e < 0) ? e : FSOpen((char *)fileName);
    if (h >= 0) {
        e = FSWrite(h,text,(uint32_t)size);
        int32_t closed = FSClose(h);
        if (e == size && closed < 0) e = closed;
    } else {
        e = h;
    }
    if (e < 0) LOG("%s : can't be written (%d)",fileName,(int)e); else LOG("%s : saved",fileName);
}

/**
 * @brief      Start : read the config file (making it, if there isn't one), and start the
 *             clock. Before MCHReset(), and after STGInitialise().
 *
 * @param[in]  file  The file, or NULL to use none, and the settings as they start
 */
void MCHLoadSettings(const char *file) {
    fileName = file;
    bool found = false;
    if (fileName != NULL && STGIsAvailable()) {
        found = _SETRead();
        if (!found) _SETWrite();
    }
    savedSettings = settings;savedPosition = position;
    CLKInitialise(zone,server);
}

// *******************************************************************************************
//
//                                      The 8042's RAM
//
// *******************************************************************************************

/**
 * @brief      Put the time in the 8042's RAM, if it is known.
 */
static void _SETPutTime(uint8_t *ram) {
    struct tm t;
    timesSet = CLKTimesSet();
    if (!CLKGetTime(&t)) return;
    ram[RAM_SECONDS] = (uint8_t)(t.tm_sec > 59 ? 59 : t.tm_sec);                    // (60 : a leap second.)
    ram[RAM_MINUTES] = (uint8_t)t.tm_min;
    ram[RAM_HOURS] = (uint8_t)t.tm_hour;
    ram[RAM_WEEKDAY] = (uint8_t)(t.tm_wday + 1);
    ram[RAM_DAY] = (uint8_t)t.tm_mday;
    ram[RAM_MONTH] = (uint8_t)(t.tm_mon + 1);
    ram[RAM_YEAR] = (uint8_t)(t.tm_year <= 127 ? t.tm_year : t.tm_year % 100);      // (tm_year is from 1900, as DOS's.)
    ram[RAM_TIME_LOST] = 0;
}

/**
 * @brief      The 8042 has just reset, and lost everything : put it back.
 *
 * @param      ram   Its RAM
 */
void SETRestore(uint8_t *ram) {
    ram[RAM_SETTINGS] = settings;
    ram[RAM_POSITION] = position;
    changedFrames = 0;
    _SETPutTime(ram);
}

/**
 * @brief      Once a frame : a time that has come, settings changed on the SYS CONFIG
 *             screen, and SHIFT at power up.
 *
 * @param      ram   The 8042's RAM
 *
 * @return     true if the machine must be reset (SHIFT : the settings are now the ones it
 *             has with no file).
 */
bool SETUpdate(uint8_t *ram) {
    if (CLKTimesSet() != timesSet) _SETPutTime(ram);

    if ((ram[RAM_SETTINGS] & SETTINGS_VALID) != 0) {                                // (Not while they are being changed, or
        settings = ram[RAM_SETTINGS];                                               // the 8042 is starting.)
        position = ram[RAM_POSITION];
    }
    if (settings == savedSettings && position == savedPosition) {
        changedFrames = 0;
    } else if (++changedFrames >= SAVE_FRAMES) {
        changedFrames = 0;
        _SETWrite();
    }

    if (frames < SHIFT_FRAMES && fileName != NULL) {
        frames++;
        if (!ignored && (KBDIsUSBKeyDown(KEY_LEFTSHIFT) || KBDIsUSBKeyDown(KEY_RIGHTSHIFT))) {
            ignored = true;
            settings = savedSettings = DEFAULT_SETTINGS;                            // (Saved too : so the file is left as
            position = savedPosition = DEFAULT_POSITION;                            // it is, until one is changed.)
            LOG("SHIFT held : %s ignored",fileName);
            return true;
        }
    }
    return false;
}
