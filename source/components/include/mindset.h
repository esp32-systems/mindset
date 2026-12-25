// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      mindset.h
//      Purpose :   Single include file for the whole library : an application includes
//                  this, and gets every part's interface.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once

#include "common_module.h"                                                          // Hardware & logging
#include "display_module.h"                                                         // HDMI display
#include "usb_module.h"                                                             // USB devices
#include "keyboard_module.h"                                                        // Keyboard
#include "hid_module.h"                                                             // Mouse and gamepad
#include "sound_module.h"                                                           // Sound output
#include "storage_module.h"                                                         // Files : SD card or USB key
#include "clock_module.h"                                                           // The time
#include "control_module.h"                                                         // control.py
#include "mindset_module.h"                                                         // The Mindset
