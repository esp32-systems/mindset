// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      cpu80186_disassemble.c
//      Purpose :   Intel 80186 CPU emulation : the disassembler, for the debugger and traces.
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Each opcode has a line in _cpuOpcodes : the mnemonic, then its operands, separated by
//      commas. An operand is either written as it is (AL, AX, DX, CL, ES, 1, 3) or is a code
//      of a capital and a small letter, as Intel's opcode tables write them :
//
//          Eb Ev   the ModR/M's rm : a byte / word register, or memory
//          Gb Gv   the ModR/M's reg : a byte / word register
//          Sw      the ModR/M's reg : a segment register
//          M       the ModR/M's rm : memory only (LEA, LES, LDS)
//          Zb Zv   the opcode's low three bits : a byte / word register
//          Ib Iv   an immediate byte / word
//          Is      an immediate byte, sign extended to a word
//          Jb Jv   a jump's byte / word displacement : shown as the address jumped to
//          Ap      a far address, segment:offset
//          Ob Ov   a byte / word at a fixed address in the data segment
//
//      A mnemonic starting # is a group, whose instruction is the ModR/M's reg field : #1
//      the arithmetic (80-83), #2 the shifts (C0, C1, D0-D3), #3 TEST NOT NEG MUL IMUL DIV
//      IDIV (F6, F7), #4 INC / DEC bytes (FE), #5 INC DEC CALL JMP PUSH words (FF).
//      A mnemonic of ! is a prefix ; ??? an undefined opcode.
//
//      Numbers are hexadecimal, ending in h.
//
// *******************************************************************************************
// *******************************************************************************************

#include "cpu80186.h"

static const char *_cpuOpcodes[256] = {
    "ADD Eb,Gb",    "ADD Ev,Gv",    "ADD Gb,Eb",    "ADD Gv,Ev",    "ADD AL,Ib",    "ADD AX,Iv",    "PUSH ES",      "POP ES",       // 00
    "OR Eb,Gb",     "OR Ev,Gv",     "OR Gb,Eb",     "OR Gv,Ev",     "OR AL,Ib",     "OR AX,Iv",     "PUSH CS",      "???",          // 08
    "ADC Eb,Gb",    "ADC Ev,Gv",    "ADC Gb,Eb",    "ADC Gv,Ev",    "ADC AL,Ib",    "ADC AX,Iv",    "PUSH SS",      "POP SS",       // 10
    "SBB Eb,Gb",    "SBB Ev,Gv",    "SBB Gb,Eb",    "SBB Gv,Ev",    "SBB AL,Ib",    "SBB AX,Iv",    "PUSH DS",      "POP DS",       // 18
    "AND Eb,Gb",    "AND Ev,Gv",    "AND Gb,Eb",    "AND Gv,Ev",    "AND AL,Ib",    "AND AX,Iv",    "!",            "DAA",          // 20
    "SUB Eb,Gb",    "SUB Ev,Gv",    "SUB Gb,Eb",    "SUB Gv,Ev",    "SUB AL,Ib",    "SUB AX,Iv",    "!",            "DAS",          // 28
    "XOR Eb,Gb",    "XOR Ev,Gv",    "XOR Gb,Eb",    "XOR Gv,Ev",    "XOR AL,Ib",    "XOR AX,Iv",    "!",            "AAA",          // 30
    "CMP Eb,Gb",    "CMP Ev,Gv",    "CMP Gb,Eb",    "CMP Gv,Ev",    "CMP AL,Ib",    "CMP AX,Iv",    "!",            "AAS",          // 38
    "INC Zv",       "INC Zv",       "INC Zv",       "INC Zv",       "INC Zv",       "INC Zv",       "INC Zv",       "INC Zv",       // 40
    "DEC Zv",       "DEC Zv",       "DEC Zv",       "DEC Zv",       "DEC Zv",       "DEC Zv",       "DEC Zv",       "DEC Zv",       // 48
    "PUSH Zv",      "PUSH Zv",      "PUSH Zv",      "PUSH Zv",      "PUSH Zv",      "PUSH Zv",      "PUSH Zv",      "PUSH Zv",      // 50
    "POP Zv",       "POP Zv",       "POP Zv",       "POP Zv",       "POP Zv",       "POP Zv",       "POP Zv",       "POP Zv",       // 58
    "PUSHA",        "POPA",         "BOUND Gv,M",   "???",          "???",          "???",          "???",          "???",          // 60
    "PUSH Iv",      "IMUL Gv,Ev,Iv","PUSH Is",      "IMUL Gv,Ev,Is","INSB",         "INSW",         "OUTSB",        "OUTSW",        // 68
    "JO Jb",        "JNO Jb",       "JB Jb",        "JNB Jb",       "JZ Jb",        "JNZ Jb",       "JBE Jb",       "JA Jb",        // 70
    "JS Jb",        "JNS Jb",       "JP Jb",        "JNP Jb",       "JL Jb",        "JGE Jb",       "JLE Jb",       "JG Jb",        // 78
    "#1 Eb,Ib",     "#1 Ev,Iv",     "#1 Eb,Ib",     "#1 Ev,Is",     "TEST Eb,Gb",   "TEST Ev,Gv",   "XCHG Eb,Gb",   "XCHG Ev,Gv",   // 80
    "MOV Eb,Gb",    "MOV Ev,Gv",    "MOV Gb,Eb",    "MOV Gv,Ev",    "MOV Ev,Sw",    "LEA Gv,M",     "MOV Sw,Ev",    "POP Ev",       // 88
    "NOP",          "XCHG AX,Zv",   "XCHG AX,Zv",   "XCHG AX,Zv",   "XCHG AX,Zv",   "XCHG AX,Zv",   "XCHG AX,Zv",   "XCHG AX,Zv",   // 90
    "CBW",          "CWD",          "CALL Ap",      "WAIT",         "PUSHF",        "POPF",         "SAHF",         "LAHF",         // 98
    "MOV AL,Ob",    "MOV AX,Ov",    "MOV Ob,AL",    "MOV Ov,AX",    "MOVSB",        "MOVSW",        "CMPSB",        "CMPSW",        // A0
    "TEST AL,Ib",   "TEST AX,Iv",   "STOSB",        "STOSW",        "LODSB",        "LODSW",        "SCASB",        "SCASW",        // A8
    "MOV Zb,Ib",    "MOV Zb,Ib",    "MOV Zb,Ib",    "MOV Zb,Ib",    "MOV Zb,Ib",    "MOV Zb,Ib",    "MOV Zb,Ib",    "MOV Zb,Ib",    // B0
    "MOV Zv,Iv",    "MOV Zv,Iv",    "MOV Zv,Iv",    "MOV Zv,Iv",    "MOV Zv,Iv",    "MOV Zv,Iv",    "MOV Zv,Iv",    "MOV Zv,Iv",    // B8
    "#2 Eb,Ib",     "#2 Ev,Ib",     "RET Iv",       "RET",          "LES Gv,M",     "LDS Gv,M",     "MOV Eb,Ib",    "MOV Ev,Iv",    // C0
    "ENTER Iv,Ib",  "LEAVE",        "RETF Iv",      "RETF",         "INT 3",        "INT Ib",       "INTO",         "IRET",         // C8
    "#2 Eb,1",      "#2 Ev,1",      "#2 Eb,CL",     "#2 Ev,CL",     "AAM Ib",       "AAD Ib",       "SALC",         "XLAT",         // D0
    "ESC Ev",       "ESC Ev",       "ESC Ev",       "ESC Ev",       "ESC Ev",       "ESC Ev",       "ESC Ev",       "ESC Ev",       // D8
    "LOOPNZ Jb",    "LOOPZ Jb",     "LOOP Jb",      "JCXZ Jb",      "IN AL,Ib",     "IN AX,Ib",     "OUT Ib,AL",    "OUT Ib,AX",    // E0
    "CALL Jv",      "JMP Jv",       "JMP Ap",       "JMP Jb",       "IN AL,DX",     "IN AX,DX",     "OUT DX,AL",    "OUT DX,AX",    // E8
    "!",            "???",          "!",            "!",            "HLT",          "CMC",          "#3 Eb",        "#3 Ev",        // F0
    "CLC",          "STC",          "CLI",          "STI",          "CLD",          "STD",          "#4 Eb",        "#5 Ev"         // F8
};

static const char *_cpuReg8[8] = { "AL","CL","DL","BL","AH","CH","DH","BH" };      // Register names, by number.
static const char *_cpuReg16[8] = { "AX","CX","DX","BX","SP","BP","SI","DI" };
static const char *_cpuSeg[4] = { "ES","CS","SS","DS" };
static const char *_cpuBase[8] = { "BX+SI","BX+DI","BP+SI","BP+DI","SI","DI","BP","BX" };   // rm's addresses

static const char *_cpuGroup1[8] = { "ADD","OR","ADC","SBB","AND","SUB","XOR","CMP" };
static const char *_cpuGroup2[8] = { "ROL","ROR","RCL","RCR","SHL","SHR","SHL","SAR" };
static const char *_cpuGroup3[8] = { "TEST","TEST","NOT","NEG","MUL","IMUL","DIV","IDIV" };
static const char *_cpuGroup4[8] = { "INC","DEC","???","???","???","???","???","???" };
static const char *_cpuGroup5[8] = { "INC","DEC","CALL","CALL FAR","JMP","JMP FAR","PUSH","???" };

//
//      The instruction being disassembled.
//
static uint8_t (*_disRead)(uint32_t);                                               // Reads memory.
static uint16_t _disSeg,_disStart,_disOff;                                          // Where it is, and the next byte.
static int _disSegOverride;                                                         // A segment prefix, -1 if none.
static bool _disHaveModRM;                                                          // The ModR/M byte has been read,
static uint8_t _disMod,_disReg,_disRM;                                              // and its fields,
static char _disMemory[32];                                                         // and rm as memory, "[BX+SI+12h]".

/**
 * @brief      Read the next byte of the instruction.
 */
static uint8_t _DisByte(void) {
    return _disRead(CPU86Physical(_disSeg,_disOff++));
}

/**
 * @brief      Read the next word of the instruction (low byte first).
 */
static uint16_t _DisWord(void) {
    uint16_t low = _DisByte();
    return low | (_DisByte() << 8);
}

/**
 * @brief      Read the ModR/M byte and its displacement, the first time an operand needs
 *             it, and make the memory operand's text (with any segment prefix).
 */
static void _DisModRM(void) {
    if (_disHaveModRM) return;                                                      // Only once.
    _disHaveModRM = true;
    uint8_t m = _DisByte();
    _disMod = m >> 6;_disReg = (m >> 3) & 7;_disRM = m & 7;
    char prefix[4] = "";
    if (_disSegOverride >= 0) sprintf(prefix,"%s:",_cpuSeg[_disSegOverride]);      // e.g. ES:[BX]
    if (_disMod == 3) return;                                                       // A register : no text.
    if (_disMod == 0 && _disRM == 6) {                                              // [address]
        sprintf(_disMemory,"%s[%04Xh]",prefix,_DisWord());
    } else if (_disMod == 0) {                                                      // [regs]
        sprintf(_disMemory,"%s[%s]",prefix,_cpuBase[_disRM]);
    } else if (_disMod == 1) {                                                      // [regs+byte], signed
        int8_t d = (int8_t)_DisByte();
        sprintf(_disMemory,"%s[%s%c%02Xh]",prefix,_cpuBase[_disRM],d < 0 ? '-' : '+',d < 0 ? -d : d);
    } else {                                                                        // [regs+word]
        sprintf(_disMemory,"%s[%s+%04Xh]",prefix,_cpuBase[_disRM],_DisWord());
    }
}

/**
 * @brief      Write one operand's text.
 *
 * @param      out     Where it goes
 * @param[in]  code    The operand as the table has it
 * @param[in]  opcode  The opcode (for Zb, Zv)
 * @param[in]  sized   true if the instruction has no register operand to give a memory
 *                     operand its size : it is then written "BYTE [..]" or "WORD [..]".
 */
static void _DisOperand(char *out,const char *code,uint8_t opcode,bool sized) {
    char c = code[0],size = code[1];
    if (size < 'a' || size > 'z') {                                                 // Written as it is (AL, DX, 1, ...).
        if (strcmp(code,"M") == 0) {                                                // M : memory only.
            _DisModRM();
            strcpy(out,_disMod == 3 ? "???" : _disMemory);
        } else {
            strcpy(out,code);
        }
        return;
    }
    switch (c) {
        case 'E':                                                                   // Register or memory
            _DisModRM();
            if (_disMod == 3) {
                strcpy(out,(size == 'b') ? _cpuReg8[_disRM] : _cpuReg16[_disRM]);
            } else {
                sprintf(out,"%s%s",sized ? ((size == 'b') ? "BYTE " : "WORD ") : "",_disMemory);
            }
            break;
        case 'G':                                                                   // Register, from reg
            _DisModRM();
            strcpy(out,(size == 'b') ? _cpuReg8[_disReg] : _cpuReg16[_disReg]);
            break;
        case 'S':                                                                   // Segment register, from reg
            _DisModRM();
            strcpy(out,_cpuSeg[_disReg & 3]);
            break;
        case 'Z':                                                                   // Register, from the opcode
            strcpy(out,(size == 'b') ? _cpuReg8[opcode & 7] : _cpuReg16[opcode & 7]);
            break;
        case 'I':                                                                   // Immediates
            if (size == 'b') {
                sprintf(out,"%02Xh",_DisByte());
            } else if (size == 's') {
                int8_t d = (int8_t)_DisByte();
                sprintf(out,"%s%02Xh",d < 0 ? "-" : "",d < 0 ? -d : d);
            } else {
                sprintf(out,"%04Xh",_DisWord());
            }
            break;
        case 'J': {                                                                 // Jumps : the address they go to.
            uint16_t d = (size == 'b') ? (uint16_t)(int16_t)(int8_t)_DisByte() : _DisWord();
            sprintf(out,"%04Xh",(uint16_t)(_disOff + d));
            break;
        }
        case 'A': {                                                                 // Far address : offset, then segment.
            uint16_t off = _DisWord();
            uint16_t seg = _DisWord();
            sprintf(out,"%04X:%04Xh",seg,off);
            break;
        }
        case 'O': {                                                                 // [address] in the data segment
            uint16_t a = _DisWord();
            if (_disSegOverride >= 0) {                                             // With a prefix : "ES:[1234h]".
                sprintf(out,"%s:[%04Xh]",_cpuSeg[_disSegOverride],a);
            } else {                                                                // Else just "[1234h]".
                sprintf(out,"[%04Xh]",a);
            }
            break;
        }
        default:
            strcpy(out,"?");
            break;
    }
}

/**
 * @brief      Disassemble one instruction.
 *
 * @param[in]  segment  Where it is : the segment,
 * @param[in]  offset   and the offset.
 * @param[in]  read     Reads a byte at a 20 bit address (with no side effects, for I/O).
 * @param      buffer   The text, Intel syntax (at least 64 bytes).
 *
 * @return     The instruction's length in bytes, prefixes included.
 */
int CPU86Disassemble(uint16_t segment,uint16_t offset,uint8_t (*read)(uint32_t),char *buffer) {
    _disRead = read;
    _disSeg = segment;_disStart = _disOff = offset;
    _disSegOverride = -1;
    _disHaveModRM = false;
    char rep[8] = "";
    //
    //      Prefixes : a segment goes on the memory operand, LOCK and REP before the
    //      mnemonic.
    //
    uint8_t opcode = _DisByte();
    while (_cpuOpcodes[opcode][0] == '!' && _disOff - _disStart < 8) {              // (Stop at 8, for a run of them.)
        if (opcode == 0xF0) strcpy(rep,"LOCK ");
        else if (opcode == 0xF2) strcpy(rep,"REPNZ ");
        else if (opcode == 0xF3) strcpy(rep,"REP ");
        else _disSegOverride = (opcode >> 3) & 3;
        opcode = _DisByte();
    }
    //
    //      The mnemonic, and the operands' codes.
    //
    char line[32];
    strcpy(line,_cpuOpcodes[opcode]);
    char *operands = strchr(line,' ');                                              // Operands after the first space.
    if (operands != NULL) *operands++ = '\0';
    const char *mnemonic = line;
    if (mnemonic[0] == '#') {                                                       // A group : reg gives the mnemonic.
        _DisModRM();
        switch (mnemonic[1]) {
            case '1': mnemonic = _cpuGroup1[_disReg];break;
            case '2': mnemonic = _cpuGroup2[_disReg];break;
            case '3': mnemonic = _cpuGroup3[_disReg];break;
            case '4': mnemonic = _cpuGroup4[_disReg];break;
            default:  mnemonic = _cpuGroup5[_disReg];break;
        }
    }
    char codes[4][8];                                                               // Split the operands at the commas.
    int count = 0;
    if (operands != NULL) {
        char *p = strtok(operands,",");
        while (p != NULL && count < 3) {
            strcpy(codes[count++],p);
            p = strtok(NULL,",");
        }
    }
    if (line[0] == '#' && line[1] == '3' && _disReg < 2) {                          // TEST in group 3 has an immediate.
        strcpy(codes[count++],(opcode == 0xF6) ? "Ib" : "Iv");
    }
    //
    //      A memory operand needs its size written if nothing else gives it : no
    //      register operand (G, Z, S, AL, AX).
    //
    bool sized = true;
    for (int i = 0;i < count;i++) {
        if (codes[i][0] == 'G' || codes[i][0] == 'Z' || codes[i][0] == 'S' ||
                strcmp(codes[i],"AL") == 0 || strcmp(codes[i],"AX") == 0) sized = false;
    }
    //
    //      Put it together.
    //
    sprintf(buffer,"%s%s",rep,mnemonic);
    for (int i = 0;i < count;i++) {
        char text[40];
        _DisOperand(text,codes[i],opcode,sized);
        strcat(buffer,(i == 0) ? " " : ",");
        strcat(buffer,text);
    }
    return (uint16_t)(_disOff - _disStart);
}
