// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      filedirect.c
//      Purpose :   Operations on complete files/directories (e.g. no open/close)
//      Date :      4th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include "runtime.h"

/**
 * @brief      Create a new file, deleting the old one if it exists.
 *
 * @param      fileName  File Name to create
 *
 * @return     error code or 0
 */
int32_t FSCreate(char *fileName) {
    CHECKFSAVAILABLE();                                                             // Storage available ?
    FILE *fil;
    if (!FSProcessFileName(&fileName)) return FSERR_BADNAME;
    unlink(fileName);                                                               // Delete any existing file.
    fil = fopen(fileName,"w");                                                      // Try to create it.
    if (fil == NULL) return FSMapErrorCode();                                       // We couldn't for some reason.
    fclose(fil);                                                                    // Close it straight away.
    return 0;
}

/**
 * @brief      Delete a file if it exists.
 *             
 * @param      fileName  File Name to delete
 *
 * @return     0 
 */
int32_t FSDelete(char *fileName) {
    CHECKFSAVAILABLE();                                                             // Storage available ?
    if (!FSProcessFileName(&fileName)) return FSERR_BADNAME;
    unlink(fileName);
    return 0;
}

/**
 * @brief      Rename (or move) a file or directory.
 *
 * @param      oldName  Its name
 * @param      newName  The new name, which must not exist
 *
 * @return     error code or 0
 */
int32_t FSRename(char *oldName,char *newName) {
    CHECKFSAVAILABLE();                                                             // Storage available ?
    char old[520];
    if (!FSProcessFileName(&oldName)) return FSERR_BADNAME;
    if (strlen(oldName) >= sizeof(old)) return FSERR_BADNAME;
    strcpy(old,oldName);                                                            // (The name is in a static buffer.)
    if (!FSProcessFileName(&newName)) return FSERR_BADNAME;
    if (rename(old,newName) != 0) return FSMapErrorCode();
    return 0;
}

/**
 * @brief      Create a directory, ignored if it already exists.
 *
 * @param      dirName  Directory to create
 *
 * @return     error code or 0.
 */
int32_t FSCreateDirectory(char *dirName) {
    CHECKFSAVAILABLE();                                                             // Storage available ?
    if (!FSProcessFileName(&dirName)) return FSERR_BADNAME;
    #ifdef _WIN32
    int r = mkdir(dirName);                                                         // Windows (MinGW) has no permissions argument.
    #else
    int r = mkdir(dirName,0755);
    #endif
    if (r == 0 || errno == EEXIST) return 0;                                        // (errno only means anything when it
    return FSMapErrorCode();                                                        // failed.) Ignore exist errors.
}

/**
 * @brief      Delete a directory if it exists
 *
 * @param      dirName  Directory to delete
 *
 * @return     error code or 0.
 */
int32_t FSDeleteDirectory(char *dirName) {
    CHECKFSAVAILABLE();                                                             // Storage available ?
    if (!FSProcessFileName(&dirName)) return FSERR_BADNAME;
    rmdir(dirName);
    return 0;
}

