// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      disk.c
//      Purpose :   Disk images, for the floppy drives
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk)
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A disk is held in memory as its tracks (cylinder and side), each a list of sectors
//      as they come round : each sector with the ID it was written with (C, H, R, N) and
//      its data. So a disk can have any layout, as a copy protected one may (Vyper's first
//      track has a tenth sector, numbered 12).
//
//      Two kinds of file are read, from the storage (a directory on the PC, the SD card on
//      the board) :
//
//      -   ImageDisk (.imd), as the Mindset's disks on bitsavers are : a text header ending
//          in 1A, then each track : its mode, cylinder, head (bits 6 and 7 : a cylinder and
//          a head map follow), sector count, size code (128 << n), the sector numbers, then
//          a record for each sector : 0 no data, 1 data, 2 one byte for all of it, 3-8 the
//          same with "deleted" and / or "error" (read as plain data here).
//
//      -   Plain images, the sectors in order (cylinder, side, sector) : 160K, 180K
//          (single sided, 8 or 9 sectors), 320K or 360K (double sided), 40 cylinders of
//          512 byte sectors numbered from 1.
//
//      A disk that is written to is written back to its file in the same form, when the
//      writing has stopped for a moment (DSKUpdate, once a frame) and when it is taken out
//      (or the emulator closes : DSKFlush).
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset_module_local.h"
#include "storage_module.h"
#ifndef RUNTIME
#include "esp_heap_caps.h"
#endif

#define MAX_CYLINDERS       (84)                                                    // (40 used ; a few over, for formats.)
#define MAX_SECTORS         (32)                                                    // A track's sectors, at most.
#define FLUSH_FRAMES        (120)                                                   // Written back 2s after the last write.

typedef struct _Track {
    int count;                                                                      // Its sectors,
    DSKSECTOR sector[MAX_SECTORS];                                                  // as they come round.
    uint8_t mode;                                                                   // IMD's mode (5 : 250K MFM).
} TRACK;

typedef struct _Disk {
    bool present;
    char name[FS_MAXFILENAMESIZE + 1];                                              // Its file on the storage.
    bool isImageDisk;                                                               // .IMD (else plain).
    char header[128];                                                               // An IMD's header line.
    TRACK track[MAX_CYLINDERS][2];
    int cylinders,sides;
    bool dirty;                                                                     // Written since saved,
    uint32_t sinceWrite;                                                            // frames ago.
} DISK;

static DISK *disks;                                                                 // The drives' disks (_DSKDrives() : made
                                                                                    // the first time, as they are 132K).

#define IO_SIZE             (4096)                                                  // Every read and write of a file
static uint8_t ioBuffer[IO_SIZE];                                                   // goes through this, in internal RAM
static uint32_t ioCount;                                                            // (the SD card's DMA reads and writes
                                                                                    // it ; the disk's own memory is in
                                                                                    // PSRAM), 4K at a time.

// *******************************************************************************************
//
//                                          Memory
//
// *******************************************************************************************

/**
 * @brief      Memory for a disk : on the board in PSRAM, as malloc() gives small blocks
 *             from the internal RAM, and a disk's 720 sectors would use it all (the
 *             display's and the SD card's DMA then fail). Freed with free().
 *
 * @param      old   A block to make larger (NULL : a new one)
 */
static void *_DSKMemory(void *old,size_t size) {
    #ifdef RUNTIME
    return realloc(old,size);
    #else
    return heap_caps_realloc(old,size,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    #endif
}

/**
 * @brief      The drives' disks, made the first time they are wanted. On the board they are
 *             in PSRAM too : their tables of tracks and sectors are 132K, and as a static they
 *             took that from the internal RAM, leaving too little for the display's queue (in
 *             the slow low power RAM, then) and the SD card's DMA. They are only read as a
 *             sector is, so the PSRAM is quick enough.
 *
 * @return     The DSK_DRIVES disks.
 */
static DISK *_DSKDrives(void) {
    if (disks == NULL) {
        disks = _DSKMemory(NULL,sizeof(DISK) * DSK_DRIVES);
        if (disks == NULL) ERROR("No memory for the disk drives");
        memset(disks,0,sizeof(DISK) * DSK_DRIVES);
    }
    return disks;
}

/**
 * @brief      Free a disk's sectors : no disk.
 */
static void _DSKClear(DISK *d) {
    for (int c = 0;c < MAX_CYLINDERS;c++) {
        for (int h = 0;h < 2;h++) {
            for (int s = 0;s < d->track[c][h].count;s++) free(d->track[c][h].sector[s].data);
            d->track[c][h].count = 0;
        }
    }
    d->present = d->dirty = false;
    d->cylinders = 0;d->sides = 1;
}

/**
 * @brief      Add a sector to a track (the next to come round).
 *
 * @return     Its data (size bytes, all 'fill'), or NULL if the track is full.
 */
static uint8_t *_DSKAddSector(TRACK *t,uint8_t c,uint8_t h,uint8_t r,uint8_t n,uint8_t fill) {
    if (t->count >= MAX_SECTORS) return NULL;
    DSKSECTOR *s = &t->sector[t->count];
    s->size = (uint16_t)(128 << (n & 7));
    s->data = _DSKMemory(NULL,s->size);
    if (s->data == NULL) ERROR("No memory for a disk");
    memset(s->data,fill,s->size);
    s->c = c;s->h = h;s->r = r;s->n = n;
    t->count++;
    return s->data;
}

// *******************************************************************************************
//
//                                      Reading files
//
// *******************************************************************************************

/**
 * @brief      Read a whole file from the storage.
 *
 * @param[in]  name  The file
 * @param      size  Its size
 *
 * @return     Its bytes (to be freed), or NULL.
 */
static uint8_t *_DSKReadFile(const char *name,uint32_t *size) {
    int32_t h = FSOpen((char *)name);
    if (h < 0) return NULL;
    uint32_t capacity = 64 * 1024,length = 0;
    uint8_t *data = _DSKMemory(NULL,capacity);
    while (data != NULL) {
        uint32_t want = capacity - length;
        int32_t got = FSRead(h,ioBuffer,want < IO_SIZE ? want : IO_SIZE);
        if (got <= 0) break;
        memcpy(data + length,ioBuffer,(size_t)got);
        length += (uint32_t)got;
        if (length == capacity) {                                                   // Full : more room.
            capacity *= 2;
            uint8_t *more = _DSKMemory(data,capacity);
            if (more == NULL) { free(data);data = NULL; }
            data = more;
        }
    }
    FSClose(h);
    *size = length;
    return data;
}

/**
 * @brief      An ImageDisk file into a disk.
 *
 * @return     false if it isn't one, or is damaged.
 */
static bool _DSKParseImageDisk(DISK *d,const uint8_t *data,uint32_t size) {
    uint32_t i = 0;
    while (i < size && data[i] != 0x1A) i++;                                        // The header, to 1A.
    if (i >= size) return false;
    uint32_t line = 0;
    while (line < i && line < sizeof(d->header) - 1 && data[line] != '\r' && data[line] != '\n') {
        d->header[line] = (char)data[line];line++;
    }
    d->header[line] = '\0';
    i++;
    while (i + 5 <= size) {                                                         // Each track.
        uint8_t mode = data[i],cylinder = data[i + 1],head = data[i + 2],count = data[i + 3],code = data[i + 4];
        i += 5;
        const uint8_t *numbers = data + i;i += count;
        const uint8_t *cylinderMap = NULL,*headMap = NULL;
        if (head & 0x80) { cylinderMap = data + i;i += count; }
        if (head & 0x40) { headMap = data + i;i += count; }
        if (i > size || cylinder >= MAX_CYLINDERS || (head & 0x3F) > 1 || code > 6) return false;
        TRACK *t = &d->track[cylinder][head & 1];
        t->mode = mode;
        for (int s = 0;s < count;s++) {
            if (i >= size) return false;
            uint8_t type = data[i++];
            uint8_t c = cylinderMap ? cylinderMap[s] : cylinder;
            uint8_t h = headMap ? headMap[s] : (head & 1);
            uint8_t *sector = _DSKAddSector(t,c,h,numbers[s],code,0xE5);
            if (sector == NULL) return false;
            uint32_t bytes = 128u << code;
            if (type == 0) continue;                                                // (No data : left as E5.)
            if (type & 1) {                                                         // 1, 3, 5, 7 : the data.
                if (i + bytes > size) return false;
                memcpy(sector,data + i,bytes);
                i += bytes;
            } else {                                                                // 2, 4, 6, 8 : one byte.
                if (i >= size) return false;
                memset(sector,data[i++],bytes);
            }
        }
        if (cylinder + 1 > d->cylinders) d->cylinders = cylinder + 1;
        if (head & 1) d->sides = 2;
    }
    return d->cylinders > 0;
}

/**
 * @brief      A plain image into a disk : its layout from its size.
 *
 * @return     false if the size isn't one known.
 */
static bool _DSKParsePlain(DISK *d,const uint8_t *data,uint32_t size) {
    int sides,sectors;
    switch (size) {
        case 160 * 1024: sides = 1;sectors = 8;break;
        case 180 * 1024: sides = 1;sectors = 9;break;
        case 320 * 1024: sides = 2;sectors = 8;break;
        case 360 * 1024: sides = 2;sectors = 9;break;
        default: return false;
    }
    const uint8_t *p = data;
    for (int c = 0;c < 40;c++) {
        for (int h = 0;h < sides;h++) {
            d->track[c][h].mode = 5;
            for (int s = 1;s <= sectors;s++) {
                memcpy(_DSKAddSector(&d->track[c][h],(uint8_t)c,(uint8_t)h,(uint8_t)s,2,0),p,512);
                p += 512;
            }
        }
    }
    d->cylinders = 40;d->sides = sides;
    return true;
}

// *******************************************************************************************
//
//                                      Writing files
//
// *******************************************************************************************

/**
 * @brief      Write bytes to a file, through the I/O buffer (_DSKPutEnd() writes the rest).
 */
static void _DSKPut(int32_t h,const void *bytes,uint32_t count) {
    const uint8_t *p = bytes;
    while (count > 0) {
        uint32_t n = IO_SIZE - ioCount;
        if (n > count) n = count;
        memcpy(ioBuffer + ioCount,p,n);
        ioCount += n;p += n;count -= n;
        if (ioCount == IO_SIZE) { FSWrite(h,ioBuffer,IO_SIZE);ioCount = 0; }
    }
}

static void _DSKPutEnd(int32_t h) {
    if (ioCount > 0) FSWrite(h,ioBuffer,ioCount);
    ioCount = 0;
}

/**
 * @brief      Is the disk still a plain image's layout (every track sectors 1 to n of 512
 *             bytes, in order, with their own cylinder and side) ?
 */
static int _DSKPlainSectors(DISK *d) {
    int sectors = d->track[0][0].count;
    if (sectors != 8 && sectors != 9) return 0;
    for (int c = 0;c < 40;c++) {
        for (int h = 0;h < d->sides;h++) {
            TRACK *t = &d->track[c][h];
            if (t->count != sectors) return 0;
            for (int s = 0;s < sectors;s++) {
                DSKSECTOR *x = &t->sector[s];
                if (x->r != s + 1 || x->n != 2 || x->c != c || x->h != h) return 0;
            }
        }
    }
    return sectors;
}

/**
 * @brief      Write a disk back to its file : as it was read (a plain image only if it
 *             still has that layout, else as ImageDisk).
 */
static void _DSKSave(DISK *d) {
    if (!d->present || !d->dirty) return;
    d->dirty = false;
    FSDelete(d->name);                                                              // (Written anew.)
    FSCreate(d->name);
    int32_t h = FSOpen(d->name);
    if (h < 0) {
        LOG("Disk : can't write %s",d->name);
        return;
    }
    ioCount = 0;
    int sectors = d->isImageDisk ? 0 : _DSKPlainSectors(d);
    if (sectors != 0) {                                                             // Plain.
        for (int c = 0;c < 40;c++) {
            for (int s = 0;s < d->sides;s++) {
                for (int i = 0;i < sectors;i++) _DSKPut(h,d->track[c][s].sector[i].data,512);
            }
        }
    } else {                                                                        // ImageDisk.
        char header[sizeof(d->header) + 48];
        snprintf(header,sizeof(header),"%s\r\nWritten by the Mindset emulator\r\n\x1A",
                 d->header[0] != '\0' ? d->header : "IMD 1.18: Mindset emulator");
        _DSKPut(h,header,(uint32_t)strlen(header));
        for (int c = 0;c < d->cylinders;c++) {
            for (int s = 0;s < d->sides;s++) {
                TRACK *t = &d->track[c][s];
                if (t->count == 0) continue;
                bool maps = false;                                                  // A cylinder or head map, if
                for (int i = 0;i < t->count;i++) maps |= (t->sector[i].c != c || t->sector[i].h != s);
                uint8_t head[5] = { t->mode,(uint8_t)c,(uint8_t)(s | (maps ? 0xC0 : 0)),(uint8_t)t->count,t->sector[0].n };
                _DSKPut(h,head,5);
                uint8_t list[MAX_SECTORS];
                for (int i = 0;i < t->count;i++) list[i] = t->sector[i].r;
                _DSKPut(h,list,(uint32_t)t->count);
                if (maps) {
                    for (int i = 0;i < t->count;i++) list[i] = t->sector[i].c;
                    _DSKPut(h,list,(uint32_t)t->count);
                    for (int i = 0;i < t->count;i++) list[i] = t->sector[i].h;
                    _DSKPut(h,list,(uint32_t)t->count);
                }
                for (int i = 0;i < t->count;i++) {                                  // (IMD gives a track one size :
                    DSKSECTOR *x = &t->sector[i];                                   // the first sector's.)
                    bool same = true;
                    for (int b = 1;b < x->size && same;b++) same = x->data[b] == x->data[0];
                    uint8_t type = same ? 2 : 1;
                    _DSKPut(h,&type,1);
                    _DSKPut(h,x->data,same ? 1 : x->size);
                }
            }
        }
    }
    _DSKPutEnd(h);
    FSClose(h);
    LOG("Disk : %s written",d->name);
}

// *******************************************************************************************
//
//                                  For the floppy controller
//
// *******************************************************************************************

/**
 * @brief      Put a disk in a drive (the one there is written back first).
 *
 * @param[in]  drive  0 or 1
 * @param[in]  name   Its file on the storage
 *
 * @return     true if it was read.
 */
bool DSKInsert(int drive,const char *name) {
    if (drive < 0 || drive >= DSK_DRIVES) return false;
    DISK *d = &_DSKDrives()[drive];
    DSKEject(drive);
    uint32_t size = 0;
    uint8_t *data = _DSKReadFile(name,&size);
    if (data == NULL) {
        LOG("Disk : can't read %s",name);
        return false;
    }
    d->header[0] = '\0';
    d->isImageDisk = size >= 4 && memcmp(data,"IMD ",4) == 0;
    bool ok = d->isImageDisk ? _DSKParseImageDisk(d,data,size) : _DSKParsePlain(d,data,size);
    free(data);
    if (!ok) {
        LOG("Disk : %s isn't a disk image this knows",name);
        _DSKClear(d);
        return false;
    }
    snprintf(d->name,sizeof(d->name),"%s",name);
    d->present = true;
    LOG("Disk : %s in drive %d (%d cylinders, %d side%s, %s)",name,drive,d->cylinders,d->sides,
        d->sides > 1 ? "s" : "",d->isImageDisk ? "ImageDisk" : "plain");
    return true;
}

/**
 * @brief      Take a drive's disk out (written back if it has changed).
 */
void DSKEject(int drive) {
    if (drive < 0 || drive >= DSK_DRIVES) return;
    _DSKSave(&_DSKDrives()[drive]);
    _DSKClear(&_DSKDrives()[drive]);
}

/**
 * @brief      The file of the disk in a drive ("" if there is none).
 */
const char *DSKName(int drive) {
    return DSKPresent(drive) ? _DSKDrives()[drive].name : "";
}

/**
 * @brief      Is there a disk in the drive ? Has it two sides ?
 */
bool DSKPresent(int drive) {
    return drive >= 0 && drive < DSK_DRIVES && _DSKDrives()[drive].present;
}

bool DSKDoubleSided(int drive) {
    return DSKPresent(drive) && _DSKDrives()[drive].sides > 1;
}

/**
 * @brief      The sectors of the track under the head.
 *
 * @param[in]  drive     The drive
 * @param[in]  cylinder  Where the head is
 * @param[in]  side      Which head
 * @param      count     How many
 *
 * @return     The sectors (count of them), in the order they come round ; NULL if none.
 */
DSKSECTOR *DSKTrack(int drive,int cylinder,int side,int *count) {
    *count = 0;
    if (!DSKPresent(drive) || cylinder < 0 || cylinder >= MAX_CYLINDERS || side < 0 || side > 1) return NULL;
    TRACK *t = &_DSKDrives()[drive].track[cylinder][side];
    *count = t->count;
    return t->count ? t->sector : NULL;
}

/**
 * @brief      A sector of the drive's disk has been written : save it soon.
 */
void DSKWritten(int drive) {
    if (!DSKPresent(drive)) return;
    _DSKDrives()[drive].dirty = true;
    _DSKDrives()[drive].sinceWrite = 0;
}

/**
 * @brief      Format a track : its sectors made anew, with these IDs, of 'fill'.
 *
 * @param[in]  ids    4 bytes a sector : C, H, R, N
 * @param[in]  count  How many sectors
 */
void DSKFormat(int drive,int cylinder,int side,const uint8_t *ids,int count,uint8_t fill) {
    if (!DSKPresent(drive) || cylinder < 0 || cylinder >= MAX_CYLINDERS || side < 0 || side > 1) return;
    DISK *d = &_DSKDrives()[drive];
    TRACK *t = &d->track[cylinder][side];
    for (int s = 0;s < t->count;s++) free(t->sector[s].data);
    t->count = 0;
    t->mode = 5;
    for (int s = 0;s < count;s++) _DSKAddSector(t,ids[s * 4],ids[s * 4 + 1],ids[s * 4 + 2],ids[s * 4 + 3],fill);
    if (cylinder + 1 > d->cylinders) d->cylinders = cylinder + 1;
    if (side == 1) d->sides = 2;
    DSKWritten(drive);
}

/**
 * @brief      Once a frame : a disk that has been written, and not since for a while, is
 *             saved.
 */
void DSKUpdate(void) {
    for (int i = 0;i < DSK_DRIVES;i++) {
        DISK *d = &_DSKDrives()[i];
        if (d->dirty && ++d->sinceWrite >= FLUSH_FRAMES) _DSKSave(d);
    }
}

/**
 * @brief      Save every disk that has changed (when the emulator closes).
 */
void DSKFlush(void) {
    for (int i = 0;i < DSK_DRIVES;i++) _DSKSave(&_DSKDrives()[i]);
}
