// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      directory.c
//      Purpose :   Directory functions
//      Date :      4th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include "storage_module.h"
#include "storage_module_local.h"

/**
 * @brief      Open a directory for reading
 *
 * @param      dirName  Directory name to open
 *
 * @return     Error code (-ve) Directory Handle (+ve, 0)
 */
int32_t FSOpenDirectory(char *dirName) {
    CHECKFSAVAILABLE();                                                             // Storage available ?
    FF_DIR *pDir;
    if (!FSProcessFileName(&dirName)) return FSERR_BADNAME;                         // Validate name
    int32_t newHandle = FSAllocateRecord(true);                                     // Allocate directory record
    if (newHandle < 0) return newHandle;                                            // Failed for some reason (probably too many open)
    int32_t err = FSGetValidateHandle(newHandle,true,(void **)&pDir);               // Validate the handle and get the directory object.
    if (err != 0) LOG("Failure !!");
    FRESULT fr = f_opendir(pDir,dirName);                                           // Open for reading.
    if (fr != FR_OK) {                                                              // Did it fail ?
        FSFreeRecord(newHandle);                                                    // If so don't need the new record
        return FSMapErrorCode(fr);                                                  // Return error code.
    }
    return newHandle;
}

/**
 * @brief      Read the next directory record. Note this is not sorted.
 *
 * @param[in]  handle  Directory handle
 * @param      fso     Pointer to an information structure
 *
 * @return     0 or error code. FSERR_BADNAME if the name is longer than
 *             FS_MAXFILENAMESIZE ; reading again continues with the next entry.
 */
int32_t FSReadDirectory(int32_t handle,FSOBJECTINFO *fso) {
    CHECKFSAVAILABLE();                                                             // Storage available ?
    FF_DIR *pDir;
    FILINFO fInfo;
    int32_t err = FSGetValidateHandle(handle,true,(void **)&pDir);                  // Validate the handle and get the directory object.
    if (err != 0) return err;
    FRESULT res = f_readdir(pDir,&fInfo);                                           // Read next element.
    if (res != FR_OK) return FSMapErrorCode(res);                                   // All the other error codes (fInfo not valid)
    if (fInfo.fname[0] == 0) return FSERR_EOF;                                      // End of directory read, return EOF.
    if (strlen(fInfo.fname) > FS_MAXFILENAMESIZE) return FSERR_BADNAME;             // Name too long for the structure.
    strcpy(fso->name,fInfo.fname);                                                  // Fill in the structure, name first (need to improve this)
    fso->isDirectory = (fInfo.fattrib & AM_DIR) != 0;                               // Directory flag.
    fso->modified = ((uint32_t)fInfo.fdate << 16) | fInfo.ftime;
    fso->size = fInfo.fsize;                                                        // Size of file.
    return 0;
}

/**
 * @brief      Close directory read
 *
 * @param[in]  handle  File System Object handle
 *
 * @return     0 or error code.
 */
int32_t FSCloseDirectory(int32_t handle) {
    FF_DIR *pDir;
    int32_t err = FSGetValidateHandle(handle,true,(void **)&pDir);                  // Validate the handle and get the directory object.
    if (err != 0) return err;
    FSFreeRecord(handle);                                                           // Free up the handle.
    return FSMapErrorCode(f_closedir(pDir));                                        // Close it and return mapped error code.
}
