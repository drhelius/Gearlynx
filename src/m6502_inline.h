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

#ifndef M6502_INLINE_H
#define M6502_INLINE_H

#include <string.h>
#include "m6502.h"
#include "m6502_timing.h"
#include "m6502_names.h"
#include "memory.h"
#include "bus.h"
#include "trace_logger.h"
#include "profiler.h"

INLINE u32 M6502::RunInstruction()
{
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    m_memory_breakpoint_hit = false;
    m_cpu_breakpoint_hit = false;
    m_debug_brk_breakpoint_hit = false;
    m_breakpoint_hit_address_valid = false;
#endif

    m_s.cycles = 0;
    m_s.onebyte_un_nop = false;
    m_s.page_mode_discounts = 0;
    m_irq_sample_after_opcode = false;

    if (m_bus->IsStallPending())
        m_stream_open = false;

    if (unlikely(m_s.halted))
    {
        m_irq_latched = false;

        if (m_s.irq_asserted)
        {
            Halt(false);
            m_prev_opcode_address = m_s.PC.GetValue();
            CheckIRQs();
            if(m_s.irq_pending && !m_skip_irq_on_step)
                HandleIRQ();
            m_s.irq_pending = false;
        }
        else
        {
            m_s.last_ticks = 8;
            m_s.total_ticks += 8;
            return 8;
        }
    }
    else if (IsIRQReady())
    {
        m_irq_latched = false;
        m_prev_opcode_address = m_s.PC.GetValue();
        HandleIRQ();
        m_s.irq_pending = false;
        DisassembleNextOPCode();
    }
    else
    {
        m_irq_bus_cycles = m_bus->GetCycles();
        m_irq_latched = false;
        m_prev_opcode_address = m_s.PC.GetValue();
        TraceInstructionEvent();
        u8 opcode = FetchOpcode8();
        m_s.cycles += m_opcode_cycles[opcode];

        if (m_opcode_sizes[opcode] == 1 && m_opcode_cycles[opcode] > 1)
            ClockStreamCycle(m_s.PC.GetValue());

        m_s.irq_pending = !IsSetFlag(FLAG_INTERRUPT);
        m_opcodes[opcode](this);

        if (m_irq_sample_after_opcode)
            m_s.irq_pending = !IsSetFlag(FLAG_INTERRUPT);

        if (m_s.onebyte_un_nop || m_s.halted)
            m_s.irq_pending = false;

        m_irq_sample_ticks = k_m6502_irq_sample_ticks + m_bus->GetCycles() - m_irq_bus_cycles;

        DisassembleNextOPCode();
    }

    u32 ticks = (m_s.cycles * k_bus_cycles_int_tick_factor) - (u32)m_s.page_mode_discounts;

    m_s.last_ticks = ticks;
    m_s.total_ticks += ticks;

    return ticks;
}

INLINE bool M6502::IsIRQReady()
{
    return m_s.irq_pending && (m_s.irq_asserted || m_irq_latched) && m_irq_age >= m_irq_sample_ticks &&
        !m_skip_irq_on_step;
}

inline void M6502::HandleIRQ()
{
    u16 pc = m_s.PC.GetValue();
    m_stream_open = (pc & 0x0F) != 0x0F;
    ClockStreamCycle(pc);
    StackPush16(pc);
    StackPush8(m_s.P.GetValue() & ~FLAG_BREAK);
    SetFlag(FLAG_INTERRUPT);
    ClearFlag(FLAG_DECIMAL);

    m_s.PC.SetLow(MemRead8(0xFFFE));
    m_s.PC.SetHigh(MemRead8(0xFFFF));

    m_s.cycles += 7;

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    m_s.debug_next_irq = 3;
    m_cpu_breakpoint_hit = (m_s.debug_irq_mask & m_breakpoints_irq_enabled) != 0;
    u16 dest = m_s.PC.GetValue();
    PushCallStack(pc, dest, pc, true);

    TraceIRQEvent(pc, dest);
#endif
}

INLINE void M6502::TraceInstructionEvent()
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEnabled(TRACE_CPU))
        LogInstructionEvent();
}

INLINE void M6502::TraceIRQEvent(u16 pc, u16 vector)
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEnabled(TRACE_CPU_IRQ))
        LogIRQEvent(pc, vector);
}

INLINE void M6502::CheckIRQs()
{
    m_s.irq_pending = IsSetFlag(FLAG_INTERRUPT) ? false : m_s.irq_asserted;
}

INLINE bool M6502::IsIRQLatched() const
{
    return m_irq_latched;
}

INLINE void M6502::AssertIRQ(bool asserted, u8 irq_mask, u32 age)
{
    m_irq_latched = m_irq_latched || (!asserted && m_s.irq_asserted);
    m_irq_age = age;
    m_s.irq_asserted = asserted;
    m_s.debug_irq_mask = m_irq_latched ? m_s.debug_irq_mask : irq_mask;
}

INLINE void M6502::Halt(bool halted)
{
    m_s.halted = halted;
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    if (unlikely(m_profiler->IsEnabled()))
        m_profiler->Halt(halted, GetInstructionTicks());
#endif
}

INLINE bool M6502::IsHalted()
{
    return m_s.halted;
}

INLINE u32 M6502::GetInstructionTicks()
{
    return (m_s.cycles * k_bus_cycles_int_tick_factor) - (u32)m_s.page_mode_discounts;
}

INLINE void M6502::SetPageModeEnabled(bool enabled)
{
    m_page_mode_tick_discount = enabled ? 1 : 0;
}

INLINE void M6502::SetSkipIRQOnStep(bool skip)
{
    m_skip_irq_on_step = skip;
}

INLINE void M6502::SetDebugBRK(bool enable, u8 value, bool trigger_irq)
{
    m_debug_brk_enabled = enable;
    m_debug_brk_value = value;
    m_debug_brk_trigger_irq = trigger_irq;
}

INLINE void M6502::SetBreakpointHitAddress(u16 address)
{
    m_breakpoint_hit_address_valid = true;
    m_breakpoint_hit_address = address;
}

INLINE void M6502::ClockStreamCycle(u16 address)
{
    m_s.page_mode_discounts += (u8)m_stream_open & m_page_mode_tick_discount;
    m_stream_open = ((address & 0x0F) != 0x0F) & !m_s.irq_asserted;
}

INLINE u8 M6502::FetchOpcode8()
{
    const u16 addr = m_s.PC.GetValue();

    if (m_stream_open && !m_s.irq_asserted)
        m_s.page_mode_discounts += m_page_mode_tick_discount;

    m_stream_open = (addr & 0x0F) != 0x0F;

    u8 value = m_memory->Read(addr);
    m_s.PC.Increment();

    return value;
}

INLINE u8 M6502::FetchOperand8()
{
    const u16 addr = m_s.PC.GetValue();

    ClockStreamCycle(addr);

    u8 value = m_memory->Read(addr);
    m_s.PC.Increment();

    return value;
}

INLINE u16 M6502::FetchOperand16()
{
    const u16 addr = m_s.PC.GetValue();

    ClockStreamCycle(addr);
    ClockStreamCycle(addr + 1);

    u8 l = m_memory->Read(addr);
    u8 h = m_memory->Read(addr + 1);
    m_s.PC.SetValue(addr + 2);

    return Address16(h, l);
}

INLINE u8 M6502::MemRead8(u16 address)
{
    m_stream_open = false;
    m_irq_bus_cycles = m_bus->GetCycles();
    return m_memory->Read(address);
}

INLINE void M6502::MemWrite8(u16 address, u8 value)
{
    m_stream_open = false;
    m_irq_bus_cycles = m_bus->GetCycles();
    m_memory->Write(address, value);
}

INLINE u16 M6502::Address16(u8 high, u8 low)
{
    return static_cast<u16>(high << 8) | low;
}

INLINE bool M6502::PageCrossed(u16 old_address, u16 new_address)
{
    return (old_address ^ new_address) > 0x00FF;
}

INLINE void M6502::SetOrClearZNFlags(u8 result)
{
    ClearFlag(FLAG_ZERO | FLAG_NEGATIVE);
    m_s.P.SetValue(m_s.P.GetValue() | m_zn_flags_lut[result]);
}

INLINE void M6502::SetZNFlags(u8 result)
{
    m_s.P.SetValue(m_s.P.GetValue() | m_zn_flags_lut[result]);
}

INLINE void M6502::SetFlag(u8 flag)
{
    m_s.P.SetValue(m_s.P.GetValue() | flag);
}

INLINE void M6502::ClearFlag(u8 flag)
{
    m_s.P.SetValue(m_s.P.GetValue() & (~flag));
}

INLINE bool M6502::IsSetFlag(u8 flag)
{
    return (m_s.P.GetValue() & flag) != 0;
}

INLINE bool M6502::IsNotSetFlag(u8 flag)
{
    return (m_s.P.GetValue() & flag) == 0;
}

INLINE void M6502::StackPush16(u16 value)
{
    MemWrite8(STACK_ADDR | m_s.S.GetValue(), static_cast<u8>(value >> 8));
    m_s.S.Decrement();
    MemWrite8(STACK_ADDR | m_s.S.GetValue(), static_cast<u8>(value & 0x00FF));
    m_s.S.Decrement();
}

INLINE void M6502::StackPush8(u8 value)
{
    MemWrite8(STACK_ADDR | m_s.S.GetValue(), value);
    m_s.S.Decrement();
}

INLINE u16 M6502::StackPop16()
{
    m_s.S.Increment();
    u8 l = MemRead8(STACK_ADDR | m_s.S.GetValue());
    m_s.S.Increment();
    u8 h = MemRead8(STACK_ADDR | m_s.S.GetValue());
    return Address16(h, l);
}

INLINE u8 M6502::StackPop8()
{
    m_s.S.Increment();
    return MemRead8(STACK_ADDR | m_s.S.GetValue());
}

INLINE u8 M6502::ImmediateAddressing()
{
    return FetchOperand8();
}

INLINE u16 M6502::ZeroPageAddressing()
{
    return ZERO_PAGE_ADDR | FetchOperand8();
}

INLINE u16 M6502::ZeroPageAddressing(EightBitRegister* reg)
{
    u8 address = FetchOperand8();
    ClockStreamCycle(m_s.PC.GetValue() - 1);
    return ZERO_PAGE_ADDR | ((address + reg->GetValue()) & 0xFF);
}

INLINE u16 M6502::ZeroPageIndirectAddressing()
{
    u16 address = ZeroPageAddressing();
    u8 l = MemRead8(address);
    u8 h = MemRead8((address + 1) & 0x00FF);
    return Address16(h, l);
}

INLINE u16 M6502::ZeroPageIndexedIndirectAddressing()
{
    u16 address = ZeroPageAddressing(&m_s.X);
    u8 l = MemRead8(address);
    u8 h = MemRead8((address + 1) & 0x00FF);
    return Address16(h, l);
}

INLINE u16 M6502::ZeroPageIndirectIndexedAddressing(bool page_penalty)
{
    u16 address = ZeroPageAddressing();
    u8 l = MemRead8(address);
    u8 h = MemRead8((address + 1) & 0x00FF);
    u16 base = Address16(h, l);
    u16 result = base + m_s.Y.GetValue();
    if (page_penalty && PageCrossed(base, result))
        m_s.cycles++;
    return result;
}

INLINE s8 M6502::RelativeAddressing()
{
    return static_cast<s8>(FetchOperand8());
}

INLINE u16 M6502::AbsoluteAddressing()
{
    return FetchOperand16();
}

INLINE u16 M6502::AbsoluteAddressing(EightBitRegister* reg, bool page_penalty)
{
    u16 address = FetchOperand16();
    u16 result = address + reg->GetValue();
    if (page_penalty && PageCrossed(address, result))
        m_s.cycles++;
    return result;
}

INLINE u16 M6502::AbsoluteIndirectAddressing()
{
    u16 address = FetchOperand16();
    u8 l = MemRead8(address);
    u8 h = MemRead8(address + 1);
    return Address16(h, l);
}

INLINE u16 M6502::AbsoluteIndexedIndirectAddressing()
{
    u16 address = FetchOperand16() + m_s.X.GetValue();
    u8 l = MemRead8(address);
    u8 h = MemRead8(address + 1);
    return Address16(h, l);
}

INLINE bool M6502::RunToBreakpointHit()
{
    return m_run_to_breakpoint_hit;
}

INLINE std::vector<M6502::GLYNX_Breakpoint>* M6502::GetBreakpoints()
{
    return &m_breakpoints;
}

INLINE bool M6502::HasMemoryHooks(bool read) const
{
    return read ? m_memory_hooks_read : m_memory_hooks_write;
}

INLINE void M6502::CheckCpuAddressHooks(u16 address, bool read)
{
    if ((read ? m_vblank_watch_read : m_vblank_watch_write) && (address == m_vblank_watch_address))
        m_vblank_watch_hit = true;

    if (m_breakpoints_enabled)
        CheckMemoryBreakpoints(address, read);
}

INLINE u16 M6502::GetVBlankWatchAddress() const
{
    return m_vblank_watch_address;
}

INLINE bool M6502::GetVBlankWatchAccess(bool read) const
{
    return read ? m_vblank_watch_read : m_vblank_watch_write;
}

INLINE std::stack<M6502::GLYNX_CallStackEntry>* M6502::GetDisassemblerCallStack()
{
    return &m_disassembler_call_stack;
}

INLINE void M6502::PushCallStack(u16 src, u16 dest, u16 back, bool irq)
{
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    if (m_disassembler_call_stack.size() < 256)
    {
        GLYNX_CallStackEntry entry;
        entry.src = src;
        entry.dest = dest;
        entry.back = back;
        m_disassembler_call_stack.push(entry);
    }

    if (unlikely(m_profiler->IsEnabled()))
        ProfilerEnter(dest, irq);
#else
    UNUSED(src);
    UNUSED(dest);
    UNUSED(back);
    UNUSED(irq);
#endif
}

INLINE void M6502::PopCallStack(u8 stack_bytes)
{
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    if (!m_disassembler_call_stack.empty())
        m_disassembler_call_stack.pop();

    if (unlikely(m_profiler->IsEnabled()))
        m_profiler->Return((u8)(m_s.S.GetValue() - stack_bytes), GetInstructionTicks());
#else
    UNUSED(stack_bytes);
#endif
}

INLINE void M6502::CheckBreakpoints()
{
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    if (!m_check_breakpoints)
        return;

    m_check_breakpoints = false;
    m_run_to_breakpoint_hit = false;

    if (IsIRQReady())
        return;

    if (m_run_to_breakpoint_requested)
    {
        if (m_s.PC.GetValue() == m_run_to_breakpoint.address1)
        {
            m_run_to_breakpoint_hit = true;
            m_run_to_breakpoint_requested = false;
            return;
        }
    }

    if (!m_breakpoints_enabled)
        return;

    for (int i = 0; i < (int)m_breakpoints.size(); i++)
    {
        GLYNX_Breakpoint* brk = &m_breakpoints[i];

        if (!brk->enabled)
            continue;
        if (!brk->execute)
            continue;

        if (brk->range)
        {
            if (m_s.PC.GetValue() >= brk->address1 && m_s.PC.GetValue() <= brk->address2)
            {
                m_cpu_breakpoint_hit = true;
                m_run_to_breakpoint_requested = false;
                return;
            }
        }
        else
        {
            if (m_s.PC.GetValue() == brk->address1)
            {
                m_cpu_breakpoint_hit = true;
                m_run_to_breakpoint_requested = false;
                return;
            }
        }
    }

#endif
}

INLINE void M6502::DisassembleNextOPCode()
{
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    m_check_breakpoints = true;

    u16 address = m_s.PC.GetValue();
    GLYNX_Disassembler_Record* record = m_memory->GetOrCreateDisassemblerRecord(address);

    assert(IsValidPointer(record));

    u8 opcode = m_memory->Read<true>(address);
    u8 opcode_size = m_opcode_sizes[opcode];

    bool changed = (record->opcodes[0] != opcode);
    record->opcodes[0] = opcode;

    for (int i = 1; i < opcode_size; i++)
    {
        u8 mem_byte = m_memory->Read<true>(address + i);

        if (record->opcodes[i] != mem_byte)
        {
            changed = true;
            record->opcodes[i] = mem_byte;
        }
    }

    if (!changed && record->size != 0)
    {
        if (m_s.debug_next_irq > 0)
        {
            record->irq = m_s.debug_next_irq;
            m_s.debug_next_irq = 0;
        }
        return;
    }

    InvalidateOverlappingRecords(address, opcode_size);

    PopulateDisassemblerRecord(record, opcode, address);
#endif
}

INLINE void M6502::InvalidateOverlappingRecords(u16 address, u8 opcode_size)
{
#if !defined(GLYNX_DISABLE_DISASSEMBLER)

    for (int back = 1; back < 3; ++back)
    {
        int prev_start = (int)address - back;
        if (prev_start < 0)
            continue;

        GLYNX_Disassembler_Record* prev = m_memory->GetDisassemblerRecord(prev_start);
        if (!IsValidPointer(prev) || prev->size == 0)
            continue;

        int distance = address - prev_start;
        if (prev->size > distance)
        {
            prev->size = 0;
            prev->name[0] = 0;
            prev->bytes[0] = 0;
        }
    }

    if (opcode_size > 1)
    {
        for (int fwd = 1; fwd < opcode_size; ++fwd)
        {
            u16 fwd_addr = address + fwd;
            GLYNX_Disassembler_Record* fwd_record = m_memory->GetDisassemblerRecord(fwd_addr);
            if (!IsValidPointer(fwd_record) || fwd_record->size == 0)
                continue;

            fwd_record->size = 0;
            fwd_record->name[0] = 0;
            fwd_record->bytes[0] = 0;
        }
    }
#else
    UNUSED(address);
    UNUSED(opcode_size);
#endif
}

INLINE void M6502::SetDisassemblerOperandText(GLYNX_Disassembler_Record* record, const char* text)
{
    if (!IsValidPointer(text) || (text[0] == 0))
        return;

    const char* match = record->name;
    const char* last_match = NULL;
    while ((match = strstr(match, text)) != NULL)
    {
        last_match = match;
        match++;
    }

    if (IsValidPointer(last_match))
    {
        record->operand_offset = (int)(last_match - record->name);
        record->operand_length = (int)strlen(text);
    }
}

INLINE void M6502::SetDisassemblerOperand(GLYNX_Disassembler_Record* record, u16 address, bool is_zp, const char* text)
{
    record->has_operand_address = true;
    record->operand_address = address;
    record->operand_is_zp = is_zp;
    SetDisassemblerOperandText(record, text);
}

INLINE void M6502::FormatDisassemblerDataBytes(char* text, size_t text_size, const u8* bytes, u8 size)
{
    const char* directive = ".byte";

    if (m_disassembler_syntax == GLYNX_Disassembler_Syntax_LYXASS)
        directive = ".db";
    else if (m_disassembler_syntax == GLYNX_Disassembler_Syntax_MADS)
        directive = "dta";

    int pos = snprintf(text, text_size, "{n}%s ", directive);
    for (u8 i = 0; i < size && pos > 0 && pos < (int)text_size; i++)
        pos += snprintf(text + pos, text_size - pos, "%s{o}$%02X", (i == 0) ? "" : ",", bytes[i]);
}

INLINE void M6502::PopulateDisassemblerRecord(GLYNX_Disassembler_Record* record, u8 opcode, u16 address, bool preview)
{
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    u8 opcode_size = m_opcode_sizes[opcode];

    record->address = address;
    record->rom = address >= 0xFE00 && m_memory->GetDebugRegion(address) == Memory::DebugRegionBIOS;
    record->name[0] = 0;
    record->bytes[0] = 0;
    record->segment[0] = 0;
    record->size = opcode_size;
    record->jump = false;
    record->jump_address = 0;
    record->subroutine = false;
    record->irq = 0;
    record->has_operand_address = false;
    record->operand_address = 0;
    record->operand_is_zp = false;
    record->operand_offset = 0;
    record->operand_length = 0;

    if (!preview && m_s.debug_next_irq > 0)
    {
        record->irq = m_s.debug_next_irq;
        m_s.debug_next_irq = 0;
    }

    int pos = 0;
    for (int i = 0; i < opcode_size; i++)
    {
        static const char hex_chars[] = "0123456789ABCDEF";
        u8 byte = record->opcodes[i];
        record->bytes[pos++] = hex_chars[byte >> 4];
        record->bytes[pos++] = hex_chars[byte & 0x0F];
        record->bytes[pos++] = ' ';
    }
    record->bytes[pos] = 0;

    u8 op1 = record->opcodes[1];
    u8 op2 = record->opcodes[2];
    const char* format = k_m6502_opcode_names[opcode].name[m_disassembler_syntax];

    switch (k_m6502_opcode_names[opcode].type)
    {
        case GLYNX_OPCode_Type_Implied:
        {
            snprintf(record->name, 64, "%s", format);
            break;
        }
        case GLYNX_OPCode_Type_1b:
        {
            bool has_address = !strstr(k_m6502_opcode_names[opcode].name[GLYNX_Disassembler_Syntax_Gearlynx], "#$");
            snprintf(record->name, 64, format, op1);
            if (has_address)
            {
                char operand_text[8];
                snprintf(operand_text, sizeof(operand_text), "$%02X", op1);
                SetDisassemblerOperand(record, op1, true, operand_text);
            }
            break;
        }
        case GLYNX_OPCode_Type_1b_1b:
        {
            snprintf(record->name, 64, format, op1, op2);
            break;
        }
        case GLYNX_OPCode_Type_1b_2b:
        {
            u16 operand = op2 | (m_memory->Read<true>(address + 3) << 8);
            snprintf(record->name, 64, format, op1, operand);
            char operand_text[8];
            snprintf(operand_text, sizeof(operand_text), "$%04X", operand);
            SetDisassemblerOperand(record, operand, false, operand_text);
            break;
        }
        case GLYNX_OPCode_Type_2b:
        {
            u16 operand = op1 | (op2 << 8);
            snprintf(record->name, 64, format, operand);
            char operand_text[8];
            snprintf(operand_text, sizeof(operand_text), "$%04X", operand);
            SetDisassemblerOperand(record, operand, false, operand_text);
            break;
        }
        case GLYNX_OPCode_Type_2b_2b_2b:
        {
            snprintf(record->name, 64, format, op1 | (op2 << 8), m_memory->Read<true>(address + 3) | (m_memory->Read<true>(address + 4) << 8), m_memory->Read<true>(address + 5) | (m_memory->Read<true>(address + 6) << 8));
            break;
        }
        case GLYNX_OPCode_Type_1b_Relative:
        {
            s8 rel = (s8)op1;
            u16 jump_address = address + 2 + rel;
            record->jump = true;
            record->jump_address = jump_address;
            if (m_disassembler_syntax == GLYNX_Disassembler_Syntax_Gearlynx)
            {
                snprintf(record->name, 64, format, jump_address, rel);
                char operand_text[8];
                snprintf(operand_text, sizeof(operand_text), "$%04X", jump_address);
                SetDisassemblerOperandText(record, operand_text);
            }
            else
            {
                int operand = rel + 2;
                snprintf(record->name, 64, format, operand);
                char operand_text[16];
                snprintf(operand_text, sizeof(operand_text), "*%+d", operand);
                SetDisassemblerOperandText(record, operand_text);
            }
            break;
        }
        case GLYNX_OPCode_Type_1b_1b_Relative:
        {
            s8 rel = (s8)op2;
            u16 jump_address = address + 3 + rel;
            record->jump = true;
            record->jump_address = jump_address;
            if (m_disassembler_syntax == GLYNX_Disassembler_Syntax_Gearlynx)
            {
                snprintf(record->name, 64, format, op1, jump_address, rel);
                char operand_text[8];
                snprintf(operand_text, sizeof(operand_text), "$%04X", jump_address);
                SetDisassemblerOperandText(record, operand_text);
            }
            else if (m_disassembler_syntax == GLYNX_Disassembler_Syntax_MADS)
            {
                snprintf(record->name, 64, format, op1, op2);
            }
            else if (m_disassembler_syntax == GLYNX_Disassembler_Syntax_CC65)
            {
                int operand = rel + 1;
                snprintf(record->name, 64, format, op1, operand);
                char operand_text[16];
                snprintf(operand_text, sizeof(operand_text), "*%+d", operand);
                SetDisassemblerOperandText(record, operand_text);
            }
            else
            {
                int operand = rel + 3;
                snprintf(record->name, 64, format, op1, operand);
                char operand_text[16];
                snprintf(operand_text, sizeof(operand_text), "*%+d", operand);
                SetDisassemblerOperandText(record, operand_text);
            }
            break;
        }
        case GLYNX_OPCode_Type_BRK:
        {
            if (m_disassembler_syntax == GLYNX_Disassembler_Syntax_Gearlynx)
            {
                if (op1 == 0x00)
                    snprintf(record->name, 64, "{n}BRK");
                else
                    snprintf(record->name, 64, "{n}BRK {o}#$%02X", op1);
            }
            else if (m_disassembler_syntax == GLYNX_Disassembler_Syntax_MADS)
            {
                if (op1 == 0x00)
                    snprintf(record->name, 64, "%s", format);
                else
                    snprintf(record->name, 64, "{n}dta {o}$00,$%02X", op1);
            }
            else
            {
                snprintf(record->name, 64, format, op1);
            }
            break;
        }
        case GLYNX_OPCode_Type_Data:
        {
            if (m_disassembler_syntax == GLYNX_Disassembler_Syntax_Gearlynx)
                snprintf(record->name, 64, "%s", format);
            else
                FormatDisassemblerDataBytes(record->name, sizeof(record->name), record->opcodes, opcode_size);
            break;
        }
        default:
        {
            break;
        }
    }

    // JMP $nn, JSR $nn
    if (opcode == 0x4C || opcode == 0x20)
    {
        u16 jump_address = Address16(record->opcodes[2], record->opcodes[1]);
        record->jump = true;
        record->jump_address = jump_address;
    }

    // JSR $nn
    if (opcode == 0x20)
    {
        record->subroutine = true;
    }

    if (record->irq > 0 && record->irq < 4)
    {
        static const char* k_irq_auto_symbol_format[4] = {
            "????_%04X", "RESET_%04X", "NMI_%04X", "IRQ_%04X"
        };
        snprintf(record->auto_symbol, 64, k_irq_auto_symbol_format[record->irq], address);
    }

    if (!preview && record->jump)
    {
        GLYNX_Disassembler_Record* target = m_memory->GetOrCreateDisassemblerRecord(record->jump_address);
        if (IsValidPointer(target))
        {
            if (record->subroutine)
            {
                snprintf(target->auto_symbol, 64, "SUB_%04X", record->jump_address);
            }
            else if (strncmp(target->auto_symbol, "SUB_", 4) != 0)
            {
                snprintf(target->auto_symbol, 64, "TAG_%04X", record->jump_address);
            }
        }
    }

    if (record->rom)
        strncpy(record->segment, "BIOS", 5);
    else
        strncpy(record->segment, "RAM ", 5);

#else
    UNUSED(record);
    UNUSED(opcode);
    UNUSED(address);
    UNUSED(preview);
#endif
}

INLINE void M6502::DisassembleAhead(int count)
{
    DisassembleAhead(m_s.PC.GetValue(), count, 0);
}

inline void M6502::DisassembleAhead(u16 start_address, int count, int depth)
{
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    if (depth > 3)
        return;

    u16 address = start_address;
    int disassembled = 0;

    while (disassembled < count && address < 0xFFFF)
    {
        GLYNX_Disassembler_Record* record = m_memory->GetOrCreateDisassemblerRecord(address);

        if (!IsValidPointer(record))
            break;

        u8 opcode = m_memory->Read<true>(address);
        u8 opcode_size = m_opcode_sizes[opcode];

        if ((u32)address + opcode_size > 0xFFFF)
            break;

        bool changed = (record->opcodes[0] != opcode);
        record->opcodes[0] = opcode;

        for (int i = 1; i < opcode_size; i++)
        {
            u8 mem_byte = m_memory->Read<true>(address + i);
            if (record->opcodes[i] != mem_byte)
            {
                changed = true;
                record->opcodes[i] = mem_byte;
            }
        }

        if (changed || record->size == 0)
        {
            InvalidateOverlappingRecords(address, opcode_size);

            int saved_irq = m_s.debug_next_irq;
            m_s.debug_next_irq = 0;
            PopulateDisassemblerRecord(record, opcode, address);
            m_s.debug_next_irq = saved_irq;
        }

        if (record->jump)
        {
            DisassembleAhead(record->jump_address, count / 2, depth + 1);
        }

        address += opcode_size;
        disassembled++;

        // Stop at unconditional control flow (end of block)
        // 0x40=RTI, 0x4C=JMP abs, 0x60=RTS, 0x6C=JMP (ind), 0x7C=JMP (abs,X), 0x80=BRA
        if (opcode == 0x40 || opcode == 0x4C || opcode == 0x60 || opcode == 0x6C || opcode == 0x7C || opcode == 0x80)
            break;
    }
#else
    UNUSED(start_address);
    UNUSED(count);
    UNUSED(depth);
#endif
}

#endif /* M6502_INLINE_H */
