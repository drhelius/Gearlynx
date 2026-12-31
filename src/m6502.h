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

#ifndef M6502_H
#define M6502_H

#include <vector>
#include <stack>
#include <iostream>
#include <fstream>
#include "common.h"
#include "m6502_registers.h"

#define FLAG_CARRY      0x01
#define FLAG_ZERO       0x02
#define FLAG_INTERRUPT  0x04
#define FLAG_DECIMAL    0x08
#define FLAG_BREAK      0x10
#define FLAG_UNUSED     0x20
#define FLAG_OVERFLOW   0x40
#define FLAG_NEGATIVE   0x80

#define ZERO_PAGE_ADDR  0x0000
#define STACK_ADDR      0x0100

class Memory;
class StateSerializer;
class Bus;
class Random;
class TraceLogger;
class Profiler;

static const u32 k_m6502_irq_sample_ticks = 6;

class M6502
{
public:
    struct M6502_State
    {
        SixteenBitRegister PC;
        EightBitRegister A;
        EightBitRegister X;
        EightBitRegister Y;
        EightBitRegister S;
        EightBitRegister P;
        u32 cycles;
        bool irq_asserted;
        bool irq_pending;
        s32 debug_next_irq;
        s32 debug_irq_mask;
        bool halted;
        bool onebyte_un_nop;
        u8 page_mode_discounts;
        u32 last_ticks;
        u64 total_ticks;
    };

    struct GLYNX_Breakpoint
    {
        bool enabled;
        u16 address1;
        u16 address2;
        bool read;
        bool write;
        bool execute;
        bool range;
    };

    struct GLYNX_CallStackEntry
    {
        u16 src;
        u16 dest;
        u16 back;
    };

public:
    M6502(Bus* bus, Random* random);
    ~M6502();
    void Init(Memory* memory);
    void Reset(bool is_lynx2);
    u32 RunInstruction();
    void AssertIRQ(bool asserted, u8 irq_mask, u32 age);
    bool IsIRQLatched() const;
    void Halt(bool halted);
    bool IsHalted();
    u32 GetInstructionTicks();
    M6502_State* GetState();
    void DisassembleNextOPCode();
    void CheckBreakpoints();
    void DisassembleAhead(int count);
    void DisassembleAhead(u16 start_address, int count, int depth);
    bool ResolveDisassemblerAddress(u16 address, bool decode);
    void EnableBreakpoints(bool enable, u8 irqs);
    void SetDebugBRK(bool enable, u8 value, bool trigger_irq);
    void SetSkipIRQOnStep(bool skip);
    bool BreakpointHit();
    bool RunToBreakpointHit();
    bool GetBreakpointHitAddress(u16* address);
    void ResetBreakpoints();
    bool AddBreakpoint(char* text, bool read, bool write, bool execute);
    bool AddBreakpoint(u16 address);
    void AddRunToBreakpoint(u16 address);
    void ClearRunToBreakpoint();
    void RemoveBreakpoint(u16 address);
    bool IsBreakpoint(u16 address);
    std::vector<GLYNX_Breakpoint>* GetBreakpoints();
    void SetDisassemblerSyntax(GLYNX_Disassembler_Syntax syntax);
    void ClearDisassemblerCallStack();
    void ResetDebuggerExecutionState();
    std::stack<GLYNX_CallStackEntry>* GetDisassemblerCallStack();
    void CheckMemoryBreakpoints(u16 address, bool read);
    bool HasMemoryHooks(bool read) const;
    void CheckCpuAddressHooks(u16 address, bool read);
    void SetVBlankWatch(bool read, bool write, u16 address);
    u32 UpdateVBlankWatch();
    u16 GetVBlankWatchAddress() const;
    bool GetVBlankWatchAccess(bool read) const;
    void SetPageModeEnabled(bool enabled);
    void SetTraceLogger(TraceLogger* trace_logger);
    void SetProfiler(Profiler* profiler);
    void SaveState(std::ostream& stream);
    void LoadState(std::istream& stream, int version);

private:
    typedef void (M6502::*opcode_member_ptr) (void);
    typedef void (*opcodeptr) (M6502*);

    template<opcode_member_ptr Opcode>
    static void OPCodeThunk(M6502* cpu)
    {
        (cpu->*Opcode)();
    }

    opcodeptr m_opcodes[256];
    const u8* m_opcode_cycles;
    const u8* m_opcode_sizes;
    u8 m_zn_flags_lut[256];
    Memory* m_memory;
    Bus* m_bus;
    Random* m_random;
    TraceLogger* m_trace_logger;
    Profiler* m_profiler;
    M6502_State m_s;
    bool m_breakpoints_enabled;
    u8 m_breakpoints_irq_enabled;
    bool m_memory_hooks_read;
    bool m_memory_hooks_write;
    bool m_vblank_watch_read;
    bool m_vblank_watch_write;
    u16 m_vblank_watch_address;
    bool m_vblank_watch_hit;
    bool m_vblank_watch_armed;
    u32 m_vblank_watch_misses;
    bool m_cpu_breakpoint_hit;
    bool m_check_breakpoints;
    bool m_memory_breakpoint_hit;
    bool m_debug_brk_breakpoint_hit;
    bool m_breakpoint_hit_address_valid;
    u16 m_breakpoint_hit_address;
    bool m_run_to_breakpoint_hit;
    std::vector<GLYNX_Breakpoint> m_breakpoints;
    GLYNX_Breakpoint m_run_to_breakpoint;
    bool m_run_to_breakpoint_requested;
    bool m_debug_brk_enabled;
    u8 m_debug_brk_value;
    bool m_debug_brk_trigger_irq;
    bool m_skip_irq_on_step;
    std::stack<GLYNX_CallStackEntry> m_disassembler_call_stack;
    GLYNX_Disassembler_Syntax m_disassembler_syntax;
    bool m_stream_open;
    u16 m_prev_opcode_address;
    u8 m_page_mode_tick_discount;
    bool m_irq_sample_after_opcode;
    bool m_irq_latched;
    u32 m_irq_age;
    u32 m_irq_sample_ticks;
    u32 m_irq_bus_cycles;

private:
    bool IsIRQReady();
    void HandleIRQ();
    void CheckIRQs();
    void SetBreakpointHitAddress(u16 address);
    INLINE void TraceInstructionEvent();
    INLINE void TraceIRQEvent(u16 pc, u16 vector);
    void LogInstructionEvent();
    void LogIRQEvent(u16 pc, u16 vector);

    void RefreshMemoryHooks();
    void ResetVBlankWatch();
    void PushCallStack(u16 src, u16 dest, u16 back, bool irq);
    void PopCallStack(u8 stack_bytes);
    NO_INLINE void ProfilerEnter(u16 address, bool irq);

    void ClockStreamCycle(u16 address);
    u8 FetchOpcode8();
    u8 FetchOperand8();
    u16 FetchOperand16();
    u8 MemRead8(u16 address);
    void MemWrite8(u16 address, u8 value);
    u16 Address16(u8 high, u8 low);
    bool PageCrossed(u16 old_address, u16 new_address);

    void CreateZNFlagsTable();
    void SetOrClearZNFlags(u8 result);
    void SetZNFlags(u8 result);
    void SetFlag(u8 flag);
    void ClearFlag(u8 flag);
    bool IsSetFlag(u8 flag);
    bool IsNotSetFlag(u8 flag);

    void StackPush16(u16 value);
    void StackPush8(u8 value);
    u16 StackPop16();
    u8 StackPop8();

    u8 ImmediateAddressing();
    u16 ZeroPageAddressing();
    u16 ZeroPageAddressing(EightBitRegister* reg);
    u16 ZeroPageIndirectAddressing();
    u16 ZeroPageIndexedIndirectAddressing();
    u16 ZeroPageIndirectIndexedAddressing(bool page_penalty = true);
    s8 RelativeAddressing();
    u16 AbsoluteAddressing();
    u16 AbsoluteAddressing(EightBitRegister* reg, bool page_penalty = true);
    u16 AbsoluteIndirectAddressing();
    u16 AbsoluteIndexedIndirectAddressing();

    void PopulateDisassemblerRecord(GLYNX_Disassembler_Record* record, u8 opcode, u16 address, bool preview = false);
    int ReadDisassemblerBytes(u16 address, u8* bytes, bool& rom);
    void SetDisassemblerOperandText(GLYNX_Disassembler_Record* record, const char* text);
    void SetDisassemblerOperand(GLYNX_Disassembler_Record* record, u16 address, bool is_zp, const char* text);
    void FormatDisassemblerDataBytes(char* text, size_t text_size, const u8* bytes, u8 size);
    void InvalidateOverlappingRecords(u16 address, u8 opcode_size);

    void Serialize(StateSerializer& s, int version);

    void UnofficialOPCode();
    void OPCodes_ADC(u8 value);
    void OPCodes_AND(u8 value);
    void OPCodes_ASL_Accumulator();
    void OPCodes_ASL_Memory(u16 address);
    void OPcodes_Branch(bool condition, bool bit_branch = false);
    void OPCodes_BIT(u16 address);
    void OPCodes_BIT_Immediate(u8 value);
    void OPCodes_BRK();
    void OPCodes_CMP(EightBitRegister* reg, u8 value);
    void OPCodes_DEC_Mem(u16 address);
    void OPCodes_DEC_Reg(EightBitRegister* reg);
    void OPCodes_EOR(u8 value);
    void OPCodes_INC_Mem(u16 address);
    void OPCodes_INC_Reg(EightBitRegister* reg);
    void OPCodes_LD(EightBitRegister* reg, u8 value);
    void OPCodes_LSR_Accumulator();
    void OPCodes_LSR_Memory(u16 address);
    void OPCodes_ORA(u8 value);
    void OPCodes_RMB(u8 bit, u16 address);
    void OPCodes_ROL_Accumulator();
    void OPCodes_ROL_Memory(u16 address);
    void OPCodes_ROR_Accumulator();
    void OPCodes_ROR_Memory(u16 address);
    void OPCodes_SBC(u8 value);
    void OPCodes_SMB(u8 bit, u16 address);
    void OPCodes_Store(EightBitRegister* reg, u16 address);
    void OPCodes_STZ(u16 address);
    void OPCodes_Transfer(EightBitRegister* source, EightBitRegister* dest);
    void OPCodes_TRB(u16 address);
    void OPCodes_TSB(u16 address);
    void OPCodes_LynxI_NOP();

    void InitOPCodeTable(bool is_lynx2);

    void OPCode0x00(); void OPCode0x01(); void OPCode0x02(); void OPCode0x03();
    void OPCode0x04(); void OPCode0x05(); void OPCode0x06(); void OPCode0x07();
    void OPCode0x08(); void OPCode0x09(); void OPCode0x0A(); void OPCode0x0B();
    void OPCode0x0C(); void OPCode0x0D(); void OPCode0x0E(); void OPCode0x0F();
    void OPCode0x10(); void OPCode0x11(); void OPCode0x12(); void OPCode0x13();
    void OPCode0x14(); void OPCode0x15(); void OPCode0x16(); void OPCode0x17();
    void OPCode0x18(); void OPCode0x19(); void OPCode0x1A(); void OPCode0x1B();
    void OPCode0x1C(); void OPCode0x1D(); void OPCode0x1E(); void OPCode0x1F();
    void OPCode0x20(); void OPCode0x21(); void OPCode0x22(); void OPCode0x23();
    void OPCode0x24(); void OPCode0x25(); void OPCode0x26(); void OPCode0x27();
    void OPCode0x28(); void OPCode0x29(); void OPCode0x2A(); void OPCode0x2B();
    void OPCode0x2C(); void OPCode0x2D(); void OPCode0x2E(); void OPCode0x2F();
    void OPCode0x30(); void OPCode0x31(); void OPCode0x32(); void OPCode0x33();
    void OPCode0x34(); void OPCode0x35(); void OPCode0x36(); void OPCode0x37();
    void OPCode0x38(); void OPCode0x39(); void OPCode0x3A(); void OPCode0x3B();
    void OPCode0x3C(); void OPCode0x3D(); void OPCode0x3E(); void OPCode0x3F();
    void OPCode0x40(); void OPCode0x41(); void OPCode0x42(); void OPCode0x43();
    void OPCode0x44(); void OPCode0x45(); void OPCode0x46(); void OPCode0x47();
    void OPCode0x48(); void OPCode0x49(); void OPCode0x4A(); void OPCode0x4B();
    void OPCode0x4C(); void OPCode0x4D(); void OPCode0x4E(); void OPCode0x4F();
    void OPCode0x50(); void OPCode0x51(); void OPCode0x52(); void OPCode0x53();
    void OPCode0x54(); void OPCode0x55(); void OPCode0x56(); void OPCode0x57();
    void OPCode0x58(); void OPCode0x59(); void OPCode0x5A(); void OPCode0x5B();
    void OPCode0x5C(); void OPCode0x5D(); void OPCode0x5E(); void OPCode0x5F();
    void OPCode0x60(); void OPCode0x61(); void OPCode0x62(); void OPCode0x63();
    void OPCode0x64(); void OPCode0x65(); void OPCode0x66(); void OPCode0x67();
    void OPCode0x68(); void OPCode0x69(); void OPCode0x6A(); void OPCode0x6B();
    void OPCode0x6C(); void OPCode0x6D(); void OPCode0x6E(); void OPCode0x6F();
    void OPCode0x70(); void OPCode0x71(); void OPCode0x72(); void OPCode0x73();
    void OPCode0x74(); void OPCode0x75(); void OPCode0x76(); void OPCode0x77();
    void OPCode0x78(); void OPCode0x79(); void OPCode0x7A(); void OPCode0x7B();
    void OPCode0x7C(); void OPCode0x7D(); void OPCode0x7E(); void OPCode0x7F();
    void OPCode0x80(); void OPCode0x81(); void OPCode0x82(); void OPCode0x83();
    void OPCode0x84(); void OPCode0x85(); void OPCode0x86(); void OPCode0x87();
    void OPCode0x88(); void OPCode0x89(); void OPCode0x8A(); void OPCode0x8B();
    void OPCode0x8C(); void OPCode0x8D(); void OPCode0x8E(); void OPCode0x8F();
    void OPCode0x90(); void OPCode0x91(); void OPCode0x92(); void OPCode0x93();
    void OPCode0x94(); void OPCode0x95(); void OPCode0x96(); void OPCode0x97();
    void OPCode0x98(); void OPCode0x99(); void OPCode0x9A(); void OPCode0x9B();
    void OPCode0x9C(); void OPCode0x9D(); void OPCode0x9E(); void OPCode0x9F();
    void OPCode0xA0(); void OPCode0xA1(); void OPCode0xA2(); void OPCode0xA3();
    void OPCode0xA4(); void OPCode0xA5(); void OPCode0xA6(); void OPCode0xA7();
    void OPCode0xA8(); void OPCode0xA9(); void OPCode0xAA(); void OPCode0xAB();
    void OPCode0xAC(); void OPCode0xAD(); void OPCode0xAE(); void OPCode0xAF();
    void OPCode0xB0(); void OPCode0xB1(); void OPCode0xB2(); void OPCode0xB3();
    void OPCode0xB4(); void OPCode0xB5(); void OPCode0xB6(); void OPCode0xB7();
    void OPCode0xB8(); void OPCode0xB9(); void OPCode0xBA(); void OPCode0xBB();
    void OPCode0xBC(); void OPCode0xBD(); void OPCode0xBE(); void OPCode0xBF();
    void OPCode0xC0(); void OPCode0xC1(); void OPCode0xC2(); void OPCode0xC3();
    void OPCode0xC4(); void OPCode0xC5(); void OPCode0xC6(); void OPCode0xC7();
    void OPCode0xC8(); void OPCode0xC9(); void OPCode0xCA(); void OPCode0xCB();
    void OPCode0xCC(); void OPCode0xCD(); void OPCode0xCE(); void OPCode0xCF();
    void OPCode0xD0(); void OPCode0xD1(); void OPCode0xD2(); void OPCode0xD3();
    void OPCode0xD4(); void OPCode0xD5(); void OPCode0xD6(); void OPCode0xD7();
    void OPCode0xD8(); void OPCode0xD9(); void OPCode0xDA(); void OPCode0xDB();
    void OPCode0xDC(); void OPCode0xDD(); void OPCode0xDE(); void OPCode0xDF();
    void OPCode0xE0(); void OPCode0xE1(); void OPCode0xE2(); void OPCode0xE3();
    void OPCode0xE4(); void OPCode0xE5(); void OPCode0xE6(); void OPCode0xE7();
    void OPCode0xE8(); void OPCode0xE9(); void OPCode0xEA(); void OPCode0xEB();
    void OPCode0xEC(); void OPCode0xED(); void OPCode0xEE(); void OPCode0xEF();
    void OPCode0xF0(); void OPCode0xF1(); void OPCode0xF2(); void OPCode0xF3();
    void OPCode0xF4(); void OPCode0xF5(); void OPCode0xF6(); void OPCode0xF7();
    void OPCode0xF8(); void OPCode0xF9(); void OPCode0xFA(); void OPCode0xFB();
    void OPCode0xFC(); void OPCode0xFD(); void OPCode0xFE(); void OPCode0xFF();
};

#include "m6502_inline.h"
#include "m6502_opcodes_inline.h"

#endif /* M6502_H */
