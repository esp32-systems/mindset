// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      control.c
//      Purpose :   Control of the Mindset from the PC, over the serial link.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk)
//
// *******************************************************************************************
// *******************************************************************************************
//
//      From the c65-emulator's control part, for the Mindset.
//
//      A program on the PC (scripts/control.py) sends commands over the serial link : on
//      the board the USB-C port the log uses, in the runtime a TCP port (-control). They
//      are done by CTLUpdate(), between the Mindset's frames.
//
//      A command is a line of text : a word, then its arguments, separated by spaces. Every
//      number, and every name or data, is in hex (names and data as two digits a byte), so
//      nothing needs quoting. The reply is a line : "OK", perhaps followed by a space and
//      the answer, or "ERR" and a message.
//
//      HELLO                       Start : the log is turned off. OK MINDSETCONTROL <version>
//      BYE                         End : the log is turned on again (also after 10s silence).
//      STATUS                      OK <paused> <typing> (each 0 or 1)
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
//      TYPE <text>                 Type it (up to 255 characters, with -type's escapes ;
//                                  wait until STATUS says done)
//      REGS                        OK AX BX CX DX SI DI BP SP CS DS ES SS IP FLAGS
//      MEMREAD <address> <n>       OK <data> : up to 4096 bytes, at 20 bit addresses, as the
//      MEMWRITE <address> <data>   80186 sees them (only RAM can be written)
//      RESET                       Reset the Mindset (disks stay in)
//      PAUSE, RESUME               Stop and start the Mindset
//      SHOT <file>                 The display, as a PPM file on the storage
//
// *******************************************************************************************
// *******************************************************************************************

#include <string.h>
#include <ctype.h>
#include "control_module.h"
#include "cpu80186.h"
#include "machine.h"
#include "clock_module.h"
#include "storage_module.h"
#include "display_module.h"

#define VERSION         (1)
#define MAX_DATA        (4096)                                                      // Bytes a command or reply carries
#define LINE_SIZE       (MAX_DATA * 2 + 512)
#define TIMEOUT_MS      (10000)                                                     // Silence : the log comes back.
#define TIME_SLICE_MS   (20)                                                        // Longest CTLUpdate() runs for

static char command[LINE_SIZE];                                                     // The line coming in
static int commandLength = 0;
static char reply[LINE_SIZE];                                                       // The line going out
static uint8_t data[MAX_DATA];
static bool connected = false,paused = false;
static uint32_t lastCommand;
static char typed[256];                                                             // TYPE's text (MCHTypeText keeps
                                                                                    // a pointer to it).

// *******************************************************************************************
//
//                                      Arguments
//
// *******************************************************************************************

static char *arguments[4];
static int argumentCount;

/**
 * @brief      A hex digit's value, -1 if it isn't one.
 */
static int _Digit(char c) {
    c = toupper(c);
    return (c >= '0' && c <= '9') ? c - '0' : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
}

/**
 * @brief      An argument as a number (hex).
 */
static bool _Number(int n,uint32_t *value) {
    if (n >= argumentCount || *arguments[n] == '\0') return false;
    *value = 0;
    for (char *p = arguments[n];*p != '\0';p++) {
        int d = _Digit(*p);
        if (d < 0) return false;
        *value = (*value << 4) | (uint32_t)d;
    }
    return true;
}

/**
 * @brief      An argument as bytes (two digits each), into a buffer.
 *
 * @return     The count, -1 if it is bad.
 */
static int _Bytes(int n,uint8_t *buffer,int size) {
    if (n >= argumentCount) return -1;
    char *p = arguments[n];
    int count = 0;
    while (p[0] != '\0') {
        int h = _Digit(p[0]),l = (p[1] != '\0') ? _Digit(p[1]) : -1;
        if (h < 0 || l < 0 || count >= size) return -1;
        buffer[count++] = (uint8_t)((h << 4) | l);
        p += 2;
    }
    return count;
}

/**
 * @brief      An argument as a name (bytes, ended with a zero).
 */
static bool _Name(int n,char *name) {
    int count = _Bytes(n,(uint8_t *)name,FS_MAXFILENAMESIZE);
    if (count < 0) return false;
    name[count] = '\0';
    return true;
}

// *******************************************************************************************
//
//                                      Replies
//
// *******************************************************************************************

static void _Reply(const char *text) {
    strcpy(reply,text);
}

/**
 * @brief      Add bytes to the reply, as hex.
 */
static void _AddHex(const uint8_t *bytes,int count) {
    static const char hex[] = "0123456789ABCDEF";
    char *p = reply + strlen(reply);
    for (int i = 0;i < count && p - reply < LINE_SIZE - 4;i++) {
        *p++ = hex[bytes[i] >> 4];*p++ = hex[bytes[i] & 15];
    }
    *p = '\0';
}

/**
 * @brief      Add a number to the reply, with a format.
 */
static void _AddText(const char *format,uint32_t value) {
    int n = (int)strlen(reply);
    snprintf(reply + n,(size_t)(LINE_SIZE - n),format,(unsigned)value);
}

static void _Error(const char *message,int32_t code) {
    snprintf(reply,LINE_SIZE,"ERR %s (%d)",message,(int)code);
}

// *******************************************************************************************
//
//                                      File commands
//
// *******************************************************************************************

/**
 * @brief      DIR : a directory's entries.
 */
static void _Dir(void) {
    char name[FS_MAXFILENAMESIZE+1];
    if (!_Name(1,name)) { _Error("name",0);return; }
    int32_t h = FSOpenDirectory(name[0] == '\0' ? "/" : name);
    if (h < 0) { _Error("directory",h);return; }
    _Reply("OK ");
    FSOBJECTINFO info;
    bool first = true;
    int32_t e;
    while ((e = FSReadDirectory(h,&info)) == 0 || e == FSERR_BADNAME) {
        if (e != 0) continue;                                                       // (Too long a name.)
        if (strlen(reply) + strlen(info.name) * 2 + 16 >= LINE_SIZE) break;
        if (!first) strcat(reply,",");
        first = false;
        _AddText(info.isDirectory ? "D:%X:" : "F:%X:",info.size);
        _AddHex((uint8_t *)info.name,(int)strlen(info.name));
    }
    FSCloseDirectory(h);
}

/**
 * @brief      READ : part of a file.
 */
static void _Read(void) {
    char name[FS_MAXFILENAMESIZE+1];
    uint32_t offset,count;
    if (!_Name(1,name) || !_Number(2,&offset) || !_Number(3,&count) || count > MAX_DATA) { _Error("arguments",0);return; }
    int32_t h = FSOpen(name);
    if (h < 0) { _Error("open",h);return; }
    int32_t got = FSSeek(h,offset);
    if (got >= 0) got = FSRead(h,data,count);
    FSClose(h);
    if (got < 0 && got != FSERR_EOF) { _Error("read",got);return; }
    _Reply("OK ");
    _AddHex(data,got < 0 ? 0 : got);
}

/**
 * @brief      WRITE : into a file.
 */
static void _Write(void) {
    char name[FS_MAXFILENAMESIZE+1];
    uint32_t offset;
    int count = _Bytes(3,data,MAX_DATA);
    if (!_Name(1,name) || !_Number(2,&offset) || count < 0) { _Error("arguments",0);return; }
    int32_t h = FSOpen(name);
    if (h < 0) { _Error("open",h);return; }
    int32_t done = FSSeek(h,offset);
    if (done >= 0) done = FSWrite(h,data,(uint32_t)count);
    int32_t closed = FSClose(h);
    if (done != count) { _Error("write",done);return; }
    if (closed < 0) { _Error("close",closed);return; }
    _Reply("OK");
}

/**
 * @brief      A command on one name (CREATE, DELETE, MKDIR).
 */
static void _NameCommand(int32_t (*action)(char *),const char *what) {
    char name[FS_MAXFILENAMESIZE+1];
    if (!_Name(1,name)) { _Error("name",0);return; }
    int32_t e = action(name);
    if (e < 0) _Error(what,e); else _Reply("OK");
}

/**
 * @brief      Delete a file, or an empty directory.
 */
static int32_t _DeleteAny(char *name) {
    int32_t h = FSOpenDirectory(name);
    if (h >= 0) {                                                                   // It is a directory.
        FSCloseDirectory(h);
        return FSDeleteDirectory(name);
    }
    return FSDelete(name);
}

static void _Rename(void) {
    char from[FS_MAXFILENAMESIZE+1],to[FS_MAXFILENAMESIZE+1];
    if (!_Name(1,from) || !_Name(2,to)) { _Error("names",0);return; }
    int32_t e = FSRename(from,to);
    if (e < 0) _Error("rename",e); else _Reply("OK");
}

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

/**
 * @brief      SHOT : the display, as a PPM file : P6, then the pixels red, green, blue (the
 *             frame buffer is blue, green, red). It is written 4K at a time : pieces that
 *             aren't whole sectors are slow on the SD card.
 */
static void _Shot(void) {
    char name[FS_MAXFILENAMESIZE+1];
    if (!_Name(1,name)) { _Error("arguments",0);return; }
    uint8_t *fb = DSPGetFrameBuffer();
    if (fb == NULL) { _Error("no display",0);return; }
    int32_t e = FSCreate(name);
    int32_t h = (e < 0) ? e : FSOpen(name);
    if (h < 0) { _Error("create",h);return; }
    uint32_t n = (uint32_t)snprintf((char *)data,MAX_DATA,"P6\n%d %d\n255\n",DSP_WIDTH,DSP_HEIGHT);
    for (int y = 0;y < DSP_HEIGHT && e >= 0;y++) {
        const uint8_t *p = fb + y * DSP_STRIDE;
        for (int i = 0;i < DSP_WIDTH * 3 && e >= 0;i++) {
            data[n++] = p[i - i % 3 + 2 - i % 3];
            if (n == MAX_DATA) { e = FSWrite(h,data,n);n = 0; }
        }
    }
    if (e >= 0 && n > 0) e = FSWrite(h,data,n);
    FSClose(h);
    if (e < 0) _Error("write",e); else _Reply("OK");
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
 * @brief      REGS : the 80186's registers.
 */
static void _Registers(void) {
    static const int order[] = { CPU86_AX,CPU86_BX,CPU86_CX,CPU86_DX,CPU86_SI,CPU86_DI,CPU86_BP,CPU86_SP };
    static const int segments[] = { CPU86_CS,CPU86_DS,CPU86_ES,CPU86_SS };
    _Reply("OK");
    for (int i = 0;i < 8;i++) _AddText(" %04X",cpu86.r.w[order[i]]);
    for (int i = 0;i < 4;i++) _AddText(" %04X",cpu86.seg[segments[i]]);
    _AddText(" %04X",cpu86.ip);
    _AddText(" %04X",cpu86.flags);
}

/**
 * @brief      MEMREAD : memory, as the 80186 sees it.
 */
static void _MemRead(void) {
    uint32_t address,count;
    if (!_Number(1,&address) || !_Number(2,&count) || count > MAX_DATA) { _Error("arguments",0);return; }
    for (uint32_t i = 0;i < count;i++) data[i] = MCHPeek((address + i) & 0xFFFFF);
    _Reply("OK ");
    _AddHex(data,(int)count);
}

/**
 * @brief      MEMWRITE : into memory (the ROM is left alone).
 */
static void _MemWrite(void) {
    uint32_t address;
    int count = _Bytes(2,data,MAX_DATA);
    if (!_Number(1,&address) || count < 0) { _Error("arguments",0);return; }
    for (int i = 0;i < count;i++) MCHPoke((address + (uint32_t)i) & 0xFFFFF,data[i]);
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

// *******************************************************************************************
//
//                                      Commands
//
// *******************************************************************************************

/**
 * @brief      Do the command line that has come in, and send the reply.
 */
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
    for (char *q = word;*q != '\0';q++) *q = (char)toupper(*q);
    if (strcmp(word,"HELLO") == 0) {
        connected = true;COMSetLogging(false);
        snprintf(reply,LINE_SIZE,"OK MINDSETCONTROL %d",VERSION);
    } else if (!connected) {                                                        // Anything else first : ignored.
        return;
    } else if (strcmp(word,"BYE") == 0) { _Reply("OK"); }
    else if (strcmp(word,"STATUS") == 0) { _Reply("OK");_AddText(" %d",paused);_AddText(" %d",MCHIsTyping()); }
    else if (strcmp(word,"DIR") == 0) _Dir();
    else if (strcmp(word,"READ") == 0) _Read();
    else if (strcmp(word,"WRITE") == 0) _Write();
    else if (strcmp(word,"CREATE") == 0) _NameCommand(FSCreate,"create");
    else if (strcmp(word,"DELETE") == 0) _NameCommand(_DeleteAny,"delete");
    else if (strcmp(word,"MKDIR") == 0) _NameCommand(FSCreateDirectory,"mkdir");
    else if (strcmp(word,"RENAME") == 0) _Rename();
    else if (strcmp(word,"MOUNT") == 0) _Mount(true);
    else if (strcmp(word,"UNMOUNT") == 0) _Mount(false);
    else if (strcmp(word,"DISK") == 0) _Disk();
    else if (strcmp(word,"HARD") == 0) { _Reply("OK");_AddText(" %X",(uint32_t)HRDCount()); }
    else if (strcmp(word,"CART") == 0) _Cartridge(true);
    else if (strcmp(word,"UNCART") == 0) _Cartridge(false);
    else if (strcmp(word,"INSLOT") == 0) _InSlot();
    else if (strcmp(word,"SHOT") == 0) _Shot();
    else if (strcmp(word,"TYPE") == 0) _Type();
    else if (strcmp(word,"REGS") == 0) _Registers();
    else if (strcmp(word,"MEMREAD") == 0) _MemRead();
    else if (strcmp(word,"MEMWRITE") == 0) _MemWrite();
    else if (strcmp(word,"RESET") == 0) { MCHReset();_Reply("OK"); }
    else if (strcmp(word,"TIME") == 0) _Time();
    else if (strcmp(word,"MOUSE") == 0) _Mouse();
    else if (strcmp(word,"PAUSE") == 0) { paused = true;_Reply("OK"); }
    else if (strcmp(word,"RESUME") == 0) { paused = false;_Reply("OK"); }
    else _Error("unknown command",0);
    strcat(reply,"\n");
    COMSerialWriteBlock((const uint8_t *)reply,(int)strlen(reply));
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
                lastCommand = COMClock();
                _Execute();
                lastCommand = COMClock();                                           // (It may have taken a while.)
            }
            commandLength = 0;
        } else if (commandLength < LINE_SIZE - 1) {
            command[commandLength++] = (char)c;
        }
    }
    if (connected && COMClock() - lastCommand > TIMEOUT_MS) {                       // Gone quiet : the log back.
        connected = false;COMSetLogging(true);
    }
}

/**
 * @return     true if the Mindset is paused (PAUSE).
 */
bool CTLIsPaused(void) {
    return paused;
}
