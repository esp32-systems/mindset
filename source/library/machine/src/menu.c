// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      menu.c
//      Purpose :   The menu (F12) : choosing the disk in each drive, and the cartridges.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk)
//
// *******************************************************************************************
// *******************************************************************************************
//
//      From the c65-emulator's disk menu, for the Mindset.
//
//      F12 opens it, over the Mindset's display, and the Mindset stops (and is silent)
//      while it is open. (ALT and F12 together are the Mindset's ALT-RESET, not this.) It
//      lists the directories and the .imd and .img files on the storage, from where the
//      drive's disk is, and "(no disk)". For the cartridge slots, the .rom and .ram files.
//
//          Up, down, Page Up, Page Down    Move
//          Return                          Put the disk in the drive (or go into the
//                                          directory ; "(no disk)" takes it out)
//          Tab                             The next : drive A, drive B, cartridge 1, cartridge 2
//          R                               Reset the Mindset (the disks stay in)
//          F12, Escape or Backspace        Close it
//
//      It is drawn with the Mindset's own font, from the BIOS (FFA6E, the IBM PC's place).
//      The commit the emulator was built from (commit.h) is in the frame, bottom right.
//
// *******************************************************************************************
// *******************************************************************************************

#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include "machine_local.h"
#include "keyboard_module.h"
#include "usb_keycodes.h"
#include "display_module.h"
#include "sound_module.h"
#include "storage_module.h"
#include "commit.h"                                                                 // BUILD_COMMIT (made by the build)

#define COLUMNS         (36)                                                        // Characters across
#define ROWS            (18)                                                        // and down
#define LIST_ROWS       (13)                                                        // The list, from row 3
#define SCALE           (DSP_WIDTH >= 1280 ? 3 : 2)                                 // Pixel size
#define BOX_WIDTH       ((COLUMNS + 2) * 8 * SCALE)                                 // With a character's border
#define BOX_HEIGHT      ((ROWS + 2) * 8 * SCALE)
#define BOX_X           ((DSP_WIDTH - BOX_WIDTH) / 2)
#define BOX_Y           ((DSP_HEIGHT - BOX_HEIGHT) / 2)
#define FONT            (0xFFA6E)                                                   // The BIOS's 8 x 8 font
#define MAX_ENTRIES     (256)
#define NO_DISK         "(no disk)"
#define NO_CARTRIDGE    "(no cartridge)"
#define PLACES          (DSK_DRIVES + CAR_SLOTS)                                    // The drives, then the slots.

#define COLOUR_BORDER   (0x4060C0)                                                  // (Mid blue,
#define COLOUR_PAPER    (0x102050)                                                  // dark blue,
#define COLOUR_INK      (0xFFFFFF)                                                  // white,
#define COLOUR_TITLE    (0xFFD040)                                                  // and yellow.)

typedef struct {
    char name[FS_MAXFILENAMESIZE+1];
    bool isDirectory;
} ENTRY;

static bool open = false;
static bool releasing = false;                                                      // Closed : waiting for the keys to go up
static int place = 0;                                                               // Drive, or slot + DSK_DRIVES
static char directory[FS_MAXFILENAMESIZE+1];                                        // The directory shown ("/...")
static ENTRY *entries = NULL;
static int entryCount,selected,top;
static bool wasDown[256];
static char text[ROWS][COLUMNS+1];                                                  // What is shown
static uint8_t inverse[ROWS];                                                       // Rows shown reversed

// *******************************************************************************************
//
//                                      The directory
//
// *******************************************************************************************

static int _Compare(const void *a,const void *b) {
    const ENTRY *ea = a,*eb = b;
    if (ea->isDirectory != eb->isDirectory) return ea->isDirectory ? -1 : 1;
    return strcasecmp(ea->name,eb->name);
}

/**
 * @brief      What is in the place shown ("" : nothing), and what to call nothing.
 */
static const char *_InPlace(void) {
    return (place < DSK_DRIVES) ? DSKName(place) : CARName(place - DSK_DRIVES);
}

static const char *_Nothing(void) {
    return (place < DSK_DRIVES) ? NO_DISK : NO_CARTRIDGE;
}

/**
 * @brief      Does a file go in the place shown (by its name) ?
 */
static bool _Fits(const char *name) {
    if (place >= DSK_DRIVES) return CARKind(name) != 0;
    int n = (int)strlen(name);
    return n > 4 && (strcasecmp(name + n - 4,".imd") == 0 || strcasecmp(name + n - 4,".img") == 0);
}

/**
 * @brief      Read the directory : first "(no disk)", then ".." and the directories, then
 *             the disks (or cartridges).
 */
static void _ReadDirectory(void) {
    entryCount = 0;
    strcpy(entries[entryCount].name,_Nothing());entries[entryCount++].isDirectory = false;
    if (strcmp(directory,"/") != 0) {
        strcpy(entries[entryCount].name,"..");entries[entryCount++].isDirectory = true;
    }
    int first = entryCount;
    int32_t h = FSOpenDirectory(directory);
    if (h >= 0) {
        FSOBJECTINFO info;
        int32_t e;
        while (entryCount < MAX_ENTRIES && ((e = FSReadDirectory(h,&info)) == 0 || e == FSERR_BADNAME)) {
            if (e != 0 || info.name[0] == '.') continue;
            if (!info.isDirectory && !_Fits(info.name)) continue;
            strcpy(entries[entryCount].name,info.name);
            entries[entryCount++].isDirectory = info.isDirectory;
        }
        FSCloseDirectory(h);
    }
    qsort(entries + first,(size_t)(entryCount - first),sizeof(ENTRY),_Compare);
    selected = top = 0;
}

/**
 * @brief      The full name of an entry (the storage's names have no leading "/").
 *
 * @return     false if it is too long.
 */
static bool _FullName(char *buffer,const char *name) {
    const char *d = directory + 1;                                                  // (Without its "/".)
    if (strlen(d) + strlen(name) + 1 > FS_MAXFILENAMESIZE) return false;
    strcpy(buffer,d);
    if (buffer[0] != '\0') strcat(buffer,"/");
    strcat(buffer,name);
    return true;
}

/**
 * @brief      Start where the drive's disk is : in its directory, with it selected.
 */
static void _StartAt(void) {
    const char *disk = _InPlace();                                                  // ("dir/file.imd", or "".)
    const char *slash = strrchr(disk,'/');
    int n = (slash == NULL) ? 0 : (int)(slash - disk);
    if (n == 0 || n + 1 > FS_MAXFILENAMESIZE) {
        strcpy(directory,"/");
    } else {
        directory[0] = '/';memcpy(directory + 1,disk,(size_t)n);directory[n + 1] = '\0';
    }
    _ReadDirectory();
    const char *leaf = (slash != NULL) ? slash + 1 : disk;
    if (leaf[0] != '\0') {                                                          // A disk : select it.
        for (int i = 1;i < entryCount;i++) {
            if (!entries[i].isDirectory && strcasecmp(entries[i].name,leaf) == 0) selected = i;
        }
    }
}

// *******************************************************************************************
//
//                                          Drawing
//
// *******************************************************************************************

static void _Print(int row,const char *s) {
    memset(text[row],' ',COLUMNS);text[row][COLUMNS] = '\0';
    int n = (int)strlen(s);
    memcpy(text[row],s,(size_t)(n > COLUMNS ? COLUMNS : n));
}

/**
 * @brief      Draw a character of the BIOS's font, at a column and row of the box.
 */
static void _DrawCharacter(uint8_t *fb,int col,int row,char c,uint32_t ink,uint32_t paper) {
    uint8_t code = (uint8_t)((c >= ' ' && c < 0x7F) ? c : '?');
    int x = BOX_X + (col + 1) * 8 * SCALE,y = BOX_Y + (row + 1) * 8 * SCALE;
    uint8_t inkBytes[3] = { ink & 0xFF,(ink >> 8) & 0xFF,ink >> 16 };               // (The frame buffer is blue,
    uint8_t paperBytes[3] = { paper & 0xFF,(paper >> 8) & 0xFF,paper >> 16 };       // green, red.)
    for (int line = 0;line < 8 * SCALE;line++) {
        uint8_t bits = MCHPeek(FONT + code * 8 + line / SCALE);
        uint8_t *p = fb + (y + line) * DSP_STRIDE + x * DSP_BYTES_PER_PIXEL;
        for (int i = 0;i < 8 * SCALE;i++) {
            const uint8_t *k = (bits & (0x80 >> (i / SCALE))) ? inkBytes : paperBytes;
            *p++ = k[0];*p++ = k[1];*p++ = k[2];
        }
    }
}

/**
 * @brief      Draw the menu.
 */
static void _Draw(void) {
    char line[FS_MAXFILENAMESIZE * 2 + 16];                                         // (_Print() cuts it to fit.)
    const char *disk = _InPlace();
    if (place < DSK_DRIVES) {
        snprintf(line,sizeof(line),"Drive %c : %s",'A' + place,disk[0] ? disk : NO_DISK);
    } else {
        snprintf(line,sizeof(line),"Cartridge %d : %s",place - DSK_DRIVES + 1,disk[0] ? disk : NO_CARTRIDGE);
    }
    _Print(0,line);
    _Print(1,directory);
    line[0] = '\0';                                                                 // The hard disks, if any.
    for (int i = 0;i < HRDCount();i++) {
        int n = (int)strlen(line);
        snprintf(line + n,sizeof(line) - (size_t)n,"%s%c:/hd%d",i == 0 ? "Hard disks " : " ",'C' + i,i);
    }
    _Print(2,line);
    memset(inverse,0,sizeof(inverse));
    if (selected < top) top = selected;
    if (selected >= top + LIST_ROWS) top = selected - LIST_ROWS + 1;
    for (int i = 0;i < LIST_ROWS;i++) {
        int n = top + i;
        if (n < entryCount) {
            snprintf(line,sizeof(line)," %s%s",entries[n].name,entries[n].isDirectory ? "/" : "");
            _Print(3 + i,line);
            inverse[3 + i] = (n == selected);
        } else {
            _Print(3 + i,"");
        }
    }
    _Print(ROWS - 2,"RETURN choose  TAB next  R reset");
    _Print(ROWS - 1,"F12 / ESC close");
    uint8_t *fb = DSPGetFrameBuffer();
    if (fb == NULL) return;
    DSPFillRect(BOX_X,BOX_Y,BOX_WIDTH,BOX_HEIGHT,COLOUR_BORDER);
    for (int row = 0;row < ROWS;row++) {
        for (int col = 0;col < COLUMNS;col++) {
            uint32_t ink = (row == 0) ? COLOUR_TITLE : COLOUR_INK,paper = COLOUR_PAPER;
            if (inverse[row]) { uint32_t t = ink;ink = paper;paper = t; }
            _DrawCharacter(fb,col,row,text[row][col],ink,paper);
        }
    }
    const char *commit = BUILD_COMMIT;                                              // The commit, in the frame's bottom
    int start = COLUMNS + 1 - (int)strlen(commit);                                  // edge, right justified.
    for (int i = 0;commit[i] != '\0';i++) _DrawCharacter(fb,start + i,ROWS,commit[i],COLOUR_PAPER,COLOUR_BORDER);
    DSPFlush(BOX_Y,BOX_HEIGHT);
}

// *******************************************************************************************
//
//                                      Keys and choosing
//
// *******************************************************************************************

/**
 * @brief      Is a key newly down ?
 */
static bool _Pressed(uint8_t key) {
    bool down = KBDIsUSBKeyDown(key);
    bool pressed = down && !wasDown[key];
    wasDown[key] = down;
    return pressed;
}

static bool _AltDown(void) {
    return KBDIsUSBKeyDown(KEY_LEFTALT) || KBDIsUSBKeyDown(KEY_RIGHTALT);
}

/**
 * @brief      Close it : the Mindset's picture drawn again, the sound back.
 */
static void _Close(void) {
    open = false;releasing = true;
    SNDMute(false);
    VIDRedraw();
}

/**
 * @brief      Return on the entry selected.
 */
static void _Choose(void) {
    ENTRY *e = &entries[selected];
    char name[FS_MAXFILENAMESIZE+1];
    if (selected == 0) {                                                            // (no disk), (no cartridge)
        if (place < DSK_DRIVES) DSKEject(place); else CAREject(place - DSK_DRIVES);
        _Close();
    } else if (strcmp(e->name,"..") == 0) {                                         // Up a directory
        char *slash = strrchr(directory,'/');
        if (slash == directory) slash[1] = '\0'; else *slash = '\0';
        _ReadDirectory();
    } else if (!_FullName(name,e->name)) {                                          // (Too long.)
        return;
    } else if (e->isDirectory) {                                                    // Into a directory
        directory[0] = '/';
        strcpy(directory + 1,name);
        _ReadDirectory();
    } else {                                                                        // A disk, or a cartridge
        if (place < DSK_DRIVES ? DSKInsert(place,name) : CARInsert(place - DSK_DRIVES,name)) _Close();
    }
}

/**
 * @brief      Is F12 the menu's (not ALT-F12, which is the Mindset's ALT-RESET) ?
 */
bool MENUOwnsF12(void) {
    return open || !_AltDown();
}

/**
 * @brief      The menu : opened by F12. Call it each time round the main loop.
 *
 * @return     true if it is open : the Mindset should not run.
 */
bool MENUUpdate(void) {
    if (releasing) {                                                                // So the Mindset doesn't get them.
        releasing = KBDIsUSBKeyDown(KEY_ENTER) || KBDIsUSBKeyDown(KEY_KPENTER) ||
                    KBDIsUSBKeyDown(KEY_BACKSPACE) || KBDIsUSBKeyDown(KEY_ESC) ||
                    KBDIsUSBKeyDown(KEY_F12) || KBDIsUSBKeyDown(KEY_R);
        if (releasing) return true;
    }
    if (!open) {
        bool f12 = _Pressed(KEY_F12);
        if (!f12 || _AltDown()) return false;                                       // (ALT-F12 : ALT-RESET.)
        if (!STGIsAvailable()) return false;
        if (entries == NULL) entries = malloc(sizeof(ENTRY) * MAX_ENTRIES);
        if (entries == NULL) return false;
        open = true;
        SNDMute(true);
        for (int i = 0;i < 256;i++) wasDown[i] = KBDIsUSBKeyDown((uint8_t)i);       // Only keys pressed from now.
        _StartAt();
        _Draw();
        return true;
    }
    int was = selected;
    bool redraw = false;
    if (_Pressed(KEY_UP) && selected > 0) selected--;
    if (_Pressed(KEY_DOWN) && selected < entryCount - 1) selected++;
    if (_Pressed(KEY_PAGEUP)) selected = (selected > LIST_ROWS) ? selected - LIST_ROWS : 0;
    if (_Pressed(KEY_PAGEDOWN)) selected = (selected + LIST_ROWS < entryCount) ? selected + LIST_ROWS : entryCount - 1;
    if (_Pressed(KEY_TAB)) { place = (place + 1) % PLACES;_StartAt();redraw = true; }
    if (_Pressed(KEY_R)) { MCHReset();_Close(); }
    if (open && (_Pressed(KEY_ENTER) || _Pressed(KEY_KPENTER))) { _Choose();redraw = true; }
    if (open && (_Pressed(KEY_F12) || _Pressed(KEY_ESC) || _Pressed(KEY_BACKSPACE))) _Close();
    if (open && (redraw || selected != was)) _Draw();
    return true;
}
