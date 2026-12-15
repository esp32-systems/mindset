// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      control_module.h
//      Purpose :   Control of the Mindset from the PC, over the serial link : interface.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk)
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once

#include "common_module.h"

void CTLUpdate(void);                                                               // Do any commands that have come.
bool CTLIsPaused(void);                                                             // The Mindset is paused (PAUSE).
