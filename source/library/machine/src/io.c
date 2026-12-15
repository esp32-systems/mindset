// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      io.c
//      Purpose :   The Mindset : the 80186's I/O space. The PCB goes to the 80186's
//                  peripherals, 0000-7FFF to the IBM trap, the rest to the devices.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The ports are those of documents/hardware.md ("I/O Map"). Each device is a range
//      in the table below, with the functions that read and write a byte of it. A word is
//      two bytes, the port and the next (the devices are on the low byte of the bus ; the
//      odd ports are the high byte).
//
//      Until a device is written (the stage is given), it is a stub : its reads give FF
//      and its writes are lost, and the first IO_LOG_LIMIT accesses to it are logged, with
//      where the CPU was. Every access to every device is counted, for MCHLogIOSummary()
//      (which shows what the BIOS is busy with, or waiting on).
//
//      The IBM trap's ports (0000-7FFF) are taken before the table (_IOIsTrap) : the trap
//      needs the port exactly (an odd one too) and the bus's 16 bits, as trap.c says.
//
//      -replay (MCHSetReplay) gives each IN the value MAME's did, from a file made by
//      scripts/tracecompare.py, to compare the two traces : see documents/status.md.
//
// *******************************************************************************************
// *******************************************************************************************

#include "machine_local.h"

#define IO_LOG_LIMIT    (16)                                                        // Accesses logged, for each device.

typedef struct _IODevice {
    uint16_t first,last;                                                            // Its ports
    const char *name;                                                               // What it is,
    const char *stage;                                                              // and the plan's stage that does it.
    uint8_t (*read)(uint16_t port);                                                 // Its functions : NULL for a stub.
    void (*write)(uint16_t port,uint8_t data);
    uint16_t (*read16)(uint16_t port);                                              // Or, for a 16 bit device, these : a
    void (*write16)(uint16_t port,uint16_t data);                                   // byte access is half a word (a write
    uint16_t lastWord[2];                                                           // keeps the other half as it was last
                                                                                    // written, for each even port).
    uint32_t logged;                                                                // Accesses logged so far,
    uint32_t reads,writes;                                                          // and counted since the last summary.
} IODEVICE;

//
//      The sound 8042, until stage 9 : always ready and silent. Its status (82A2) reads 00,
//      nothing waiting either way. (A stub's FF says its input is full, and the BIOS
//      then waits 0.8 seconds, twice 65536 polls, for every sound command : F800:1597.)
//
static uint8_t _IOSoundRead(uint16_t port) {
    return (port == 0x82A2) ? 0x00 : 0xFF;
}
static void _IOSoundWrite(uint16_t port,uint8_t data) {
    (void)port;(void)data;
}

//
//      The devices, in the order they are looked for : the last catches the rest.
//
static IODEVICE devices[] = {
    { 0x0000,0x7FFF,"IBM trap","8",NULL,NULL,TRPRead,TRPWrite },                // (Reached through _IOIsTrap.)
    { 0x8040,0x8041,"trap buffer (DMA 1)","8",NULL,NULL,TRPPortRead,TRPPortWrite },
    { 0x8044,0x8045,"trap 8044 (not known)","8" },
    { 0x8048,0x8049,"trap clear interrupt","8",NULL,NULL,TRPPortRead,TRPPortWrite },
    { 0x804C,0x804D,"trap 804C (not known)","8" },
    { 0x8050,0x8051,"FDC control","7",FDCRead,FDCWrite },
    { 0x8054,0x8055,"FDC DMA data","7",FDCRead,FDCWrite },
    { 0x8058,0x8059,"FDC DMA count","7",FDCRead,FDCWrite },
    { 0x805C,0x805D,"FDC clear interrupt","7",FDCRead,FDCWrite },
    { 0x8060,0x8061,"8272 status","7",FDCRead,FDCWrite },
    { 0x8062,0x8063,"8272 data","7",FDCRead,FDCWrite },
    { 0x8080,0x81FF,"module bays","10" },
    { 0x8280,0x8283,"supervisory 8042","4",SUPHostRead,SUPHostWrite },
    { 0x82A0,0x82A3,"sound 8042","9",_IOSoundRead,_IOSoundWrite },
    { 0x8300,0x8301,"GCP start","6",GCPRead,GCPWrite },
    { 0x8340,0x8341,"GCP clear interrupt","6",GCPRead,GCPWrite },
    { 0x8320,0x8321,"display data","5",NULL,NULL,VIDRead,VIDWrite },
    { 0x8322,0x8323,"display control","5",NULL,NULL,VIDRead,VIDWrite },
    { 0x0000,0xFFFF,"unknown","?" }
};
#define DEVICE_COUNT    ((int)(sizeof(devices) / sizeof(devices[0])))

// *******************************************************************************************
//
//                                  -replay : MAME's values
//
// *******************************************************************************************

static FILE *replayFile = NULL;

/**
 * @brief      Open the file of the values MAME's INs read ("port size value" lines, in hex,
 *             size 8 or 16).
 *
 * @param[in]  file  The file
 */
void MCHSetReplay(const char *file) {
    #ifdef RUNTIME
    replayFile = fopen(file,"r");
    if (replayFile == NULL) LOG("Can't open %s",file);
    #else
    (void)file;
    #endif
}

/**
 * @brief      The next value MAME read, if replaying.
 *
 * @param[in]  port  The port this reads (checked against MAME's)
 *
 * @return     The value, or -1 if not replaying (or the file has run out).
 */
static int _IOReplay(uint16_t port) {
    #ifdef RUNTIME
    if (replayFile == NULL) return -1;
    unsigned filePort,size,value;
    if (fscanf(replayFile,"%x %u %x",&filePort,&size,&value) != 3) {
        fclose(replayFile);replayFile = NULL;
        LOG("Replay : no more values");
        return -1;
    }
    if (filePort != port) LOG("Replay : MAME read port %04X, this reads %04X",filePort,port);
    return (int)value;
    #else
    (void)port;
    return -1;
    #endif
}

// *******************************************************************************************
//
//                                      The stubs
//
// *******************************************************************************************

/**
 * @brief      The device a port belongs to.
 */
static IODEVICE *_IOFind(uint16_t port) {
    for (int i = 0;i < DEVICE_COUNT;i++) {
        if (port >= devices[i].first && port <= devices[i].last) return &devices[i];
    }
    return &devices[DEVICE_COUNT - 1];
}

/**
 * @brief      Log an access to a stub (the first few to each device).
 *
 * @param      d      The device
 * @param[in]  port   The port
 * @param[in]  write  A write (else a read)
 * @param[in]  word   A word (else a byte)
 * @param[in]  data   What was written, or read
 */
static void _IOStubLog(IODEVICE *d,uint16_t port,bool write,bool word,uint16_t data) {
    if (d->logged < IO_LOG_LIMIT) {
        d->logged++;
        LOG("I/O %s %04X %s %0*X  (%s, stage %s) at %04X:%04X%s",write ? "write" : "read ",port,
            write ? "<-" : "->",word ? 4 : 2,data,d->name,d->stage,cpu86.seg[CPU86_CS],cpu86.ip,
            d->logged == IO_LOG_LIMIT ? " : no more logged" : "");
    }
}

/**
 * @brief      Log the devices reached since the last call, and how often, and start
 *             counting again.
 */
void MCHLogIOSummary(void) {
    char text[512];
    int n = 0;
    text[0] = '\0';
    for (int i = 0;i < DEVICE_COUNT;i++) {
        IODEVICE *d = &devices[i];
        if (d->reads + d->writes == 0) continue;
        n += snprintf(text + n,sizeof(text) - n,"%s%s %ur %uw",n ? ", " : "",d->name,(unsigned)d->reads,(unsigned)d->writes);
        if (n >= (int)sizeof(text)) break;
        d->reads = d->writes = 0;
    }
    LOG("I/O : %s",n ? text : "none");
}

/**
 * @brief      Reset the counts (and the logging) : a reset starts again.
 */
void IOReset(void) {
    for (int i = 0;i < DEVICE_COUNT;i++) devices[i].logged = devices[i].reads = devices[i].writes = 0;
}

// *******************************************************************************************
//
//                                      Ports
//
// *******************************************************************************************

/**
 * @brief      A read of the PCB while replaying : MAME's value is taken from the file, to
 *             keep it in step, but ours is used ; the first few that differ are logged (a
 *             check of the 80186's peripherals against MAME's).
 *
 * @param[in]  port  The port
 * @param[in]  ours  Our value
 */
static void _IOReplayPCB(uint16_t port,uint16_t ours) {
    static int differences = 0;
    int mame = _IOReplay(port);
    if (mame >= 0 && (uint16_t)mame != ours && differences < IO_LOG_LIMIT) {
        differences++;
        LOG("Replay : PCB %04X reads %04X here, %04X in MAME, at %04X:%04X",port,ours,(uint16_t)mame,cpu86.seg[CPU86_CS],cpu86.ip);
    }
}

/**
 * @brief      Read a byte from a device (a stub reads FF), counted ; with -replay, MAME's
 *             value instead (the device is still read, for what reading does to it).
 *
 * @param      d     The device
 * @param[in]  port  The port
 */
static uint8_t _IODeviceRead(IODEVICE *d,uint16_t port) {
    d->reads++;
    if (d->read16 != NULL) {                                                        // Half a word.
        uint16_t w = d->read16(port & ~1);
        return (port & 1) ? (uint8_t)(w >> 8) : (uint8_t)w;
    }
    return (d->read != NULL) ? d->read(port) : 0xFF;
}

/**
 * @brief      Is a device written (not a stub) ?
 */
static inline bool _IOIsDevice(IODEVICE *d) {
    return d->read != NULL || d->read16 != NULL;
}

/**
 * @brief      Write a byte to a device (a stub loses it), counted.
 */
static void _IODeviceWrite(IODEVICE *d,uint16_t port,uint8_t data) {
    d->writes++;
    if (d->write16 != NULL) {                                                       // Half a word : the other half as it
        uint16_t *last = &d->lastWord[((port - d->first) >> 1) & 1];                // was last written.
        *last = (port & 1) ? (uint16_t)((*last & 0x00FF) | (data << 8)) : (uint16_t)((*last & 0xFF00) | data);
        d->write16(port & ~1,*last);
        return;
    }
    if (d->write != NULL) d->write(port,data);
}

/**
 * @brief      The IBM trap : a byte or word access to 0000-7FFF, counted.
 *
 * @param[in]  port  The port
 */
static inline bool _IOIsTrap(uint16_t port) {
    return port < 0x8000;
}
static inline void _IOTrapCount(bool write) {
    if (write) devices[0].writes++; else devices[0].reads++;
}

/**
 * @brief      IN a byte.
 */
uint8_t IORead8(uint16_t port) {
    if (P186IsControlBlockPort(port)) {                                             // The PCB : half a register.
        uint16_t w = P186Read(port & 0xFE,MCHCyclesNow());
        uint8_t b = (port & 1) ? (uint8_t)(w >> 8) : (uint8_t)w;
        if (replayFile != NULL) _IOReplayPCB(port,b);
        return b;
    }
    if (_IOIsTrap(port)) {                                                          // The trap : a byte, its half of
        _IOTrapCount(false);                                                        // the bus.
        uint16_t w = TRPRead(port);
        _IOReplay(port);                                                            // (MAME's value taken, to keep in step.)
        return (port & 1) ? (uint8_t)(w >> 8) : (uint8_t)w;
    }
    IODEVICE *d = _IOFind(port);
    uint8_t data = _IODeviceRead(d,port);
    int replay = _IOReplay(port);
    if (replay >= 0) data = (uint8_t)replay;
    if (!_IOIsDevice(d)) _IOStubLog(d,port,false,false,data);
    return data;
}

/**
 * @brief      OUT a byte. To the PCB, a byte at an even address writes the register with
 *             0 above it (the 80186's registers are written whole) ; at an odd one, the high
 *             byte, with 0 below.
 */
void IOWrite8(uint16_t port,uint8_t data) {
    if (P186IsControlBlockPort(port)) {
        P186Write(port & 0xFE,(port & 1) ? (uint16_t)(data << 8) : data,MCHCyclesNow());
        return;
    }
    if (_IOIsTrap(port)) {                                                          // The trap : the byte on both halves.
        _IOTrapCount(true);
        TRPWrite(port,(uint16_t)(data | (data << 8)));
        return;
    }
    IODEVICE *d = _IOFind(port);
    _IODeviceWrite(d,port,data);
    if (!_IOIsDevice(d)) _IOStubLog(d,port,true,false,data);
}

/**
 * @brief      IN a word : the port (low byte) and the next (high).
 */
uint16_t IORead16(uint16_t port) {
    if (P186IsControlBlockPort(port)) {
        uint16_t w = P186Read(port & 0xFE,MCHCyclesNow());
        if (replayFile != NULL) _IOReplayPCB(port,w);
        return w;
    }
    if (_IOIsTrap(port)) {                                                          // The trap : one access to an even
        if ((port & 1) == 0) {                                                      // port, two (bytes) to an odd one.
            _IOTrapCount(false);
            _IOReplay(port);
            return TRPRead(port);
        }
        return (uint16_t)(IORead8(port) | (IORead8(port + 1) << 8));
    }
    IODEVICE *d = _IOFind(port);
    uint16_t data;
    if (d->read16 != NULL && (port & 1) == 0) {                                     // A 16 bit device : the word.
        d->reads++;
        data = d->read16(port);
    } else {
        data = _IODeviceRead(d,port) | (_IODeviceRead(_IOFind(port + 1),port + 1) << 8);
        d->reads--;                                                                 // (Counted once.)
    }
    int replay = _IOReplay(port);
    if (replay >= 0) data = (uint16_t)replay;
    if (!_IOIsDevice(d)) _IOStubLog(d,port,false,true,data);
    return data;
}

/**
 * @brief      OUT a word : the low byte to the port, the high to the next.
 */
void IOWrite16(uint16_t port,uint16_t data) {
    if (P186IsControlBlockPort(port)) {
        P186Write(port & 0xFE,data,MCHCyclesNow());
        return;
    }
    if (_IOIsTrap(port)) {                                                          // The trap, as IORead16.
        if ((port & 1) == 0) {
            _IOTrapCount(true);
            TRPWrite(port,data);
            return;
        }
        IOWrite8(port,(uint8_t)data);IOWrite8(port + 1,(uint8_t)(data >> 8));
        return;
    }
    IODEVICE *d = _IOFind(port);
    if (d->write16 != NULL && (port & 1) == 0) {                                    // A 16 bit device : the word.
        d->writes++;
        d->lastWord[((port - d->first) >> 1) & 1] = data;
        d->write16(port,data);
        return;
    }
    _IODeviceWrite(d,port,(uint8_t)data);
    _IODeviceWrite(_IOFind(port + 1),port + 1,(uint8_t)(data >> 8));
    d->writes--;
    if (!_IOIsDevice(d)) _IOStubLog(d,port,true,true,data);
}
