// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      harddisk.c
//      Purpose :   The hard disks : directories of the storage, reached by a trap in the BIOS
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The directory /hd0 of the storage is DOS's drive C, /hd1 is D, then /hd2 and /hd3. Each
//      is used if it and those before it are there when the Mindset is reset.
//
//      The Mindset's BIOS 1.7 knows nothing of hard disks, but MS-DOS 2.11 for the Mindset
//      does : if the vector of INT 41H isn't 0, it asks INT 13H how many there are, and uses
//      them through INT 13H. So that is all that is done here : no controller is emulated.
//      (DOS 2.00 has no code for one.)
//
//      THE BIOS. As the machine resets, if there is a hard disk, the emulator's copy of the
//      BIOS is patched (_HRDPatch), in three places :
//
//          F800:0B10   INT 13H's first three bytes become a jump to the code below.
//          F800:1129   So does the end of INT 19H's part for drive A, reached when no disk
//                      there can be read.
//          F800:7E70   (It is unused, all FF.) The code they jump to, and a word that makes
//                      the BIOS add up to 0 again, as its self test wants.
//
//      The new code traps to the emulator with an opcode the 80186 hasn't got, 0F, and a
//      byte for what is wanted. Only in the BIOS, and only when patched : anywhere else it is
//      still interrupt 6.
//
//      INT 13H, for drives 80H on (DL). The status is in AH, and the carry is set if it isn't 0 :
//
//          00 0C 0D 10 11  Reset, seek, test : nothing to do
//          01              The last status
//          02 03 04        Read, write, verify AL sectors at ES:BX, from cylinder CH (and the
//                          top two bits of CL), sector CL (from 1), head DH : as the IBM PC XT
//          08              The size, and how many drives : as the XT
//          82 83 84        As 02-04, but the first sector is DH:CX, from 0 (Mindset's own)
//
//      Formatting (05, and Mindset's 87) is refused : it would be deleting all the files.
//      DOS asks for more than 64K at a time, so the memory goes on past the end of a segment.
//
//      THE DISK. DOS asks for sectors, so a disk is made up from the directory : a partition
//      table, the boot sector (only its table of sizes), two FATs, and the directories. All of
//      those are in memory. A file's clusters are read from the file itself when wanted.
//
//      What DOS writes is kept in memory. A second after the last write (or when the emulator
//      ends, or the Mindset is reset) _HRDSave reads the FAT and the directories as DOS left
//      them, finds what has changed, and does the same to the real files : one written to in
//      place is too, and the others are written with another name first, so nothing is lost if
//      that fails.
//
//      Files whose names aren't 8.3 are left out, and left alone. Files changed from outside
//      are seen after a reset.
//
// *******************************************************************************************
// *******************************************************************************************

#include "mindset_module_local.h"
#include "cpu80186.h"
#include "storage_module.h"
#include <ctype.h>

#ifndef RUNTIME
#include "esp_heap_caps.h"
#endif

//
//      Where the drives' directories, hd0 to hd3, are.
//
#ifdef RUNTIME
#define HARD_DISKS      ""
#else
#define HARD_DISKS      "/software/mindset"
#endif

#define DRIVES          (4)                                                         // As many as DOS 2.11 takes.
#define SECTOR          (512)
#define TRACK_SECTORS   (17)                                                        // The shape, for 02-04 : the XT's.
#define HEADS           (4)

#define CLUSTER_SECTORS (16)                                                        // 8K : with 12 bit FATs, and 16 bit sector
#define CLUSTER         (CLUSTER_SECTORS * SECTOR)                                  // numbers, about 32MB.
#define CLUSTERS        (4080)
#define TABLE_SIZE      (CLUSTERS + 2)                                              // (They count from 2.)
#define HIDDEN          (TRACK_SECTORS)                                             // Sectors before the partition,
#define FAT_SECTORS     (12)                                                        // then 1 of boot sector, the FATs,
#define ROOT_SECTORS    (32)                                                        // and the root directory.
#define ROOT_ENTRIES    (ROOT_SECTORS * SECTOR / 32)
#define ROOT_START      (1 + FAT_SECTORS * 2)                                       // (Counted from the partition.)
#define DATA_START      (ROOT_START + ROOT_SECTORS)
#define PARTITION       (DATA_START + CLUSTERS * CLUSTER_SECTORS)
#define CYLINDERS       ((HIDDEN + PARTITION) / (HEADS * TRACK_SECTORS))

#define MAX_NODES       (4000)                                                      // Files and directories on a drive
#define MAX_HELD        (1024)                                                      // Clusters in memory (8MB)
#define PATH_SIZE       (100)
#define BLOCK           (4096)                                                      // Read or written at a time.
#define SETTLE_FRAMES   (60)                                                        // Saved this long after the last write.
#define NONE            (0xFFFF)
#define LAST_CLUSTER    (0xFFF)

#define BIOS            (0xF800)                                                    // The BIOS's segment
#define INT13           (0x0B10)                                                    // Where it is patched, as above
#define INT19_NO_DISK   (0x1129)
#define CODE            (0x7E70)
#define TABLE           (CODE + 0x30)                                               // INT 41H's, the drive's parameters.
#define BALANCE         (0x7FDE)                                                    // The word that makes it add up to 0.

#define TRAP_OPCODE     (0x0F)
#define TRAP_INT13      (0x13)
#define TRAP_INT19      (0x19)

#define STATUS_OK       (0x00)                                                      // INT 13H's
#define STATUS_COMMAND  (0x01)
#define STATUS_SECTOR   (0x04)
#define STATUS_FAULT    (0x20)
#define STATUS_NO_DRIVE (0x80)

#define CALL_CYCLES     (600)                                                       // What a call takes the 80186, and each
#define SECTOR_CYCLES   (1500)                                                      // sector : about 2MB a second.

typedef struct {                                                                    // A file or directory. Node 0 is the root.
    uint16_t parent;                                                                // Its directory's node.
    uint16_t first;                                                                 // Its first cluster (0 : empty, or the root)
    uint32_t size;
    uint32_t modified;                                                              // DOS's date (high) and time
    bool isDirectory;
    char name[11];                                                                  // As DOS has it : FILE    TXT
    char real[13];                                                                  // As the storage has it : file.txt
} NODE;

typedef struct {
    NODE *nodes;                                                                    // What the storage has,
    int nodeCount;
    uint8_t fat[FAT_SECTORS * SECTOR];                                              // what DOS has,
    uint8_t root[ROOT_SECTORS * SECTOR];
    uint8_t *held[TABLE_SIZE];                                                      // the clusters in memory (or NULL),
    bool changed[TABLE_SIZE];                                                       // (DOS wrote them, and they aren't saved)
    uint16_t owner[TABLE_SIZE];                                                     // and whose each is : its node (or NONE),
    uint16_t index[TABLE_SIZE];                                                     // and which of its clusters, from 0.
    int sinceWrite;                                                                 // Frames since a write (-1 : all saved)
} DRIVE;

typedef enum { KEEP, UPDATE, MOVE, WRITE } ACTION;                                  // What _HRDSave does to a file.

static DRIVE *drives[DRIVES];
static int driveCount;
static int heldCount;
static bool patched;                                                                // The BIOS has the traps in it.
static uint8_t lastStatus;

static uint8_t block[BLOCK];                                                        // Part of a file, in internal RAM (the SD
static int blockDrive = -1;                                                         // card's DMA) ; which drive's (-1 none),
static uint32_t blockNumber;                                                        // cluster and half.
static int32_t openFile = -1;                                                       // The file last read, kept open,
static int openDrive,openNode;                                                      // and whose it is.

// *******************************************************************************************
//
//                                      Small things
//
// *******************************************************************************************

static uint16_t _Get16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t _Get32(const uint8_t *p) { return _Get16(p) | ((uint32_t)_Get16(p + 2) << 16); }
static void _Put16(uint8_t *p,uint32_t v) { p[0] = v & 0xFF;p[1] = (v >> 8) & 0xFF; }
static void _Put32(uint8_t *p,uint32_t v) { _Put16(p,v);_Put16(p + 2,v >> 16); }

/**
 * @brief      Memory, all 0 : on the board in PSRAM, as malloc() gives small blocks from the
 *             internal RAM, which is wanted for other things.
 */
static void *_HRDMemory(uint32_t size) {
    #ifdef RUNTIME
    return calloc(1,size);
    #else
    return heap_caps_calloc(1,size,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    #endif
}

/**
 * @brief      A cluster's entry in a FAT : 12 bits, two to every three bytes.
 */
static uint16_t _HRDGetFAT(const uint8_t *fat,int cluster) {
    uint16_t v = _Get16(fat + cluster * 3 / 2);
    return (cluster & 1) ? v >> 4 : v & 0xFFF;
}

static void _HRDPutFAT(uint8_t *fat,int cluster,uint16_t value) {
    uint8_t *p = fat + cluster * 3 / 2;
    uint16_t v = _Get16(p);
    _Put16(p,(cluster & 1) ? (v & 0x000F) | (value << 4) : (v & 0xF000) | value);
}

/**
 * @brief      A name as DOS has it, from the storage's.
 *
 * @return     false if it isn't 8.3, of characters DOS takes.
 */
static bool _HRDNameToDOS(const char *real,char *name) {
    memset(name,' ',11);
    int at = 0,end = 8;
    for (const char *p = real;*p != '\0';p++) {
        if (*p == '.') {
            if (end == 11 || at == 0 || p[1] == '\0') return false;                 // (A second, the first, or the last.)
            at = 8;end = 11;
        } else {
            if (at == end || (!isalnum((unsigned char)*p) && strchr("!#$%&'()-@^_`{}~",*p) == NULL)) return false;
            name[at++] = (char)toupper((unsigned char)*p);
        }
    }
    return at > 0;
}

/**
 * @brief      And the other way, in lower case.
 *
 * @return     false if the storage can't have it.
 */
static bool _HRDNameFromDOS(const char *name,char *real) {
    char check[11],*q = real;
    for (int i = 0;i < 11;i++) {
        if (i == 8 && name[8] != ' ') *q++ = '.';
        if (name[i] != ' ') *q++ = (char)tolower((unsigned char)name[i]);
    }
    *q = '\0';
    return _HRDNameToDOS(real,check) && memcmp(check,name,11) == 0;
}

/**
 * @brief      A node's whole name on the storage.
 *
 * @return     false if it is too long.
 */
static bool _HRDPath(int drive,const NODE *nodes,int node,char *path) {
    char build[PATH_SIZE];
    int at = PATH_SIZE - 1;
    build[at] = '\0';
    for (;node != 0;node = nodes[node].parent) {                                    // From the end, back to the root.
        int n = (int)strlen(nodes[node].real);
        if (at < n + 8 + (int)sizeof(HARD_DISKS)) return false;
        at -= n;memcpy(build + at,nodes[node].real,(size_t)n);
        build[--at] = '/';
    }
    snprintf(path,PATH_SIZE,HARD_DISKS "/hd%d%s",drive,build + at);
    return true;
}

/**
 * @brief      The name a file being saved has until they all are.
 */
static void _HRDTemporary(int drive,int node,char *path) {
    snprintf(path,PATH_SIZE,HARD_DISKS "/hd%d-%d.new",drive,node);
}

/**
 * @brief      Forget the file kept open, and the block read.
 */
static void _HRDForget(void) {
    if (openFile >= 0) FSClose(openFile);
    openFile = -1;blockDrive = -1;
}

/**
 * @brief      Put a cluster in memory (its contents aren't read).
 *
 * @return     Its memory, or NULL if there is no more.
 */
static uint8_t *_HRDHold(DRIVE *d,int cluster) {
    if (d->held[cluster] == NULL && heldCount < MAX_HELD) {
        d->held[cluster] = _HRDMemory(CLUSTER);
        if (d->held[cluster] != NULL) heldCount++;
    }
    return d->held[cluster];
}

static void _HRDRelease(DRIVE *d,int cluster) {
    if (d->held[cluster] != NULL) { free(d->held[cluster]);heldCount--; }
    d->held[cluster] = NULL;d->changed[cluster] = false;
}

// *******************************************************************************************
//
//                              Making a disk from a directory
//
// *******************************************************************************************

static int _HRDCompare(const void *a,const void *b) {
    return memcmp(((const NODE *)a)->name,((const NODE *)b)->name,11);
}

/**
 * @brief      Take some clusters, one after another, and chain them.
 *
 * @param[in,out]  next   The next not used
 * @param[in]      count  How many
 *
 * @return     The first, 0 if there aren't that many.
 */
static uint16_t _HRDAllocate(DRIVE *d,int *next,uint32_t count) {
    if (count == 0 || count > (uint32_t)(TABLE_SIZE - *next)) return 0;
    int first = *next;
    for (uint32_t i = 0;i < count;i++) _HRDPutFAT(d->fat,first + (int)i,i == count - 1 ? LAST_CLUSTER : (uint16_t)(first + (int)i + 1));
    *next += (int)count;
    return (uint16_t)first;
}

/**
 * @brief      Make a directory entry.
 */
static void _HRDEntry(uint8_t *e,const char *name,const NODE *n) {
    memset(e,0,32);
    memcpy(e,name,11);
    e[11] = n->isDirectory ? 0x10 : 0x20;                                           // (A file : to be archived.)
    _Put16(e + 22,n->modified & 0xFFFF);_Put16(e + 24,n->modified >> 16);
    _Put16(e + 26,n->first);_Put32(e + 28,n->size);
}

/**
 * @brief      Read one directory of the storage : its files and directories become nodes (in
 *             order of name), and take their clusters.
 *
 * @param[in]      drive  The drive
 * @param[in]      node   The directory
 * @param[in,out]  next   The next cluster not used
 */
static void _HRDReadDirectory(int drive,int node,int *next) {
    DRIVE *d = drives[drive];
    char path[PATH_SIZE];
    int start = d->nodeCount;
    int32_t h = _HRDPath(drive,d->nodes,node,path) ? FSOpenDirectory(path) : -1;
    if (h < 0) {
        LOG("Hard disk : can't read a directory of hd%d",drive);
        return;
    }
    FSOBJECTINFO info;
    int32_t e;
    while ((e = FSReadDirectory(h,&info)) == 0 || e == FSERR_BADNAME) {
        if (e != 0 || info.name[0] == '.') continue;
        NODE *n = &d->nodes[d->nodeCount];
        if (d->nodeCount == MAX_NODES || (node == 0 && d->nodeCount - start == ROOT_ENTRIES)) {
            LOG("Hard disk : too many files in %s",path);
            break;
        }
        if (!_HRDNameToDOS(info.name,n->name)) {
            LOG("Hard disk : %s/%s isn't a name DOS can have",path,info.name);
            continue;
        }
        bool twice = false;                                                         // (readme and README, on Linux.)
        for (int i = start;i < d->nodeCount && !twice;i++) twice = memcmp(d->nodes[i].name,n->name,11) == 0;
        if (twice) continue;
        strcpy(n->real,info.name);
        n->parent = (uint16_t)node;n->isDirectory = info.isDirectory;
        n->size = info.isDirectory ? 0 : info.size;n->modified = ((uint32_t)info.date << 16) | info.time;
        n->first = 0;
        d->nodeCount++;
    }
    FSCloseDirectory(h);
    qsort(d->nodes + start,(size_t)(d->nodeCount - start),sizeof(NODE),_HRDCompare);

    int kept = start;                                                               // Clusters, for those there is room for.
    for (int i = start;i < d->nodeCount;i++) {
        NODE n = d->nodes[i];
        uint32_t count = n.isDirectory ? 1 : n.size / CLUSTER + (n.size % CLUSTER != 0);
        n.first = _HRDAllocate(d,next,count);
        if (count != 0 && n.first == 0) {
            LOG("Hard disk : no room for %s/%s",path,n.real);
            continue;
        }
        for (uint32_t k = 0;k < count;k++) {
            d->owner[n.first + k] = (uint16_t)kept;d->index[n.first + k] = (uint16_t)k;
        }
        d->nodes[kept++] = n;
    }
    d->nodeCount = kept;
}

/**
 * @brief      Write the entries of a directory, in the root or its clusters (the first is
 *             its already, the others are added).
 *
 * @param[in]      node   The directory
 * @param[in]      start  Its first child : they are together,
 * @param[in]      end    and what follows the last.
 * @param[in,out]  next   The next cluster not used
 *
 * @return     false if there isn't the memory, or the room.
 */
static bool _HRDWriteEntries(DRIVE *d,int node,int start,int end,int *next) {
    if (node == 0) {
        for (int i = start;i < end;i++) _HRDEntry(d->root + (i - start) * 32,d->nodes[i].name,&d->nodes[i]);
        return true;
    }
    NODE self = d->nodes[node],up = d->nodes[self.parent];
    int cluster = self.first;
    uint8_t *p = _HRDHold(d,cluster);
    if (p == NULL) return false;
    up.isDirectory = true;up.modified = self.modified;                              // (The root's cluster is 0, as DOS has it.)
    _HRDEntry(p,".          ",&self);_HRDEntry(p + 32,"..         ",&up);
    int at = 2;
    for (int i = start;i < end;i++,at++) {
        if (at == CLUSTER / 32) {                                                   // Full : another cluster.
            int more = _HRDAllocate(d,next,1);
            if (more == 0 || (p = _HRDHold(d,more)) == NULL) return false;
            _HRDPutFAT(d->fat,cluster,(uint16_t)more);
            cluster = more;at = 0;
        }
        _HRDEntry(p + at * 32,d->nodes[i].name,&d->nodes[i]);
    }
    return true;
}

/**
 * @brief      Make a drive from its directory.
 *
 * @return     false if it isn't there, or there isn't the memory.
 */
static bool _HRDOpen(int drive) {
    char path[PATH_SIZE];
    snprintf(path,PATH_SIZE,HARD_DISKS "/hd%d",drive);
    int32_t h = FSOpenDirectory(path);
    if (h < 0) return false;
    FSCloseDirectory(h);
    DRIVE *d = drives[drive] = _HRDMemory(sizeof(DRIVE));
    if (d == NULL || (d->nodes = _HRDMemory(MAX_NODES * sizeof(NODE))) == NULL) {
        LOG("Hard disk : no memory for hd%d",drive);
        return false;
    }
    d->sinceWrite = -1;
    memset(d->owner,0xFF,sizeof(d->owner));
    _HRDPutFAT(d->fat,0,0xFF8);_HRDPutFAT(d->fat,1,0xFFF);                          // (The first byte : a hard disk.)
    d->nodes[0].isDirectory = true;d->nodeCount = 1;
    int next = 2;
    for (int i = 0;i < d->nodeCount;i++) {                                          // (It grows as they are read.)
        if (!d->nodes[i].isDirectory) continue;
        int start = d->nodeCount;
        _HRDReadDirectory(drive,i,&next);
        if (!_HRDWriteEntries(d,i,start,d->nodeCount,&next)) {                      // Files that can't be seen might be
            LOG("Hard disk : hd%d has too much in it",drive);                       // written over, so not at all.
            return false;
        }
    }
    LOG("Hard disk : drive %c is /hd%d, %d files and directories, %dK free",'C' + drive,drive,
        d->nodeCount - 1,(TABLE_SIZE - next) * (CLUSTER / 1024));
    return true;
}

static void _HRDClose(int drive) {
    DRIVE *d = drives[drive];
    drives[drive] = NULL;
    if (d == NULL) return;
    for (int c = 0;c < TABLE_SIZE;c++) _HRDRelease(d,c);
    free(d->nodes);free(d);
}

// *******************************************************************************************
//
//                                  Reading and writing sectors
//
// *******************************************************************************************

/**
 * @brief      Read 4K of a cluster, from its file.
 *
 * @param[in]  half  0 or 1
 *
 * @return     It, in block, or NULL.
 */
static uint8_t *_HRDReadBlock(int drive,int cluster,int half) {
    DRIVE *d = drives[drive];
    uint32_t number = (uint32_t)cluster * 2 + (uint32_t)half;
    if (blockDrive == drive && blockNumber == number) return block;
    blockDrive = -1;
    memset(block,0,BLOCK);                                                          // (After the file's end, and if it
    int node = d->owner[cluster];                                                   // is nobody's, 0s.)
    if (node != NONE) {
        if (openFile < 0 || openDrive != drive || openNode != node) {
            char path[PATH_SIZE];
            _HRDForget();
            if (!_HRDPath(drive,d->nodes,node,path) || (openFile = FSOpen(path)) < 0) return NULL;
            openDrive = drive;openNode = node;
        }
        uint32_t start = (uint32_t)d->index[cluster] * CLUSTER + (uint32_t)half * BLOCK;
        if (start < d->nodes[node].size && (FSSeek(openFile,start) < 0 || FSRead(openFile,block,BLOCK) < 0)) {
            _HRDForget();
            return NULL;
        }
    }
    blockDrive = drive;blockNumber = number;
    return block;
}

/**
 * @brief      Put a cluster in memory, with what is in it.
 *
 * @return     Its memory, or NULL.
 */
static uint8_t *_HRDLoad(int drive,int cluster) {
    DRIVE *d = drives[drive];
    if (d->held[cluster] != NULL) return d->held[cluster];
    uint8_t *p = _HRDHold(d,cluster);
    if (p == NULL) return NULL;
    for (int half = 0;half < 2;half++) {
        uint8_t *from = _HRDReadBlock(drive,cluster,half);
        if (from == NULL) { _HRDRelease(d,cluster);return NULL; }
        memcpy(p + half * BLOCK,from,BLOCK);
    }
    return p;
}

/**
 * @brief      Make the partition table, or the boot sector.
 *
 * @param[in]  sector  0 the first, HIDDEN the second
 * @param[out] s       The sector, all 0
 */
static void _HRDMakeSector(uint32_t sector,uint8_t *s) {
    if (sector != 0 && sector != HIDDEN) return;
    s[510] = 0x55;s[511] = 0xAA;
    if (sector == 0) {                                                              // One partition, of DOS's, active.
        uint8_t *e = s + 0x1BE;
        int last = CYLINDERS - 1;
        e[0] = 0x80;e[1] = 1;e[2] = 1;                                              // (It starts at head 1, sector 1.)
        e[4] = 1;
        e[5] = HEADS - 1;e[6] = (uint8_t)(TRACK_SECTORS | ((last >> 2) & 0xC0));e[7] = last & 0xFF;
        _Put32(e + 8,HIDDEN);_Put32(e + 12,PARTITION);
    } else {                                                                        // DOS 2.11 wants a near jump first,
        s[0] = 0xE9;s[1] = 0xFD;s[2] = 0xFF;                                        // and then the sizes.
        memcpy(s + 3,"MINDSET ",8);
        _Put16(s + 11,SECTOR);s[13] = CLUSTER_SECTORS;
        _Put16(s + 14,1);s[16] = 2;
        _Put16(s + 17,ROOT_ENTRIES);_Put16(s + 19,PARTITION);
        s[21] = 0xF8;_Put16(s + 22,FAT_SECTORS);
        _Put16(s + 24,TRACK_SECTORS);_Put16(s + 26,HEADS);_Put16(s + 28,HIDDEN);
        s[30] = 0x80;
    }
}

/**
 * @brief      Find a sector to read.
 *
 * @param      made  512 bytes, for one that is made up
 *
 * @return     Its bytes, or NULL.
 */
static const uint8_t *_HRDRead(int drive,uint32_t sector,uint8_t *made) {
    DRIVE *d = drives[drive];
    if (sector <= HIDDEN) {
        memset(made,0,SECTOR);
        _HRDMakeSector(sector,made);
        return made;
    }
    sector -= HIDDEN;
    if (sector < ROOT_START) return d->fat + (sector - 1) % FAT_SECTORS * SECTOR;
    if (sector < DATA_START) return d->root + (sector - ROOT_START) * SECTOR;
    int cluster = 2 + (int)((sector - DATA_START) / CLUSTER_SECTORS);
    uint32_t offset = (sector - DATA_START) % CLUSTER_SECTORS * SECTOR;
    if (d->held[cluster] != NULL) return d->held[cluster] + offset;
    uint8_t *p = _HRDReadBlock(drive,cluster,(int)(offset / BLOCK));
    return p == NULL ? NULL : p + offset % BLOCK;
}

/**
 * @brief      A sector of the FAT written. What was in the clusters it frees isn't wanted.
 */
static void _HRDWriteFAT(DRIVE *d,uint32_t sector,const uint8_t *data) {
    int first = (int)(sector * SECTOR * 2 / 3) - 1,last = first + SECTOR * 2 / 3 + 2;
    if (first < 2) first = 2;
    if (last >= TABLE_SIZE) last = TABLE_SIZE - 1;
    bool used[SECTOR * 2 / 3 + 4];
    for (int c = first;c <= last;c++) used[c - first] = _HRDGetFAT(d->fat,c) != 0;
    memcpy(d->fat + sector * SECTOR,data,SECTOR);
    for (int c = first;c <= last;c++) {
        if (!used[c - first] || _HRDGetFAT(d->fat,c) != 0) continue;
        _HRDRelease(d,c);
        d->owner[c] = NONE;
    }
    blockDrive = -1;
}

/**
 * @brief      Write a sector.
 *
 * @return     The status.
 */
static uint8_t _HRDWrite(int drive,uint32_t sector,const uint8_t *data) {
    DRIVE *d = drives[drive];
    if (sector <= HIDDEN) return STATUS_FAULT;                                      // (FDISK and FORMAT.)
    sector -= HIDDEN;
    if (sector < ROOT_START) {
        if (sector <= FAT_SECTORS) _HRDWriteFAT(d,sector - 1,data);                 // (The second is the same one.)
    } else if (sector < DATA_START) {
        memcpy(d->root + (sector - ROOT_START) * SECTOR,data,SECTOR);
    } else {
        int cluster = 2 + (int)((sector - DATA_START) / CLUSTER_SECTORS);
        uint8_t *p = _HRDLoad(drive,cluster);
        if (p == NULL) {                                                            // Too much in memory : save what can be,
            HRDFlush();                                                             // and try again.
            if ((p = _HRDLoad(drive,cluster)) == NULL) {
                LOG("Hard disk : too much written to hd%d at once",drive);
                return STATUS_FAULT;
            }
        }
        memcpy(p + (sector - DATA_START) % CLUSTER_SECTORS * SECTOR,data,SECTOR);
        d->changed[cluster] = true;
    }
    d->sinceWrite = 0;
    return STATUS_OK;
}

// *******************************************************************************************
//
//                              Saving what DOS wrote, as files
//
// *******************************************************************************************

/**
 * @brief      Read the disk as DOS has left it : its files and directories, as nodes.
 *
 * @param[out] nodes  Them, up to MAX_NODES
 *
 * @return     How many, or -1 if it doesn't make sense (DOS may be half way through a change).
 */
static int _HRDReadDisk(DRIVE *d,NODE *nodes) {
    uint8_t *seen = _HRDMemory(TABLE_SIZE);                                         // Clusters in some chain already.
    if (seen == NULL) return -1;
    memset(&nodes[0],0,sizeof(NODE));
    nodes[0].isDirectory = true;
    int count = 1;
    for (int n = 0;n < count;n++) {
        int cluster = nodes[n].first;
        if (!nodes[n].isDirectory) {                                                // A file : its chain must be long enough.
            uint32_t length = 0;
            while (cluster >= 2 && cluster < TABLE_SIZE && !seen[cluster]) {
                seen[cluster] = 1;length++;
                cluster = _HRDGetFAT(d->fat,cluster);
            }
            if (nodes[n].first != 0 && cluster < 0xFF8) goto wrong;
            if ((uint64_t)length * CLUSTER < nodes[n].size) goto wrong;
            continue;
        }
        bool more = true;
        while (more) {                                                              // A directory : its entries.
            const uint8_t *e = d->root;
            int entries = ROOT_ENTRIES;
            if (n != 0) {
                if (cluster < 2 || cluster >= TABLE_SIZE || seen[cluster] || d->held[cluster] == NULL) goto wrong;
                seen[cluster] = 1;
                e = d->held[cluster];entries = CLUSTER / 32;
            }
            for (int i = 0;i < entries && more;i++,e += 32) {
                if (e[0] == 0) { more = false;continue; }                           // (The end.)
                if (e[0] == 0xE5 || e[0] == '.' || (e[11] & 0x08) != 0) continue;   // Deleted, . and .., the label.
                if (count == MAX_NODES) goto wrong;
                NODE *f = &nodes[count];
                memset(f,0,sizeof(NODE));
                memcpy(f->name,e,11);
                if (!_HRDNameFromDOS(f->name,f->real)) {
                    LOG("Hard disk : %.11s can't be saved with that name",f->name);
                    continue;
                }
                f->parent = (uint16_t)n;f->isDirectory = (e[11] & 0x10) != 0;
                f->first = _Get16(e + 26);f->size = f->isDirectory ? 0 : _Get32(e + 28);
                f->modified = _Get16(e + 22) | ((uint32_t)_Get16(e + 24) << 16);
                count++;
            }
            if (n == 0) break;
            cluster = _HRDGetFAT(d->fat,cluster);
            if (cluster >= 0xFF8) break;
        }
    }
    free(seen);
    return count;
wrong:
    free(seen);
    return -1;
}

/**
 * @brief      Write clusters of a file, from memory or wherever they are.
 *
 * @param[in]  f     The file (as DOS has it)
 * @param[in]  path  The file to write, which is there
 * @param[in]  old   NULL to write all of it, or what it was : then only what is different.
 *
 * @return     false if it can't be.
 */
static bool _HRDWriteFile(int drive,const NODE *f,const char *path,const NODE *old) {
    static uint8_t buffer[BLOCK];                                                   // (In internal RAM.)
    DRIVE *d = drives[drive];
    int32_t h = FSOpen((char *)path);
    if (h < 0) return false;
    bool ok = true;
    int cluster = f->first;
    for (uint32_t start = 0;start < f->size && ok;start += CLUSTER,cluster = _HRDGetFAT(d->fat,cluster)) {
        if (old != NULL && !d->changed[cluster]) continue;
        for (uint32_t at = 0;at < CLUSTER && start + at < f->size && ok;at += BLOCK) {
            uint32_t n = f->size - start - at;
            if (n > BLOCK) n = BLOCK;
            const uint8_t *from = d->held[cluster] != NULL ? d->held[cluster] + at
                                                           : _HRDReadBlock(drive,cluster,(int)(at / BLOCK));
            if (from == NULL) { ok = false;break; }
            memcpy(buffer,from,n);
            ok = FSSeek(h,start + at) >= 0 && FSWrite(h,buffer,n) == (int32_t)n;
        }
    }
    return FSClose(h) >= 0 && ok;
}

/**
 * @brief      Decide what to do for a file.
 *
 * @param[in]  f     The file, as DOS has it
 * @param[in]  old   The node its first cluster was (or the one with its name, if empty), NULL
 *                   if there isn't one
 * @param[in]  node  That node's number
 * @param[in]  same  It has the same name, in the same directory
 */
static ACTION _HRDDecide(int drive,const NODE *f,const NODE *old,int node,bool same) {
    DRIVE *d = drives[drive];
    if (old == NULL || f->size < old->size) return WRITE;                           // (There is no way to shorten one.)
    bool unchanged = f->size == old->size;
    int cluster = f->first;
    for (uint32_t k = 0;k * CLUSTER < f->size;k++,cluster = _HRDGetFAT(d->fat,cluster)) {
        if (d->changed[cluster]) { unchanged = false;continue; }
        if (d->owner[cluster] != node || d->index[cluster] != k) return WRITE;      // Part of another file, or nothing.
        if (f->size != old->size && (k + 1) * CLUSTER > old->size) return WRITE;    // Longer, but not written to.
    }
    if (unchanged) return same ? KEEP : MOVE;
    return same ? UPDATE : WRITE;
}

/**
 * @brief      Make the directory on the storage what DOS's disk is.
 *
 * @return     false if it couldn't be : what DOS wrote is still in memory.
 */
static bool _HRDSave(int drive) {
    DRIVE *d = drives[drive];
    char path[PATH_SIZE],temporary[PATH_SIZE];
    NODE *nodes = _HRDMemory(MAX_NODES * sizeof(NODE));                             // As DOS has it,
    uint16_t *was = _HRDMemory(MAX_NODES * sizeof(uint16_t));                       // the old node of each (or NONE),
    uint8_t *action = _HRDMemory(MAX_NODES);                                        // what to do with each,
    bool *stays = _HRDMemory(MAX_NODES * sizeof(bool));                             // and whether each old one is still used.
    bool ok = false;
    int written = 0;                                                                // New files up to here, to remove.
    int count = -1;
    if (nodes == NULL || was == NULL || action == NULL || stays == NULL) goto finish;
    if ((count = _HRDReadDisk(d,nodes)) < 0) goto finish;

    was[0] = 0;stays[0] = true;action[0] = KEEP;                                    // The root is the root.
    for (int i = 1;i < count;i++) {                                                 // Find what each one was, if anything.
        NODE *n = &nodes[i];
        int up = was[n->parent];
        int o = (n->first >= 2 && n->first < TABLE_SIZE) ? d->owner[n->first] : NONE;
        if (o != NONE && (stays[o] || d->nodes[o].isDirectory != n->isDirectory || d->index[n->first] != 0)) o = NONE;
        bool same = o != NONE && up != NONE && d->nodes[o].parent == up && memcmp(d->nodes[o].name,n->name,11) == 0;
        int named = same ? o : NONE;
        for (int k = 1;k < d->nodeCount && named == NONE && up != NONE;k++) {       // Was there one of that name there ?
            if (d->nodes[k].parent == up && memcmp(d->nodes[k].name,n->name,11) == 0) named = k;
        }
        if (named != NONE && d->nodes[named].isDirectory == n->isDirectory) strcpy(n->real,d->nodes[named].real);
        if (n->isDirectory) {
            was[i] = (uint16_t)(same ? o : NONE);                                   // (One that has moved is a new one.)
            action[i] = same ? KEEP : WRITE;
        } else {
            if (n->size == 0 && named != NONE && !d->nodes[named].isDirectory && d->nodes[named].size == 0 && !stays[named]) {
                o = named;same = true;
            }
            action[i] = (uint8_t)_HRDDecide(drive,n,o == NONE ? NULL : &d->nodes[o],o,same);
            was[i] = (uint16_t)(action[i] == WRITE ? NONE : o);
        }
        if (was[i] != NONE) stays[was[i]] = true;
        if (!_HRDPath(drive,nodes,i,path)) {
            LOG("Hard disk : %s is too deep to be saved",n->real);
            goto finish;
        }
    }

    for (int i = 1;i < count;i++) {                                                 // First, all that is new is written
        if (nodes[i].isDirectory || action[i] != WRITE) continue;                   // beside the directory.
        _HRDTemporary(drive,i,temporary);
        written = i + 1;
        if (FSCreate(temporary) < 0 || !_HRDWriteFile(drive,&nodes[i],temporary,NULL)) goto finish;
    }
    for (int i = 1;i < count;i++) {                                                 // Then the files written to, in place.
        if (action[i] != UPDATE) continue;
        _HRDForget();
        if (!_HRDPath(drive,d->nodes,was[i],path) || !_HRDWriteFile(drive,&nodes[i],path,&d->nodes[was[i]])) goto finish;
    }
    _HRDForget();

    ok = true;                                                                      // Everything is on the storage : now
    for (int i = 1;i < count;i++) {                                                 // the names. Those moving go out,
        if (action[i] != MOVE) continue;
        _HRDTemporary(drive,i,temporary);
        if (!_HRDPath(drive,d->nodes,was[i],path) || FSRename(path,temporary) < 0) LOG("Hard disk : can't move %s",path);
    }
    for (int k = d->nodeCount - 1;k > 0;k--) {                                      // what is gone is deleted (what is in a
        if (stays[k] || !_HRDPath(drive,d->nodes,k,path)) continue;                 // directory comes after it, so first),
        if ((d->nodes[k].isDirectory ? FSDeleteDirectory(path) : FSDelete(path)) < 0) LOG("Hard disk : can't delete %s",path);
    }
    for (int i = 1;i < count;i++) {                                                 // and the new put in their places.
        if (action[i] != WRITE && action[i] != MOVE) continue;
        _HRDPath(drive,nodes,i,path);
        if (nodes[i].isDirectory) {
            if (FSCreateDirectory(path) < 0) LOG("Hard disk : can't make %s",path);
        } else {
            _HRDTemporary(drive,i,temporary);
            if (FSRename(temporary,path) < 0) LOG("Hard disk : %s is still called %s",path,temporary);
        }
    }

    for (int c = 2;c < TABLE_SIZE;c++) d->owner[c] = NONE;                          // Now the files are what DOS has : their
    for (int i = 1;i < count;i++) {                                                 // clusters are read from them.
        int cluster = nodes[i].first;
        if (nodes[i].isDirectory) {
            d->owner[cluster] = (uint16_t)i;d->index[cluster] = 0;
            continue;
        }
        for (uint32_t k = 0;k * CLUSTER < nodes[i].size;k++,cluster = _HRDGetFAT(d->fat,cluster)) {
            _HRDRelease(d,cluster);
            d->owner[cluster] = (uint16_t)i;d->index[cluster] = (uint16_t)k;
        }
    }
    NODE *previous = d->nodes;
    d->nodes = nodes;d->nodeCount = count;nodes = previous;

finish:
    _HRDForget();
    if (!ok) {
        for (int i = 1;i < written;i++) {                                           // (Only some : as many as were written.)
            if (nodes[i].isDirectory || action[i] != WRITE) continue;
            _HRDTemporary(drive,i,temporary);
            FSDelete(temporary);
        }
        LOG("Hard disk : hd%d not saved%s",drive,count < 0 ? " yet, DOS is changing it" : "");
    }
    free(nodes);free(was);free(action);free(stays);
    return ok;
}

/**
 * @brief      Save what has been written to the hard disks, now.
 */
void HRDFlush(void) {
    for (int i = 0;i < driveCount;i++) {
        if (drives[i]->sinceWrite < 0) continue;
        drives[i]->sinceWrite = -1;                                                 // (If it can't be, the next write
        _HRDSave(i);                                                                // has it tried again.)
    }
}

/**
 * @brief      Once a frame : save, a while after DOS has finished writing.
 */
void HRDUpdate(void) {
    for (int i = 0;i < driveCount;i++) {
        if (drives[i]->sinceWrite >= 0 && ++drives[i]->sinceWrite >= SETTLE_FRAMES) {
            drives[i]->sinceWrite = -1;
            _HRDSave(i);
        }
    }
}

/**
 * @brief      How many hard disks there are (since the reset).
 */
int HRDCount(void) {
    return patched ? driveCount : 0;
}

// *******************************************************************************************
//
//                                          The BIOS
//
// *******************************************************************************************

/**
 * @brief      Put a jump in the BIOS.
 */
static void _HRDJump(uint8_t *bios,uint16_t from,uint16_t to) {
    bios[from] = 0xE9;
    _Put16(bios + from + 1,(uint16_t)(to - (from + 3)));
}

/**
 * @brief      Patch the BIOS.
 *
 * @param      bios  Its 32K, as it was
 */
static void _HRDPatch(uint8_t *bios) {
    static const uint8_t int13[3] = { 0xFB,0x53,0x51 };                             // STI, PUSH BX, PUSH CX
    static const uint8_t int19[4] = { 0x33,0xC0,0xCD,0x13 };                        // XOR AX,AX ; INT 13H
    if (memcmp(bios + INT13,int13,sizeof(int13)) != 0 || memcmp(bios + INT19_NO_DISK,int19,sizeof(int19)) != 0) {
        LOG("Hard disk : only BIOS 1.7 can be patched for it");
        return;
    }
    uint16_t p = CODE;
    bios[p++] = TRAP_OPCODE;bios[p++] = TRAP_INT13;                                 // INT 13H : the trap goes back to the
    memcpy(bios + p,int13,sizeof(int13));p += sizeof(int13);                        // caller if it is for a hard disk.
    _HRDJump(bios,p,INT13 + 3);p += 3;                                              // If not, as it was.
    _HRDJump(bios,INT13,CODE);
    _HRDJump(bios,INT19_NO_DISK,p);
    memcpy(bios + p,int19,sizeof(int19));p += sizeof(int19);                        // INT 19H : reset the floppy drive, then
    bios[p++] = TRAP_OPCODE;bios[p++] = TRAP_INT19;                                 // the trap goes to DOS if it is there.
    _HRDJump(bios,p,INT19_NO_DISK + sizeof(int19));                                 // If not, as it was.

    uint8_t *t = bios + TABLE;                                                      // The parameters, as the XT has them.
    memset(t,0,16);
    _Put16(t,CYLINDERS);t[2] = HEADS;
    _Put16(t + 3,CYLINDERS);_Put16(t + 5,CYLINDERS);                                // (No reduced current, or precompensation.)
    t[7] = 11;t[9] = 0x0C;t[10] = 0xB4;t[11] = 0x28;                                // (Correction length, timeouts.)

    uint16_t sum = 0;                                                               // All its words, to come to 0.
    _Put16(bios + BALANCE,0);
    for (int i = 0;i < 0x8000;i += 2) sum += _Get16(bios + i);
    _Put16(bios + BALANCE,(uint16_t)(0 - sum));
    patched = true;
}

/**
 * @brief      The machine is being reset : save what was written, see which directories there
 *             are now, and patch the BIOS if there are any.
 *
 * @param      bios  Its 32K, as it was
 */
void HRDReset(uint8_t *bios) {
    HRDFlush();
    _HRDForget();
    for (int i = 0;i < DRIVES;i++) _HRDClose(i);
    driveCount = 0;patched = false;lastStatus = STATUS_OK;
    if (!STGIsAvailable()) return;
    while (driveCount < DRIVES && _HRDOpen(driveCount)) driveCount++;
    if (driveCount < DRIVES) _HRDClose(driveCount);                                 // (One that couldn't be made.)
    if (driveCount > 0) _HRDPatch(bios);
}

/**
 * @brief      INT 13H : the call for a hard disk.
 *
 * @param[out] transferred  Sectors moved, for the time it takes
 *
 * @return     The status.
 */
static uint8_t _HRDCall(uint32_t *transferred) {
    uint16_t *w = cpu86.r.w;
    uint8_t command = w[CPU86_AX] >> 8,count = w[CPU86_AX] & 0xFF;
    uint8_t ch = w[CPU86_CX] >> 8,cl = w[CPU86_CX] & 0xFF,dh = w[CPU86_DX] >> 8;
    int drive = (w[CPU86_DX] & 0xFF) - 0x80;
    if (command == 0x01) return lastStatus;
    if (drive >= driveCount) return STATUS_NO_DRIVE;
    uint32_t sector;
    switch (command) {
        case 0x00: case 0x0C: case 0x0D: case 0x10: case 0x11:
            return STATUS_OK;
        case 0x08:                                                                  // The last cylinder, sector and head,
            w[CPU86_CX] = (uint16_t)((((CYLINDERS - 1) & 0xFF) << 8) | (((CYLINDERS - 1) >> 2) & 0xC0) | TRACK_SECTORS);
            w[CPU86_DX] = (uint16_t)(((HEADS - 1) << 8) | driveCount);              // and how many drives.
            return STATUS_OK;
        case 0x02: case 0x03: case 0x04:                                            // As the XT has them,
            if (dh >= HEADS || (cl & 0x3F) < 1 || (cl & 0x3F) > TRACK_SECTORS) return STATUS_SECTOR;
            sector = ((ch | ((uint32_t)(cl & 0xC0) << 2)) * HEADS + dh) * TRACK_SECTORS + (cl & 0x3F) - 1;
            break;
        case 0x82: case 0x83: case 0x84:                                            // and Mindset's, counted from 0.
            sector = ((uint32_t)dh << 16) | w[CPU86_CX];
            break;
        default:
            return STATUS_COMMAND;
    }
    if (sector + count > HIDDEN + PARTITION) return STATUS_SECTOR;
    *transferred = count;
    if ((command & 0x7F) == 0x04) return STATUS_OK;                                 // (Verify.)
    uint32_t address = ((uint32_t)cpu86.seg[CPU86_ES] << 4) + w[CPU86_BX];
    uint8_t data[SECTOR];
    for (int n = 0;n < count;n++,sector++) {
        if ((command & 0x7F) == 0x02) {
            const uint8_t *from = _HRDRead(drive,sector,data);
            if (from == NULL) return STATUS_FAULT;
            for (int i = 0;i < SECTOR;i++) MCHPoke(address++,from[i]);
        } else {
            for (int i = 0;i < SECTOR;i++) data[i] = MCHPeek(address++);
            uint8_t status = _HRDWrite(drive,sector,data);
            if (status != STATUS_OK) return status;
        }
    }
    return STATUS_OK;
}

/**
 * @brief      Load one of DOS's two files from the top of drive C.
 *
 * @param[in]  name     As DOS has it
 * @param[in]  address  Where to
 * @param[in]  limit    The most it can be
 *
 * @return     Its size, 0 if it isn't there or won't go.
 */
static uint32_t _HRDLoadFile(const char *name,uint32_t address,uint32_t limit) {
    DRIVE *d = drives[0];
    for (int i = 1;i < d->nodeCount;i++) {
        const NODE *n = &d->nodes[i];
        if (n->parent != 0 || n->isDirectory || memcmp(n->name,name,11) != 0 || n->size > limit) continue;
        int cluster = n->first;
        for (uint32_t at = 0;at < n->size;at++) {
            if (at != 0 && at % CLUSTER == 0) cluster = _HRDGetFAT(d->fat,cluster);
            const uint8_t *p = _HRDReadBlock(0,cluster,(int)(at % CLUSTER / BLOCK));
            if (p == NULL) return 0;
            MCHPoke(address + at,p[at % BLOCK]);
        }
        return n->size;
    }
    return 0;
}

/**
 * @brief      INT 19H, with no disk in drive A : start DOS from drive C. This is what a
 *             floppy's boot sector does : IO.SYS at 0060:0000 and MSDOS.SYS after it, then to
 *             IO.SYS with where that is in AX, and the drive in DL.
 */
static void _HRDBoot(void) {
    #define DOS_START   (0x600)
    #define DOS_END     (0x7A00)                                                    // (Below the stack, at 7C00.)
    HRDFlush();                                                                     // (So the files are as DOS left them.)
    uint32_t size = _HRDLoadFile("IO      SYS",DOS_START,DOS_END - DOS_START);
    bool knows = false;                                                             // Does it ask for hard disks ? (MOV DL,80H ;
    for (uint32_t i = 0;i + 4 <= size && !knows;i++) {                              // INT 13H.) DOS 2.00's doesn't, and couldn't
        knows = MCHPeek(DOS_START + i) == 0xB2 && MCHPeek(DOS_START + i + 1) == 0x80 &&     // go on from here.
                MCHPeek(DOS_START + i + 2) == 0xCD && MCHPeek(DOS_START + i + 3) == 0x13;
    }
    uint32_t next = (size + SECTOR - 1) / SECTOR * SECTOR;
    if (!knows || _HRDLoadFile("MSDOS   SYS",DOS_START + next,DOS_END - DOS_START - next) == 0) {
        LOG("Hard disk : can't start from drive C (it needs DOS 2.11's io.sys, msdos.sys and command.com)");
        return;
    }
    cpu86.seg[CPU86_CS] = 0x60;cpu86.ip = 0;
    cpu86.seg[CPU86_DS] = cpu86.seg[CPU86_SS] = 0;cpu86.seg[CPU86_ES] = 0x60;
    cpu86.r.w[CPU86_SP] = 0x7C00;
    cpu86.r.w[CPU86_AX] = (uint16_t)next;cpu86.r.w[CPU86_DX] = 0x80;
    cpu86.flags = CPU86_F_FIXED | CPU86_F_IF;
}

/**
 * @brief      The 80186 has met an opcode it hasn't got : is it one of the traps ? (CS:IP is
 *             after the opcode.)
 *
 * @param[in]  opcode  It
 *
 * @return     The cycles it took, or -1 if it isn't.
 */
int HRDTrap(uint8_t opcode) {
    if (!patched || opcode != TRAP_OPCODE || cpu86.seg[CPU86_CS] != BIOS) return -1;
    uint8_t wanted = MCHPeek(((uint32_t)BIOS << 4) + cpu86.ip++);
    uint8_t zero = 0;
    for (int i = 0;i < 4;i++) zero |= MCHPeek(0x41 * 4 + i);
    if (zero == 0) {                                                                // INT 41H : how DOS knows there is a hard
        MCHPoke(0x41 * 4,TABLE & 0xFF);MCHPoke(0x41 * 4 + 1,TABLE >> 8);            // disk. (The BIOS clears it as it starts,
        MCHPoke(0x41 * 4 + 2,BIOS & 0xFF);MCHPoke(0x41 * 4 + 3,BIOS >> 8);          // and calls INT 13H before DOS does.)
    }
    if (wanted == TRAP_INT19) {
        _HRDBoot();
        return CALL_CYCLES;
    }
    if ((cpu86.r.w[CPU86_DX] & 0x80) == 0) return 0;                                // A floppy drive : go on.
    MCHDiskUsed();                                                                  // (Run flat out a while : main.c.)

    uint32_t transferred = 0;
    lastStatus = _HRDCall(&transferred);
    cpu86.r.w[CPU86_AX] = (uint16_t)((cpu86.r.w[CPU86_AX] & 0xFF) | (lastStatus << 8));

    uint16_t stack[3];                                                              // Then as IRET does : IP, CS and the flags,
    uint32_t base = (uint32_t)cpu86.seg[CPU86_SS] << 4;                             // with the carry from the status.
    for (int i = 0;i < 3;i++) {
        stack[i] = MCHPeek(base + cpu86.r.w[CPU86_SP]);
        stack[i] |= (uint16_t)(MCHPeek(base + (uint16_t)(cpu86.r.w[CPU86_SP] + 1)) << 8);
        cpu86.r.w[CPU86_SP] += 2;
    }
    cpu86.ip = stack[0];cpu86.seg[CPU86_CS] = stack[1];
    cpu86.flags = (uint16_t)((stack[2] & CPU86_F_MASK & ~CPU86_F_CF) | CPU86_F_FIXED | (lastStatus != 0 ? CPU86_F_CF : 0));
    return CALL_CYCLES + (int)transferred * SECTOR_CYCLES;
}
