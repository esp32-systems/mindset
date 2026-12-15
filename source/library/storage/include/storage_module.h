// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      storage_module.h
//      Purpose :   Storage : files and directories on the microSD card (or a USB key, if
//                  USESDCARD is 0 : see common_module.h).
//      Date :      11th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "common_module.h"

void STGInitialise(void);                                                           // Start the storage (and the USB, for a key).
APIX bool STGIsAvailable(void);                                                     // True if the card (or key) is mounted.

#define FS_MAXFILENAMESIZE (128)                                                    // Max size of a filename

typedef struct _fsobjectInfo {                                                      // Structure to return dictionary search object
    bool isDirectory;
    uint32_t size;
    uint32_t modified;                                                              // When, as DOS has it : the date (high), time
    char name[FS_MAXFILENAMESIZE+1];
} FSOBJECTINFO;

APIX int32_t FSCreate(char *fileName);                                              // File & Directory prototypes.
APIX int32_t FSDelete(char *fileName);
APIX int32_t FSRename(char *oldName,char *newName);
APIX int32_t FSCreateDirectory(char *dirName);
APIX int32_t FSDeleteDirectory(char *dirName);
APIX int32_t FSChangeDirectory(char *newDir);
APIX char *FSGetCurrentDirectory(void);

APIX int32_t FSOpenDirectory(char *dirName);
APIX int32_t FSReadDirectory(int32_t handle,FSOBJECTINFO *fso);
APIX int32_t FSCloseDirectory(int32_t handle);

APIX int32_t FSOpen(char *fileName);
APIX int32_t FSRead(int32_t handle,void *data,uint32_t size);
APIX int32_t FSWrite(int32_t handle,void *data,uint32_t size);
APIX int32_t FSSeek(int32_t handle,uint32_t position);
APIX int32_t FSTell(int32_t handle);
APIX int32_t FSClose(int32_t handle);

#define FSERR_BADNAME       (-1)                                                    // Bad file name.
#define FSERR_SYSTEM        (-2)                                                    // System error.
#define FSERR_EXIST         (-3)                                                    // File/Path/Directory bad
#define FSERR_PROTECTED     (-4)                                                    // File or Volume locked/read only.
#define FSERR_BADHANDLE     (-5)                                                    // Bad Handle (out of range/ not open)
#define FSERR_TYPE          (-6)                                                    // File handle on Directory func or vice versa.
#define FSERR_EOF           (-7)                                                    // End of Read Directory/File
#define FSERR_STORAGE       (-8)                                                    // No storage available.
