/*
 * Gearlynx - Lynx Emulator
 * Copyright (C) 2025  Ignacio Sanchez

 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see http://www.gnu.org/licenses/
 *
 */

#ifndef MEMORY_H
#define MEMORY_H

#include <iostream>
#include <fstream>
#include "common.h"

class Media;
class Input;
class Audio;
class Suzy;
class Mikey;
class M6502;
class Bus;
class Random;
class StateSerializer;

class Memory
{
public:
    struct Memory_State
    {
        u8 MAPCTL;
        u8* ram;
    };

    enum DebugRegion
    {
        DebugRegionRAM,
        DebugRegionBIOS,
        DebugRegionHardware,
        DebugRegionUnavailable
    };

public:
    Memory(Media* media, Input* input, Suzy* suzy, Mikey* mikey, M6502* m6502, Bus* bus, Random* random);
    ~Memory();
    void Init();
    void Reset(bool is_lynx2);
    u8* GetRAM();
    template<bool debug = false> u8 Read(u16 address);
    template<bool debug = false> void Write(u16 address, u8 value);
    bool CanAddCheats(int count);
    void AddCheat(const GLYNX_Cheat& cheat);
    void ClearCheats();
    void ApplyCheats();
    Memory_State* GetState();
    DebugRegion GetDebugRegion(u16 address) const;
    GLYNX_Disassembler_Record* GetDisassemblerRecord(u16 address);
    GLYNX_Disassembler_Record* GetOrCreateDisassemblerRecord(u16 address);
    void ResetDisassemblerRecords();
    GLYNX_Disassembler_Record** GetAllDisassemblerRecords();
    void SaveState(std::ostream& stream);
    void LoadState(std::istream& stream, int version);

private:
    void SetMapCtl(u8 mapctl);
    void SetupDefaultMemoryMap();
    void RebuildMemoryMap();
    u8 SuzyRead(u16 address);
    void SuzyWrite(u16 address, u8 value);
    u8 SuzyReadDebug(u16 address);
    void SuzyWriteDebug(u16 address, u8 value);
    u8 MikeyRead(u16 address);
    void MikeyWrite(u16 address, u8 value);
    u8 MikeyReadDebug(u16 address);
    void MikeyWriteDebug(u16 address, u8 value);
    u8 BiosRead(u16 address);
    u8 LastPageRead(u16 address);
    void LastPageWrite(u16 address, u8 value);
    void Serialize(StateSerializer& s, int version);

private:
    Media* m_media;
    Input* m_input;
    Suzy* m_suzy;
    Mikey* m_mikey;
    M6502* m_m6502;
    Bus* m_bus;
    Random* m_random;
    Memory_State m_state;
    GLYNX_Disassembler_Record** m_disassembler;
    u8* m_read_page[4];
    u8* m_write_page[4];
    typedef u8 (Memory::*PageReadFn)(u16 addr);
    typedef void (Memory::*PageWriteFn)(u16 addr, u8 v);
    PageReadFn m_read_fn[4];
    PageWriteFn m_write_fn[4];
    PageReadFn m_read_fn_debug[4];
    PageWriteFn m_write_fn_debug[4];
    bool m_is_lynx2;
    GLYNX_Cheat m_cheats[GLYNX_MAX_CHEATS];
    int m_cheat_count;
};

#include "memory_inline.h"

#endif /* MEMORY_H */
