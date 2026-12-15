// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      filesupport.c
//      Purpose :   File I/O Support routines
//      Date :      4th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include "runtime.h"
#include "sys/stat.h"
#include "errno.h"
#include "dirent.h"

#define MAXFILESDIRS    (8)                                                         // Max # of files/directories open.

//
//      Each represents a file or directory.
//
struct _filedirRecord {
    enum { Unused, File, Directory } type;                                          // What each record holds.
    union {
        FILE *file;                                                                 // FatFS file structure
        DIR  *directory;                                                            // Directory object structure.
    } ff;
} fsObject[MAXFILESDIRS];

/**
 * @brief      Initialise the file system wrapper.
 */
void FSInitialise(void) {
    for (int i = 0;i < MAXFILESDIRS;i++) fsObject[i].type = Unused;                 // Set all types to unused.
    FSCDInitialise();                                                               // Initialise the chdir() tracking.
}

/**
 * @brief      Validate a handle and convert it to the appropriate form (DIR or
 *             FIL) as a void.
 *
 * @param[in]  handle       File or Directory Handle
 * @param[in]  isDirectory  if true, expecting a directory, if false, expecting
 *                          a file.
 * @param      fsObjectPtr  pointer to a pointer to store the FIL or DIR
 *                          reference.
 *
 * @return     Error Code or 0
 */
int32_t FSGetValidateHandle(int32_t handle, bool isDirectory,void **fsObjectPtr) {
    if (handle < 0 || handle >= MAXFILESDIRS) return FSERR_BADHANDLE;               // Handle out of range.
    if (fsObject[handle].type == Unused) return FSERR_BADHANDLE;                    // Not actually in use
    if (fsObject[handle].type != (isDirectory ? Directory:File)) return FSERR_TYPE; // Wrong type of handle.
    *fsObjectPtr = (void *)&(fsObject[handle].ff);                                  // Return pointer to file/directory part.
    return 0;
}

/**
 * @brief      Map a FATFS Error code onto a USB Module one.
 *
 * @return     Error code (or 0 if no error)
 */
int32_t FSMapErrorCode(void) {
    int32_t e;
    switch(errno) {
        case 0:
            e = 0;break;
        case ENOENT:
            e = FSERR_EXIST;break;
        default:
            e = FSERR_SYSTEM;break;
    }
    return e;
}

/**
 * @brief      The storage (the board's SD card) is a directory on the PC : the current
 *             directory, unless -storage gives another.
 */
const char *storageDirectory = ".";

/**
 * @brief      Is a name a full path on the PC (/..., or C:... on Windows) ?
 */
static bool _IsPCPath(const char *name) {
    if (name[0] == '/' || name[0] == '\\') return true;
    return ((name[0] >= 'A' && name[0] <= 'Z') || (name[0] >= 'a' && name[0] <= 'z')) && name[1] == ':';
}

/**
 * @brief      Tidy a name : no double slashes, and \ on Windows.
 */
static void _TidyName(char *buffer) {
    char *p;
    while (p = strstr(buffer,"//"),p != NULL) {                                     // Remove any double slashes. Don't think Linux minds
        memmove(p,p+1,strlen(p+1)+1);                                               // but Windows uses it as a server marker ?
                                                                                    // (memmove : strcpy must not overlap.)
    }
    #if BACKSLASH==1                                                                // Make windows slashes correct.
    for (p = buffer;*p != '\0';p++) if (*p == '/') *p = '\\';
    #endif
}

/**
 * @brief      Preprocess a file or directory name. Names are in the storage directory, and
 *             can have directories in them (games/disk.d81) ; a full path on the PC that
 *             isn't in the storage directory (/home/me/disk.d81) is used as it is.
 *
 * @param      pFileName  pointer to the file name string.
 *
 * @return     true if valid, false if too long.
 */

bool FSProcessFileName(char **pFileName) {
    static char buffer[512];
    struct stat info;
    char *original = *pFileName;
    if (_IsPCPath(original) && strlen(original) < sizeof(buffer)) {                // A full path : on the PC, not the storage ?
        strcpy(buffer,original);_TidyName(buffer);
        char *name = FSCDMapCurrentName(original);
        static char inStorage[512];
        bool inStore = name != NULL &&
            snprintf(inStorage,sizeof(inStorage),"%s/%s",storageDirectory,name) < (int)sizeof(inStorage);
        if (inStore) _TidyName(inStorage);
        if (stat(buffer,&info) == 0 && !(inStore && stat(inStorage,&info) == 0)) {
            *pFileName = buffer;
            return true;
        }
    }
    char *name = FSCDMapCurrentName(original);                                      // Make it absolute.
    if (name == NULL) return false;                                                 // Too long.
    if (snprintf(buffer,sizeof(buffer),"%s/%s",storageDirectory,name) >= (int)sizeof(buffer))
        return false;                                                               // Too long.
    _TidyName(buffer);
    *pFileName = buffer;
    return true;
}

/**
 * @brief      Allocate a record to be used to hold a file or directory object
 *
 * @param[in]  isDirectory  true for directory, false for file
 *
 * @return     handle of the record to used or -1 if none available.
 */
int32_t FSAllocateRecord(bool isDirectory) {
    for (int32_t i = 0;i < MAXFILESDIRS;i++) {
        if (fsObject[i].type == Unused) {
            fsObject[i].type = isDirectory ? Directory : File;
            return i;
        }
    }
    return -1;
}

/**
 * @brief      Free a record in the file/directory structure.
 *
 * @param[in]  handle  The handle
 */
void FSFreeRecord(int32_t handle) {
    fsObject[handle].type = Unused;
}

/**
 * @brief      Start the storage : in the runtime, the storage directory the runtime is run
 *             from (source/runtime/storage).
 */
void STGInitialise(void) {
    static bool isInitialised = false;
    if (isInitialised) return;
    isInitialised = true;
    FSInitialise();
}

/**
 * @brief      The storage directory is always there.
 *
 * @return     true
 */
bool STGIsAvailable(void) {
    return true;
}
