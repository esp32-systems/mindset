// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      control_module.h
//      Purpose :   Control of the Mindset from the PC, over the serial link, interface.
//      Date :      25th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once

#include "common_module.h"

void CTLUpdate(void);                                                               // Do any commands that have come.
void CTLSetWaiting(bool on);                                                        // There is no machine yet : only files, and pictures

//
//      The application's menu, for the MENU command. Without this, it says that it is shut.
//
typedef struct {
    int rows,columns;
    bool (*isOpen)(void);
    int (*selected)(void);                                                          // The row chosen
    const char *(*text)(int row);                                                   // What it shows
} CTLMENU;

void CTLSetMenu(const CTLMENU *menu);
