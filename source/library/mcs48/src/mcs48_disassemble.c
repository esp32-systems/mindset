// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      mcs48_disassemble.c
//      Purpose :   Intel MCS-48 microcontroller emulation : the disassembler.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Each opcode has a line in _mcsOpcodes : the mnemonic and its operands, Intel's way.
//      In it, # is the byte that follows (written #xxh), @ the following byte as an address
//      in this page (conditional jumps), and & an 11 bit address (JMP, CALL : bits 10-8
//      from the opcode). A line of two, split by |, is the 8048's then the UPI-41's (the
//      opcodes the two use differently). ??? is an undefined opcode.
//
// *******************************************************************************************
// *******************************************************************************************

#include "mcs48.h"

static const char *_mcsOpcodes[256] = {
    "NOP",           "???",           "OUTL BUS,A|OUT DBB,A","ADD A,#",   "JMP &",         "EN I",          "???",           "DEC A",         // 00
    "INS A,BUS|???", "IN A,P1",       "IN A,P2",       "???",           "MOVD A,P4",     "MOVD A,P5",     "MOVD A,P6",     "MOVD A,P7",     // 08
    "INC @R0",       "INC @R1",       "JB0 @",         "ADDC A,#",      "CALL &",        "DIS I",         "JTF @",         "INC A",         // 10
    "INC R0",        "INC R1",        "INC R2",        "INC R3",        "INC R4",        "INC R5",        "INC R6",        "INC R7",        // 18
    "XCH A,@R0",     "XCH A,@R1",     "???|IN A,DBB",  "MOV A,#",       "JMP &",         "EN TCNTI",      "JNT0 @",        "CLR A",         // 20
    "XCH A,R0",      "XCH A,R1",      "XCH A,R2",      "XCH A,R3",      "XCH A,R4",      "XCH A,R5",      "XCH A,R6",      "XCH A,R7",      // 28
    "XCHD A,@R0",    "XCHD A,@R1",    "JB1 @",         "???",           "CALL &",        "DIS TCNTI",     "JT0 @",         "CPL A",         // 30
    "???",           "OUTL P1,A",     "OUTL P2,A",     "???",           "MOVD P4,A",     "MOVD P5,A",     "MOVD P6,A",     "MOVD P7,A",     // 38
    "ORL A,@R0",     "ORL A,@R1",     "MOV A,T",       "ORL A,#",       "JMP &",         "STRT CNT",      "JNT1 @",        "SWAP A",        // 40
    "ORL A,R0",      "ORL A,R1",      "ORL A,R2",      "ORL A,R3",      "ORL A,R4",      "ORL A,R5",      "ORL A,R6",      "ORL A,R7",      // 48
    "ANL A,@R0",     "ANL A,@R1",     "JB2 @",         "ANL A,#",       "CALL &",        "STRT T",        "JT1 @",         "DA A",          // 50
    "ANL A,R0",      "ANL A,R1",      "ANL A,R2",      "ANL A,R3",      "ANL A,R4",      "ANL A,R5",      "ANL A,R6",      "ANL A,R7",      // 58
    "ADD A,@R0",     "ADD A,@R1",     "MOV T,A",       "???",           "JMP &",         "STOP TCNT",     "???",           "RRC A",         // 60
    "ADD A,R0",      "ADD A,R1",      "ADD A,R2",      "ADD A,R3",      "ADD A,R4",      "ADD A,R5",      "ADD A,R6",      "ADD A,R7",      // 68
    "ADDC A,@R0",    "ADDC A,@R1",    "JB3 @",         "???",           "CALL &",        "ENT0 CLK|???",  "JF1 @",         "RR A",          // 70
    "ADDC A,R0",     "ADDC A,R1",     "ADDC A,R2",     "ADDC A,R3",     "ADDC A,R4",     "ADDC A,R5",     "ADDC A,R6",     "ADDC A,R7",     // 78
    "MOVX A,@R0|???","MOVX A,@R1|???","???",           "RET",           "JMP &",         "CLR F0",        "JNI @|JOBF @",  "???",           // 80
    "ORL BUS,#|???", "ORL P1,#",      "ORL P2,#",      "???",           "ORLD P4,A",     "ORLD P5,A",     "ORLD P6,A",     "ORLD P7,A",     // 88
    "MOVX @R0,A|MOV STS,A","MOVX @R1,A|???","JB4 @",   "RETR",          "CALL &",        "CPL F0",        "JNZ @",         "CLR C",         // 90
    "ANL BUS,#|???", "ANL P1,#",      "ANL P2,#",      "???",           "ANLD P4,A",     "ANLD P5,A",     "ANLD P6,A",     "ANLD P7,A",     // 98
    "MOV @R0,A",     "MOV @R1,A",     "???",           "MOVP A,@A",     "JMP &",         "CLR F1",        "???",           "CPL C",         // A0
    "MOV R0,A",      "MOV R1,A",      "MOV R2,A",      "MOV R3,A",      "MOV R4,A",      "MOV R5,A",      "MOV R6,A",      "MOV R7,A",      // A8
    "MOV @R0,#",     "MOV @R1,#",     "JB5 @",         "JMPP @A",       "CALL &",        "CPL F1",        "JF0 @",         "???",           // B0
    "MOV R0,#",      "MOV R1,#",      "MOV R2,#",      "MOV R3,#",      "MOV R4,#",      "MOV R5,#",      "MOV R6,#",      "MOV R7,#",      // B8
    "???",           "???",           "???",           "???",           "JMP &",         "SEL RB0",       "JZ @",          "MOV A,PSW",     // C0
    "DEC R0",        "DEC R1",        "DEC R2",        "DEC R3",        "DEC R4",        "DEC R5",        "DEC R6",        "DEC R7",        // C8
    "XRL A,@R0",     "XRL A,@R1",     "JB6 @",         "XRL A,#",       "CALL &",        "SEL RB1",       "???|JNIBF @",   "MOV PSW,A",     // D0
    "XRL A,R0",      "XRL A,R1",      "XRL A,R2",      "XRL A,R3",      "XRL A,R4",      "XRL A,R5",      "XRL A,R6",      "XRL A,R7",      // D8
    "???",           "???",           "???",           "MOVP3 A,@A",    "JMP &",         "SEL MB0|EN DMA","JNC @",         "RL A",          // E0
    "DJNZ R0,@",     "DJNZ R1,@",     "DJNZ R2,@",     "DJNZ R3,@",     "DJNZ R4,@",     "DJNZ R5,@",     "DJNZ R6,@",     "DJNZ R7,@",     // E8
    "MOV A,@R0",     "MOV A,@R1",     "JB7 @",         "???",           "CALL &",        "SEL MB1|EN FLAGS","JC @",        "RLC A",         // F0
    "MOV A,R0",      "MOV A,R1",      "MOV A,R2",      "MOV A,R3",      "MOV A,R4",      "MOV A,R5",      "MOV A,R6",      "MOV A,R7"       // F8
};

/**
 * @brief      Disassemble one instruction.
 *
 * @param[in]  rom      The program
 * @param[in]  romSize  Its size (a power of 2)
 * @param[in]  address  Where the instruction is
 * @param[in]  kind     MCS48_8048 or MCS48_UPI41 (which way the opcodes they differ on go)
 * @param      buffer   The text (at least 32 bytes)
 *
 * @return     The instruction's length : 1, or 2 if it has a byte after it.
 */
int MCS48Disassemble(const uint8_t *rom,uint16_t romSize,uint16_t address,int kind,char *buffer) {
    uint8_t op = rom[address & (romSize - 1)];
    uint8_t operand = rom[(address + 1) & (romSize - 1)];
    char text[32];
    strcpy(text,_mcsOpcodes[op]);
    char *bar = strchr(text,'|');                                                   // Two kinds : choose one.
    if (bar != NULL) {
        if (kind == MCS48_UPI41) memmove(text,bar + 1,strlen(bar + 1) + 1); else *bar = '\0';
    }
    int length = 1;
    char *out = buffer;
    for (char *p = text;*p != '\0';p++) {
        if (*p == '#') {                                                            // An immediate byte
            out += sprintf(out,"#%02Xh",operand);
            length = 2;
        } else if (*p == '@' && (p[1] == '\0')) {                                   // A jump in this page (the page
            uint16_t page = (address + 1) & 0xF00;                                  // of the operand byte)
            out += sprintf(out,"%03Xh",page | operand);
            length = 2;
        } else if (*p == '&') {                                                     // JMP / CALL : 11 bits
            out += sprintf(out,"%03Xh",((op & 0xE0) << 3) | operand);
            length = 2;
        } else {
            *out++ = *p;
        }
    }
    *out = '\0';
    return length;
}
