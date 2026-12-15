// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      machine_local.h
//      Purpose :   The Mindset : what the machine's files share.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once
#include "common_module.h"
#include "cpu80186.h"
#include "cpu80186_peripherals.h"
#include "mcs48.h"
#include "machine.h"

//
//      I/O (io.c) : the 80186's IN and OUT, as bytes and words. The Mindset's devices sit
//      on the low byte of a 16 bit bus ; the PCB has 16 bit registers.
//
uint8_t IORead8(uint16_t port);
void IOWrite8(uint16_t port,uint8_t data);
uint16_t IORead16(uint16_t port);
void IOWrite16(uint16_t port,uint16_t data);
void IOReset(void);
