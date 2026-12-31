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

#include "mcp_debug_adapter.h"
#include "input.h"
#include "log.h"
#include "../utils.h"
#include "../emu.h"
#include "../gui.h"
#include "../gui_actions.h"
#include "../gui_cheats.h"
#include "../gui_debug_disassembler.h"
#include "../gui_debug_memory.h"
#include "../gui_debug_memeditor.h"
#include "../gui_debug_rewind.h"
#include "../gui_debug_trace_logger.h"
#include "../gui_debug_profiler.h"
#include "../trace_logger_formatter.h"
#include "../config.h"
#include "../events.h"
#include "../rewind.h"
#include "../video_recorder.h"
#include "mikey_defines.h"
#include <cstring>
#include <cctype>
#include <cmath>
#include <sstream>
#include <iomanip>
#include <vector>
#include <algorithm>

static json cheat_to_json(int index, const gui_CheatEntry* entry)
{
    json cheat;
    cheat["index"] = index;
    cheat["code"] = entry->code;
    cheat["description"] = entry->description;
    cheat["enabled"] = entry->enabled;
    cheat["valid"] = entry->valid;
    cheat["active"] = entry->active;
    return cheat;
}

static const char* cart_bank_type_name(GLYNX_Cartridge_Bank_Type type)
{
    switch (type)
    {
        case GLYNX_CART_BANK_ROM:
            return "ROM";
        case GLYNX_CART_BANK_RAM:
            return "RAM";
        case GLYNX_CART_BANK_RAM_PERSISTENT:
            return "RAM+SAVE";
        default:
            return "UNUSED";
    }
}

static const char* scb_status_name(Debug_SCB_Status status)
{
    switch (status)
    {
        case Debug_SCB_Status_Drawn:
            return "drawn";
        case Debug_SCB_Status_Skipped:
            return "skipped";
        case Debug_SCB_Status_Offscreen:
            return "offscreen";
        case Debug_SCB_Status_NoPixels:
            return "no_pixels";
        case Debug_SCB_Status_NotCaptured:
            return "not_captured";
        default:
            return "invalid";
    }
}

static bool cart_bank_available(Media* media, int bank)
{
    return media->GetCartBankData(bank) != NULL && media->GetCartBankSize(bank) > 0;
}

static json make_cart_bank_json(Media* media, int bank, std::ostringstream& ss)
{
    json result;
    result["index"] = bank;
    result["name"] = media->GetCartBankName(bank);
    result["type"] = cart_bank_type_name(media->GetCartBankType(bank));
    result["writable"] = media->IsCartBankWritable(bank);
    result["persistent"] = media->IsCartBankPersistent(bank);
    result["size"] = media->GetCartBankSize(bank);
    result["size_kb"] = media->GetCartBankSize(bank) / 1024;
    result["block_size"] = media->GetCartBankBlockSize(bank);
    result["block_count"] = media->GetCartBankBlockCount(bank);

    if (cart_bank_available(media, bank))
    {
        ss << std::setw(2) << (int)media->PeekCartBank(bank);
        result["peek_value"] = ss.str();
        ss.str("");
    }

    return result;
}

struct DisassemblerBookmark
{
    u16 address;
    char name[32];
};

static bool NormalizeMemoryAreaAddress(const MemoryAreaInfo& info, u32 address, u32* offset)
{
    if (!IsValidPointer(offset) || !IsValidPointer(info.data) || info.size == 0)
        return false;

    u64 display_start = info.cpu_offset;
    u64 display_end = display_start + info.size;

    if ((u64)address >= display_start && (u64)address < display_end)
    {
        *offset = address - info.cpu_offset;
        return true;
    }

    if (address < info.size)
    {
        *offset = address;
        return true;
    }

    return false;
}

static bool MemoryAreaContainsDisplayAddress(const MemoryAreaInfo& info, u32 address)
{
    if (!IsValidPointer(info.data) || info.size == 0)
        return false;

    u64 display_start = info.cpu_offset;
    u64 display_end = display_start + info.size;

    return (u64)address >= display_start && (u64)address < display_end;
}

void DebugAdapter::Pause()
{
    emu_debug_enable();
    emu_debug_break();
}

void DebugAdapter::Resume()
{
    if (config_debug.debug)
        emu_debug_continue();
    else
        emu_resume();
}

json DebugAdapter::PauseEmulation(const json& paused)
{
    if (emu_is_empty())
        return {{"error", "No media loaded"}};

    bool resume = paused.is_boolean() && !paused.get<bool>();

    if (resume)
        emu_resume();
    else if (paused.is_boolean())
        emu_pause();

    json result = {{"paused", emu_is_debug_idle() || emu_is_paused()}};

    if (resume && emu_is_debug_idle())
        result["note"] = "Stopped in the debugger, use debug_continue";

    return result;
}

void DebugAdapter::StepInto()
{
    emu_debug_enable();
    emu_debug_step_into();
}

void DebugAdapter::StepOver()
{
    emu_debug_enable();
    emu_debug_step_over();
}

void DebugAdapter::StepOut()
{
    emu_debug_enable();
    emu_debug_step_out();
}

void DebugAdapter::StepFrame(int frames)
{
    emu_debug_enable();
    emu_debug_step_frames(frames);
}

json DebugAdapter::Reset(const json& stop_at_start)
{
    OverrideStart(stop_at_start);
    gui_action_reset();

    json result = {{"success", true}};
    FinishStart(stop_at_start, result);
    return result;
}

void DebugAdapter::OverrideStart(const json& stop_at_start)
{
    if (!stop_at_start.is_boolean())
        return;

    emu_debug_override_start(stop_at_start.get<bool>());
}

void DebugAdapter::FinishStart(const json& stop_at_start, json& result)
{
    emu_debug_clear_start_override();

    if (result.contains("error"))
        return;

    if (stop_at_start.is_boolean() && config_debug.debug)
        emu_resume();

    result["paused"] = emu_is_debug_idle() || emu_is_paused();
}

json DebugAdapter::GetDebugStatus()
{
    json result;

    if (!m_core)
    {
        result["error"] = "Core not initialized";
        return result;
    }

    bool is_paused = emu_is_debug_idle() || emu_is_paused();

    result["paused"] = is_paused;
    result["total_cycles"] = m_core->GetTotalCycles();

    if (is_paused)
    {
        M6502* cpu = m_core->GetM6502();
        u16 pc = cpu->GetState()->PC.GetValue();

        bool at_breakpoint = cpu->BreakpointHit();

        result["at_breakpoint"] = at_breakpoint;

        std::ostringstream pc_ss;
        pc_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << pc;
        result["pc"] = pc_ss.str();
    }
    else
    {
        result["at_breakpoint"] = false;
    }

    return result;
}

void DebugAdapter::SetBreakpoint(u16 address, bool read, bool write, bool execute)
{
    M6502* cpu = m_core->GetM6502();

    bool added;

    if (execute && !read && !write)
    {
        added = cpu->AddBreakpoint(address);
    }
    else
    {
        char buffer[16];
        snprintf(buffer, sizeof(buffer), "%04X", address);
        added = cpu->AddBreakpoint(buffer, read, write, execute);
    }

    if (added)
        emu_debug_enable();
}

void DebugAdapter::SetBreakpointRange(u16 start_address, u16 end_address, bool read, bool write, bool execute)
{
    M6502* cpu = m_core->GetM6502();

    char buffer[16];
    snprintf(buffer, sizeof(buffer), "%04X-%04X", start_address, end_address);

    if (cpu->AddBreakpoint(buffer, read, write, execute))
        emu_debug_enable();
}

void DebugAdapter::ClearBreakpointByAddress(u16 address, u16 end_address)
{
    M6502* cpu = m_core->GetM6502();

    std::vector<M6502::GLYNX_Breakpoint>* breakpoints = cpu->GetBreakpoints();

    for (int i = (int)breakpoints->size() - 1; i >= 0; i--)
    {
        M6502::GLYNX_Breakpoint& bp = (*breakpoints)[i];

        if (end_address > 0 && end_address >= address)
        {
            if (bp.range && bp.address1 == address && bp.address2 == end_address)
                breakpoints->erase(breakpoints->begin() + i);
        }
        else
        {
            if (!bp.range && bp.address1 == address)
                breakpoints->erase(breakpoints->begin() + i);
        }
    }
}

std::vector<BreakpointInfo> DebugAdapter::ListBreakpoints()
{
    std::vector<BreakpointInfo> result;
    M6502* cpu = m_core->GetM6502();
    std::vector<M6502::GLYNX_Breakpoint>* breakpoints = cpu->GetBreakpoints();

    for (const M6502::GLYNX_Breakpoint& brk : *breakpoints)
    {
        BreakpointInfo info;
        info.enabled = brk.enabled;
        info.address1 = brk.address1;
        info.address2 = brk.address2;
        info.read = brk.read;
        info.write = brk.write;
        info.execute = brk.execute;
        info.range = brk.range;
        result.push_back(info);
    }

    return result;
}

void DebugAdapter::SetBreakpointOnIRQ(int irq)
{
    if (irq >= 0 && irq < 8)
    {
        emu_debug_irq_breakpoints[irq] = true;
        emu_debug_enable();
    }
}

void DebugAdapter::ClearBreakpointOnIRQ(int irq)
{
    if (irq >= 0 && irq < 8)
        emu_debug_irq_breakpoints[irq] = false;
}

u8 DebugAdapter::GetBreakpointIRQMask()
{
    u8 mask = 0;
    for (int i = 0; i < 8; i++)
    {
        if (emu_debug_irq_breakpoints[i])
            mask = SET_BIT(mask, i);
    }
    return mask;
}

void DebugAdapter::SetRegister(const std::string& name, u32 value)
{
    M6502* cpu = m_core->GetM6502();
    M6502::M6502_State* state = cpu->GetState();

    if (name == "PC")
        state->PC.SetValue((u16)value);
    else if (name == "A")
        state->A.SetValue((u8)value);
    else if (name == "X")
        state->X.SetValue((u8)value);
    else if (name == "Y")
        state->Y.SetValue((u8)value);
    else if (name == "S")
        state->S.SetValue((u8)value);
    else if (name == "P")
        state->P.SetValue((u8)value);
}

std::vector<MemoryAreaInfo> DebugAdapter::ListMemoryAreas()
{
    std::vector<MemoryAreaInfo> result;

    for (int i = 0; i < MEMORY_EDITOR_MAX; i++)
    {
        MemoryAreaInfo info = GetMemoryAreaInfo(i);
        if (IsValidPointer(info.data) && info.size > 0)
        {
            result.push_back(info);
        }
    }

    return result;
}

std::vector<u8> DebugAdapter::ReadMemoryArea(int area, u32 offset, size_t size)
{
    std::vector<u8> result;
    MemoryAreaInfo info = GetMemoryAreaInfo(area);

    if (!IsValidPointer(info.data))
        return result;

    // Adjust offset for areas with base addresses (matching GUI display)
    u32 base_address = 0;
    if (area == MEMORY_EDITOR_STACK)
        base_address = 0x100;
    else if (area == MEMORY_EDITOR_BIOS)
        base_address = 0xFE00;

    // If offset includes the base address, subtract it
    if (offset >= base_address)
        offset -= base_address;

    if (offset >= info.size)
        return result;

    u32 bytes_to_read = info.size - offset;
    if (size < bytes_to_read)
        bytes_to_read = (u32)size;

    for (u32 i = 0; i < bytes_to_read; i++)
    {
        result.push_back(info.data[offset + i]);
    }

    return result;
}

size_t DebugAdapter::WriteMemoryArea(int area, u32 offset, const std::vector<u8>& data)
{
    MemoryAreaInfo info = GetMemoryAreaInfo(area);

    if (!IsValidPointer(info.data))
        return 0;

    // Adjust offset for areas with base addresses (matching GUI display)
    u32 base_address = 0;
    if (area == MEMORY_EDITOR_STACK)
        base_address = 0x100;
    else if (area == MEMORY_EDITOR_BIOS)
        base_address = 0xFE00;

    // If offset includes the base address, subtract it
    if (offset >= base_address)
        offset -= base_address;

    if (offset >= info.size || data.size() > info.size - offset)
        return 0;

    for (size_t i = 0; i < data.size(); i++)
    {
        info.data[offset + i] = data[i];
    }

    return data.size();
}

std::vector<DisasmLine> DebugAdapter::GetDisassembly(u16 start_address, u16 end_address, bool resolve_symbols)
{
    std::vector<DisasmLine> result;
    Memory* memory = m_core->GetMemory();

    // Scan backwards to find any instruction that might span into our range
    u16 scan_start = start_address;
    const int MAX_INSTRUCTION_SIZE = 3;  // 6502 instructions are 1-3 bytes

    for (int lookback = 1; lookback < MAX_INSTRUCTION_SIZE && scan_start > 0; lookback++)
    {
        u16 check_addr = start_address - lookback;

        GLYNX_Disassembler_Record* record = memory->GetDisassemblerRecord(check_addr);

        if (IsValidPointer(record) && record->name[0] != 0)
        {
            // Check if this instruction spans into our range
            u16 instr_end = check_addr + record->size - 1;
            if (instr_end >= start_address)
            {
                // This instruction overlaps with our range, start from here
                scan_start = check_addr;
                break;
            }
        }
    }

    u32 addr = scan_start;

    while (addr <= (u32)end_address)
    {
        GLYNX_Disassembler_Record* record = memory->GetDisassemblerRecord((u16)addr);

        if (IsValidPointer(record) && record->name[0] != 0)
        {
            DisasmLine line;
            line.address = (u16)addr;
            line.rom = record->rom;
            line.name = record->name;
            strip_color_tags(line.name);
            line.bytes = record->bytes;
            line.segment = record->segment;
            line.size = record->size;
            line.jump = record->jump;
            line.jump_address = record->jump_address;
            line.has_operand_address = record->has_operand_address;
            line.operand_address = record->operand_address;
            line.operand_is_zp = record->operand_is_zp;
            line.subroutine = record->subroutine;
            line.irq = record->irq;

            if (resolve_symbols)
            {
                std::string instr = line.name;
                if (!gui_debug_resolve_symbol(record, instr, "", ""))
                    gui_debug_resolve_label(record, instr, "", "");
                line.name = instr;
            }

            result.push_back(line);

            // Move to next instruction
            addr = addr + (u32)record->size;

            if (record->size == 0)
                addr++;
        }
        else
        {
            // No record at this address, try next byte
            addr++;
        }
    }

    return result;
}

MemoryAreaInfo DebugAdapter::GetMemoryAreaInfo(int area)
{
    MemoryAreaInfo info;
    info.id = area;
    info.data = NULL;
    info.size = 0;
    info.cpu_offset = 0;

    Memory* memory = m_core->GetMemory();
    Media* media = m_core->GetMedia();
    EEPROM* eeprom = media->GetEEPROMInstance();

    switch (area)
    {
        case MEMORY_EDITOR_RAM:
            info.name = "RAM";
            info.data = memory->GetRAM();
            info.size = 0x10000;
            info.cpu_offset = 0x0000;
            break;
        case MEMORY_EDITOR_ZERO_PAGE:
            info.name = "ZP";
            info.data = memory->GetRAM();
            info.size = 0x100;
            info.cpu_offset = 0x0000;
            break;
        case MEMORY_EDITOR_STACK:
            info.name = "STACK";
            info.data = memory->GetRAM() + 0x100;
            info.size = 0x100;
            info.cpu_offset = 0x0100;
            break;
        case MEMORY_EDITOR_BANK0:
            info.name = media->GetCartBankName(Media::CART_BANK_0);
            info.data = media->GetCartBankData(Media::CART_BANK_0);
            info.size = media->GetCartBankSize(Media::CART_BANK_0);
            info.cpu_offset = 0x0000;
            break;
        case MEMORY_EDITOR_BANK0A:
            info.name = media->GetCartBankName(Media::CART_BANK_0_A);
            info.data = media->GetCartBankData(Media::CART_BANK_0_A);
            info.size = media->GetCartBankSize(Media::CART_BANK_0_A);
            info.cpu_offset = 0x0000;
            break;
        case MEMORY_EDITOR_BANK1:
            info.name = media->GetCartBankName(Media::CART_BANK_1);
            info.data = media->GetCartBankData(Media::CART_BANK_1);
            info.size = media->GetCartBankSize(Media::CART_BANK_1);
            info.cpu_offset = 0x0000;
            break;
        case MEMORY_EDITOR_BANK1A:
            info.name = media->GetCartBankName(Media::CART_BANK_1_A);
            info.data = media->GetCartBankData(Media::CART_BANK_1_A);
            info.size = media->GetCartBankSize(Media::CART_BANK_1_A);
            info.cpu_offset = 0x0000;
            break;
        case MEMORY_EDITOR_BIOS:
            info.name = "BIOS";
            info.data = media->GetBIOS();
            info.size = GLYNX_BIOS_SIZE;
            info.cpu_offset = 0xFE00;
            break;
        case MEMORY_EDITOR_EEPROM:
            info.name = "EEPROM";
            if (eeprom->IsAvailable())
            {
                info.data = eeprom->GetData();
                info.size = eeprom->GetSize();
            }
            info.cpu_offset = 0x0000;
            break;
        default:
            break;
    }

    return info;
}

json DebugAdapter::GetMediaInfo()
{
    json info;
    Media* media = m_core->GetMedia();

    info["emulator"] = GLYNX_TITLE;
    info["emulator_version"] = GLYNX_VERSION;
    info["ready"] = media->IsReady();
    info["file_path"] = media->GetFilePath();
    info["file_name"] = media->GetFileName();
    info["file_directory"] = media->GetFileDirectory();
    info["file_extension"] = media->GetFileExtension();

    std::ostringstream crc_ss;
    crc_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(8) << media->GetCRC();
    info["crc"] = crc_ss.str();

    info["rom_size"] = media->GetROMSize();
    info["softpatch_applied"] = media->IsSoftpatchApplied();
    if (media->IsSoftpatchApplied())
        info["softpatch_path"] = media->GetSoftpatchPath();

    // Media type
    Media::GLYNX_Media_Type type = media->GetType();
    switch (type)
    {
        case Media::MEDIA_LYNX:
            info["media_type"] = "Lynx";
            break;
        case Media::MEDIA_HOMEBREW:
            info["media_type"] = "Homebrew";
            break;
        case Media::MEDIA_EPYX_HEADERLESS:
            info["media_type"] = "Epyx Headerless";
            break;
        default:
            info["media_type"] = "Unknown";
            break;
    }

    // Rotation
    GLYNX_Rotation rotation = media->GetRotation();
    switch (rotation)
    {
        case GLYNX_ROTATION_AUTO:
            info["rotation"] = "Auto";
            break;
        case GLYNX_ROTATION_LEFT:
            info["rotation"] = "90 CCW";
            break;
        case GLYNX_ROTATION_RIGHT:
            info["rotation"] = "90 CW";
            break;
        case GLYNX_ROTATION_DISABLED:
            info["rotation"] = "Disabled";
            break;
        case GLYNX_ROTATION_180:
            info["rotation"] = "180";
            break;
        default:
            info["rotation"] = "Unknown";
            break;
    }

    // EEPROM type
    GLYNX_EEPROM eeprom = media->GetEEPROM();
    u8 eeprom_base = eeprom & 0x3F;
    switch (eeprom_base)
    {
        case GLYNX_EEPROM_NONE:
            info["eeprom"] = "None";
            break;
        case GLYNX_EEPROM_93C46:
            info["eeprom"] = "93C46";
            break;
        case GLYNX_EEPROM_93C56:
            info["eeprom"] = "93C56";
            break;
        case GLYNX_EEPROM_93C66:
            info["eeprom"] = "93C66";
            break;
        case GLYNX_EEPROM_93C76:
            info["eeprom"] = "93C76";
            break;
        case GLYNX_EEPROM_93C86:
            info["eeprom"] = "93C86";
            break;
        default:
            info["eeprom"] = "Unknown";
            break;
    }
    info["eeprom_sd"] = (eeprom & GLYNX_EEPROM_SD) != 0;
    info["eeprom_8bit"] = (eeprom & GLYNX_EEPROM_8BIT) != 0;

    switch (media->GetCartridgeHardware())
    {
        case GLYNX_CARTRIDGE_HARDWARE_GAME_DRIVE:
            info["cartridge_hardware"] = "GameDrive";
            break;
        case GLYNX_CARTRIDGE_HARDWARE_EL_CHEAPO_SD:
            info["cartridge_hardware"] = "ElCheapoSD";
            break;
        default:
            info["cartridge_hardware"] = "Standard";
            break;
    }

    info["audin"] = media->GetAudin();
    info["bios_loaded"] = media->IsBiosLoaded();
    info["bios_valid"] = media->IsBiosValid();

    // Header data
    json header;
    header["format"] = media->GetFormatName();
    header["name"] = media->GetHeaderName();
    header["manufacturer"] = media->GetHeaderManufacturer();
    header["bank0_page_size"] = media->GetHeaderBank0PageSize();
    header["bank1_page_size"] = media->GetHeaderBank1PageSize();
    info["header"] = header;

    json banks = json::array();
    std::ostringstream bank_ss;
    bank_ss << std::hex << std::uppercase << std::setfill('0');
    for (int bank = 0; bank < Media::CART_BANK_COUNT; bank++)
    {
        if (cart_bank_available(media, bank))
            banks.push_back(make_cart_bank_json(media, bank, bank_ss));
    }
    info["cart_banks"] = banks;

    if (type == Media::MEDIA_HOMEBREW)
    {
        std::ostringstream addr_ss;
        addr_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << media->GetHomebrewBootAddress();
        info["homebrew_boot_address"] = addr_ss.str();
    }

    return info;
}

json DebugAdapter::ListRecentMedia()
{
    json result;
    json recent_media = json::array();

    for (int index = 0; index < config_max_recent_roms; index++)
    {
        const std::string& path = config_emulator.recent_roms[index];

        if (path.empty())
            continue;

        json entry;
        entry["index"] = index;
        entry["file_path"] = path;
        entry["file_name"] = get_filename(path.c_str());
        recent_media.push_back(entry);
    }

    result["count"] = recent_media.size();
    result["recent_media"] = recent_media;

    return result;
}

json DebugAdapter::Get6502Status()
{
    json status;
    M6502* processor = m_core->GetM6502();
    M6502::M6502_State* cpu = processor->GetState();
    Memory::Memory_State* mem = m_core->GetMemory()->GetState();
    Mikey::Mikey_State* mikey = m_core->GetMikey()->GetState();

    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    // Status register (P) with flag breakdown
    ss << std::setw(2) << (int)cpu->P.GetValue();
    status["P"] = ss.str();
    ss.str("");

    // Individual flags
    u8 p = cpu->P.GetValue();
    status["flag_N"] = (p & 0x80) != 0;
    status["flag_V"] = (p & 0x40) != 0;
    status["flag_B"] = (p & 0x10) != 0;
    status["flag_D"] = (p & 0x08) != 0;
    status["flag_I"] = (p & 0x04) != 0;
    status["flag_Z"] = (p & 0x02) != 0;
    status["flag_C"] = (p & 0x01) != 0;

    // Program Counter
    ss << std::setw(4) << cpu->PC.GetValue();
    status["PC"] = ss.str();
    ss.str("");

    // Stack Pointer (full address)
    ss << std::setw(4) << (STACK_ADDR | cpu->S.GetValue());
    status["SP"] = ss.str();
    ss.str("");

    // Registers
    ss << std::setw(2) << (int)cpu->A.GetValue();
    status["A"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)cpu->X.GetValue();
    status["X"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)cpu->Y.GetValue();
    status["Y"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)cpu->S.GetValue();
    status["S"] = ss.str();
    ss.str("");

    // MAPCTL register
    ss << std::setw(2) << (int)mem->MAPCTL;
    status["MAPCTL"] = ss.str();
    ss.str("");

    // Memory map visibility based on MAPCTL
    status["suzy_visible"] = !(mem->MAPCTL & 0x01);
    status["mikey_visible"] = !(mem->MAPCTL & 0x02);
    status["rom_visible"] = !(mem->MAPCTL & 0x04);
    status["vectors_visible"] = !(mem->MAPCTL & 0x08);

    // IRQ pending register
    ss << std::setw(2) << (int)mikey->irq_pending;
    status["IRQ_pending"] = ss.str();
    ss.str("");

    // IRQ mask register
    ss << std::setw(2) << (int)mikey->irq_mask;
    status["IRQ_mask"] = ss.str();
    ss.str("");

    // Individual timer/IRQ status (8 timers)
    json irqs = json::array();
    for (int i = 0; i < 8; i++)
    {
        json irq_info;
        irq_info["index"] = i;

        GLYNX_Mikey_Timer* timer = &mikey->timers[i];
        bool enabled = IS_SET_BIT(timer->control_a, 7);
        if (i == 4)
            enabled = (mikey->uart.tx_int_en || mikey->uart.rx_int_en);

        irq_info["enabled"] = enabled;
        irq_info["asserted"] = IS_SET_BIT(mikey->irq_pending, i);
        irq_info["masked"] = IS_SET_BIT(mikey->irq_mask, i);

        irqs.push_back(irq_info);
    }
    status["IRQs"] = irqs;

    // CPU IRQ line status
    status["IRQ_line_asserted"] = cpu->irq_asserted;

    // Last instruction ticks
    status["last_ticks"] = cpu->last_ticks;
    status["total_ticks"] = cpu->total_ticks;

    return status;
}

json DebugAdapter::GetMikeyRegisters(u16 address)
{
    Mikey* mikey = m_core->GetMikey();
    Mikey::Mikey_State* mikey_state = mikey->GetState();

    json registers = json::array();
    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    // Timer registers ($FD00-$FD1F)
    for (int t = 0; t < 8; t++)
    {
        u16 base = 0xFD00 + (t * 4);
        GLYNX_Mikey_Timer* timer = &mikey_state->timers[t];
        
        char name[16];
        snprintf(name, sizeof(name), "TIM%dBKUP", t);
        AddRegister(registers, ss, name, base, timer->backup, address);
        snprintf(name, sizeof(name), "TIM%dCTLA", t);
        AddRegister(registers, ss, name, base + 1, timer->control_a, address);
        snprintf(name, sizeof(name), "TIM%dCNT", t);
        AddRegister(registers, ss, name, base + 2, timer->counter, address);
        snprintf(name, sizeof(name), "TIM%dCTLB", t);
        AddRegister(registers, ss, name, base + 3, mikey->GetTimerStatus(timer->control_a, timer->control_b), address);
    }

    // Audio registers ($FD20-$FD3F)
    for (int c = 0; c < 4; c++)
    {
        u16 base = 0xFD20 + (c * 8);
        GLYNX_Mikey_Audio* audio = &mikey_state->audio[c];
        
        char name[16];
        snprintf(name, sizeof(name), "AUD%dVOL", c);
        AddRegister(registers, ss, name, base, audio->volume, address);
        snprintf(name, sizeof(name), "AUD%dSHFTFB", c);
        AddRegister(registers, ss, name, base + 1, audio->feedback, address);
        snprintf(name, sizeof(name), "AUD%dOUTVAL", c);
        AddRegister(registers, ss, name, base + 2, (u8)audio->output, address);
        snprintf(name, sizeof(name), "AUD%dL8SHFT", c);
        AddRegister(registers, ss, name, base + 3, audio->lfsr_low, address);
        snprintf(name, sizeof(name), "AUD%dTBACK", c);
        AddRegister(registers, ss, name, base + 4, audio->backup, address);
        snprintf(name, sizeof(name), "AUD%dCTL", c);
        AddRegister(registers, ss, name, base + 5, audio->control, address);
        snprintf(name, sizeof(name), "AUD%dCOUNT", c);
        AddRegister(registers, ss, name, base + 6, audio->counter, address);
        snprintf(name, sizeof(name), "AUD%dMISC", c);
        AddRegister(registers, ss, name, base + 7, mikey->GetTimerStatus(audio->control, audio->other), address);
    }

    // Attenuation registers ($FD40-$FD43)
    AddRegister(registers, ss, "ATTEN_A", MIKEY_ATTEN_A, mikey_state->ATTEN_A, address);
    AddRegister(registers, ss, "ATTEN_B", MIKEY_ATTEN_B, mikey_state->ATTEN_B, address);
    AddRegister(registers, ss, "ATTEN_C", MIKEY_ATTEN_C, mikey_state->ATTEN_C, address);
    AddRegister(registers, ss, "ATTEN_D", MIKEY_ATTEN_D, mikey_state->ATTEN_D, address);

    // Pan register ($FD44)
    AddRegister(registers, ss, "MPAN", MIKEY_MPAN, mikey_state->MPAN, address);

    // Stereo register ($FD50)
    AddRegister(registers, ss, "MSTEREO", MIKEY_MSTEREO, mikey_state->MSTEREO, address);

    // Interrupt registers ($FD80-$FD81)
    AddRegister(registers, ss, "INTRST", MIKEY_INTRST, mikey->Read<true>(MIKEY_INTRST), address);
    AddRegister(registers, ss, "INTSET", MIKEY_INTSET, mikey->Read<true>(MIKEY_INTSET), address);

    // Misc registers ($FD84-$FD86)
    AddRegister(registers, ss, "MAGRDY0", MIKEY_MAGRDY0, mikey->Read<true>(MIKEY_MAGRDY0), address);
    AddRegister(registers, ss, "MAGRDY1", MIKEY_MAGRDY1, mikey->Read<true>(MIKEY_MAGRDY1), address);
    AddRegister(registers, ss, "AUDIN", MIKEY_AUDIN, mikey->Read<true>(MIKEY_AUDIN), address);

    // System control ($FD87)
    AddRegister(registers, ss, "SYSCTL1", MIKEY_SYSCTL1, mikey_state->SYSCTL1, address);

    // Hardware revision ($FD88-$FD89)
    AddRegister(registers, ss, "MIKEYHREV", MIKEY_MIKEYHREV, mikey->Read<true>(MIKEY_MIKEYHREV), address);
    AddRegister(registers, ss, "MIKEYSREV", MIKEY_MIKEYSREV, mikey->Read<true>(MIKEY_MIKEYSREV), address);

    // I/O registers ($FD8A-$FD8B)
    AddRegister(registers, ss, "IODIR", MIKEY_IODIR, mikey_state->IODIR, address);
    AddRegister(registers, ss, "IODAT", MIKEY_IODAT, mikey_state->IODAT, address);

    // Serial registers ($FD8C-$FD8D)
    AddRegister(registers, ss, "SERCTL", MIKEY_SERCTL, mikey_state->SERCTL, address);
    AddRegister(registers, ss, "SERDAT", MIKEY_SERDAT, mikey_state->SERDAT, address);

    // Display/sleep registers ($FD90-$FD95)
    AddRegister(registers, ss, "SDONEACK", MIKEY_SDONEACK, mikey_state->SDONEACK, address);
    AddRegister(registers, ss, "CPUSLEEP", MIKEY_CPUSLEEP, mikey_state->CPUSLEEP, address);
    AddRegister(registers, ss, "DISPCTL", MIKEY_DISPCTL, mikey_state->DISPCTL, address);
    AddRegister(registers, ss, "PBKUP", MIKEY_PBKUP, mikey_state->PBKUP, address);
    AddRegister16(registers, ss, "DISPADR", MIKEY_DISPADRL, mikey_state->DISPADR.value, address);

    // Test registers ($FD9C-$FD9E)
    AddRegister(registers, ss, "MTEST0", MIKEY_MTEST0, mikey->Read<true>(MIKEY_MTEST0), address);
    AddRegister(registers, ss, "MTEST1", MIKEY_MTEST1, mikey->Read<true>(MIKEY_MTEST1), address);
    AddRegister(registers, ss, "MTEST2", MIKEY_MTEST2, mikey->Read<true>(MIKEY_MTEST2), address);

    // Color palette registers ($FDA0-$FDBF)
    for (int i = 0; i < 16; i++)
    {
        char name_g[16], name_br[16];
        snprintf(name_g, sizeof(name_g), "GREEN%X", i);
        snprintf(name_br, sizeof(name_br), "BLUERED%X", i);
        AddRegister(registers, ss, name_g, MIKEY_GREEN0 + i, mikey->Read<true>(MIKEY_GREEN0 + i), address);
        AddRegister(registers, ss, name_br, MIKEY_BLUERED0 + i, mikey->Read<true>(MIKEY_BLUERED0 + i), address);
    }

    if (address != 0xFFFF && registers.empty())
    {
        json result;
        result["error"] = "Invalid Mikey register address";
        return result;
    }

    json result;
    result["fields"] = json::array({"name", "address", "value"});
    result["registers"] = registers;

    return result;
}

json DebugAdapter::WriteMikeyRegister(u16 address, u8 value)
{
    json result;

    if (address < 0xFD00 || address > 0xFDFF)
    {
        result["error"] = "Invalid Mikey address (must be FD00-FDFF)";
        return result;
    }

    Mikey* mikey = m_core->GetMikey();
    mikey->Write<true>(address, value);

    result["success"] = true;
    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');
    ss << std::setw(4) << address;
    result["address"] = ss.str();
    ss.str("");
    ss << std::setw(2) << (int)value;
    result["value"] = ss.str();

    // If writing to color palette ($FDA0-$FDBF), include decoded color info
    if (address >= 0xFDA0 && address <= 0xFDBF)
    {
        int color_index = (address - 0xFDA0) / 2;
        
        u16 color_base = 0xFDA0 + (color_index * 2);
        u8 green = mikey->Read<true>(color_base) & 0x0F;
        u8 blue_red = mikey->Read<true>(color_base + 1);
        u8 blue = (blue_red >> 4) & 0x0F;
        u8 red = blue_red & 0x0F;
        
        result["color_index"] = color_index;
        ss << std::setw(1) << (int)green;
        result["green"] = ss.str();
        ss.str("");
        ss << std::setw(1) << (int)blue;
        result["blue"] = ss.str();
        ss.str("");
        ss << std::setw(1) << (int)red;
        result["red"] = ss.str();
    }

    return result;
}

json DebugAdapter::GetMikeyTimers(int timer)
{
    Mikey::Mikey_State* mikey_state = m_core->GetMikey()->GetState();
    
    if (timer < -1 || timer > 7)
    {
        json result;
        result["error"] = "Invalid timer index (must be 0-7, or -1 for all)";
        return result;
    }

    static const char* k_timer_names[8] = {
        "HBLANK TIMER", "TIMER 1", "VBLANK TIMER", "TIMER 3",
        "UART TIMER", "TIMER 5", "TIMER 6", "TIMER 7"
    };
    static const char* k_period_strs[8] = {
        "1 MHz (1us)", "500 KHz (2us)", "250 KHz (4us)", "125 KHz (8us)",
        "62.5 KHz (16us)", "31.25 KHz (32us)", "15.625 KHz (64us)", "N/A"
    };

    json timers = json::array();
    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    int start = (timer == -1) ? 0 : timer;
    int end = (timer == -1) ? 8 : timer + 1;

    for (int t = start; t < end; t++)
    {
        GLYNX_Mikey_Timer* timer_data = &mikey_state->timers[t];
        u8 period = (timer_data->control_a & 0x07);
        bool is_linked = (period == 7) && (k_mikey_timer_backward_links[t] != -1);
        bool enabled = IS_SET_BIT(timer_data->control_a, 3);
        bool reload = IS_SET_BIT(timer_data->control_a, 4);
        bool interrupt = IS_SET_BIT(timer_data->control_a, 7);
        bool reset_timer_done = IS_SET_BIT(timer_data->control_a, 6);
        bool timer_done = IS_SET_BIT(timer_data->control_b, 3);
        bool borrow_in = IS_SET_BIT(timer_data->control_b, 1);
        bool borrow_out = IS_SET_BIT(timer_data->control_b, 0);

        json timer_obj;
        timer_obj["index"] = t;
        timer_obj["name"] = k_timer_names[t];

        // Register addresses and values
        u16 base_addr = 0xFD00 + (t * 4);
        json registers = json::array();
        AddRegister(registers, ss, "backup", base_addr, timer_data->backup, 0xFFFF);
        AddRegister(registers, ss, "control_a", base_addr + 1, timer_data->control_a, 0xFFFF);
        AddRegister(registers, ss, "counter", base_addr + 2, timer_data->counter, 0xFFFF);
        u8 control_b = m_core->GetMikey()->GetTimerStatus(timer_data->control_a, timer_data->control_b);
        AddRegister(registers, ss, "control_b", base_addr + 3, control_b, 0xFFFF);
        timer_obj["registers"] = registers;

        // Status flags
        timer_obj["enabled"] = enabled;
        timer_obj["reload"] = reload;
        timer_obj["interrupt"] = (t != 4) ? interrupt : false;
        timer_obj["interrupt_available"] = (t != 4);
        timer_obj["reset_done"] = reset_timer_done;
        timer_obj["frequency"] = k_period_strs[period];
        timer_obj["period_value"] = period;
        
        if (is_linked)
        {
            int link = k_mikey_timer_backward_links[t];
            timer_obj["linked"] = true;
            if (link < 8)
            {
                timer_obj["linked_to_type"] = "timer";
                timer_obj["linked_to_index"] = link;
            }
            else
            {
                timer_obj["linked_to_type"] = "audio";
                timer_obj["linked_to_index"] = link - 8;
            }
        }
        else
        {
            timer_obj["linked"] = false;
        }

        timer_obj["timer_done"] = timer_done;
        timer_obj["borrow_in"] = borrow_in;
        timer_obj["borrow_out"] = borrow_out;

        timers.push_back(timer_obj);
    }

    json result;
    if (timer == -1)
    {
        result["fields"] = json::array({"name", "address", "value"});
        result["timers"] = timers;
    }
    else
    {
        result = timers[0];
        result["fields"] = json::array({"name", "address", "value"});
    }

    return result;
}

json DebugAdapter::GetMikeyAudio(int channel)
{
    Mikey::Mikey_State* mikey_state = m_core->GetMikey()->GetState();
    
    if (channel < -1 || channel > 3)
    {
        json result;
        result["error"] = "Invalid channel index (must be 0-3, or -1 for all)";
        return result;
    }

    static const char* k_period_strs[8] = {
        "1 MHz (1us)", "500 KHz (2us)", "250 KHz (4us)", "125 KHz (8us)",
        "62.5 KHz (16us)", "31.25 KHz (32us)", "15.625 KHz (64us)", "N/A"
    };

    json channels = json::array();
    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    int start = (channel == -1) ? 0 : channel;
    int end = (channel == -1) ? 4 : channel + 1;

    for (int c = start; c < end; c++)
    {
        GLYNX_Mikey_Audio* channel_data = &mikey_state->audio[c];
        u8 period = (channel_data->control & 0x07);
        bool is_linked = (period == 7);
        bool enabled = IS_SET_BIT(channel_data->control, 3);
        bool reload = IS_SET_BIT(channel_data->control, 4);
        bool integrate = IS_SET_BIT(channel_data->control, 5);
        bool reset_timer_done = IS_SET_BIT(channel_data->control, 6);
        bool timer_done = IS_SET_BIT(channel_data->other, 3);
        bool borrow_in = IS_SET_BIT(channel_data->other, 1);
        bool borrow_out = IS_SET_BIT(channel_data->other, 0);
        u8 mstereo = mikey_state->MSTEREO;
        u8 mpan = mikey_state->MPAN;
        u8 ch_atten = (&mikey_state->ATTEN_A)[c];

        json channel_obj;
        channel_obj["index"] = c;

        // Register addresses and values
        u16 base_addr = 0xFD20 + (c * 8);
        json registers = json::array();
        AddRegister(registers, ss, "volume", base_addr, channel_data->volume, 0xFFFF);
        AddRegister(registers, ss, "feedback", base_addr + 1, channel_data->feedback, 0xFFFF);
        AddRegister(registers, ss, "output", base_addr + 2, (u8)channel_data->output, 0xFFFF);
        AddRegister(registers, ss, "lfsr_low", base_addr + 3, channel_data->lfsr_low, 0xFFFF);
        AddRegister(registers, ss, "backup", base_addr + 4, channel_data->backup, 0xFFFF);
        AddRegister(registers, ss, "control", base_addr + 5, channel_data->control, 0xFFFF);
        AddRegister(registers, ss, "counter", base_addr + 6, channel_data->counter, 0xFFFF);
        u8 other = m_core->GetMikey()->GetTimerStatus(channel_data->control, channel_data->other);
        AddRegister(registers, ss, "other", base_addr + 7, other, 0xFFFF);
        AddRegister(registers, ss, "atten", 0xFD40 + c, ch_atten, 0xFFFF);
        channel_obj["registers"] = registers;

        // Status flags
        channel_obj["enabled"] = enabled;
        channel_obj["reload"] = reload;
        channel_obj["integrate"] = integrate;
        channel_obj["reset_done"] = reset_timer_done;
        channel_obj["frequency"] = k_period_strs[period];
        channel_obj["period_value"] = period;
        
        if (is_linked)
        {
            int link = k_mikey_audio_backward_links[c];
            channel_obj["linked"] = true;
            if (link < 0)
            {
                channel_obj["linked_to_type"] = "timer";
                channel_obj["linked_to_index"] = 7;
            }
            else
            {
                channel_obj["linked_to_type"] = "audio";
                channel_obj["linked_to_index"] = link;
            }
        }
        else
        {
            channel_obj["linked"] = false;
        }

        channel_obj["timer_done"] = timer_done;
        channel_obj["borrow_in"] = borrow_in;
        channel_obj["borrow_out"] = borrow_out;

        // Stereo and pan info
        bool left_enabled = IS_NOT_SET_BIT(mstereo, 4 + c);
        bool left_att_en = IS_SET_BIT(mpan, 4 + c);
        u8 left_vol = (ch_atten >> 4) & 0xF;

        channel_obj["left_enabled"] = left_enabled;
        channel_obj["left_attenuation_enabled"] = left_att_en;
        channel_obj["left_volume"] = left_vol;

        bool right_enabled = IS_NOT_SET_BIT(mstereo, c);
        bool right_att_en = IS_SET_BIT(mpan, c);
        u8 right_vol = ch_atten & 0xF;

        channel_obj["right_enabled"] = right_enabled;
        channel_obj["right_attenuation_enabled"] = right_att_en;
        channel_obj["right_volume"] = right_vol;

        channels.push_back(channel_obj);
    }

    // Add stereo control registers
    json stereo;
    ss << std::setw(2) << (int)mikey_state->MSTEREO;
    stereo["mstereo"] = ss.str();
    ss.str("");
    ss << std::setw(2) << (int)mikey_state->MPAN;
    stereo["mpan"] = ss.str();

    json result;
    if (channel == -1)
    {
        result["fields"] = json::array({"name", "address", "value"});
        result["channels"] = channels;
        result["stereo"] = stereo;
    }
    else
    {
        result = channels[0];
        result["fields"] = json::array({"name", "address", "value"});
        result["stereo"] = stereo;
    }

    return result;
}

json DebugAdapter::GetSuzyRegisters(u16 address)
{
    Suzy* suzy = m_core->GetSuzy();
    Suzy::Suzy_State* suzy_state = suzy->GetState();
    Input* input = m_core->GetInput();
    u8 joystick = input->ReadJoystick();
    u8 switches = input->ReadSwitches();
    u8 sprsys = suzy->Read<true>(SUZY_SPRSYS);

    json registers = json::array();
    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    // 16-bit sprite registers ($FC00-$FC2F)
    AddRegister16(registers, ss, "TMPADR", SUZY_TMPADRL, suzy_state->TMPADR.value, address);
    AddRegister16(registers, ss, "TILTACUM", SUZY_TILTACUML, suzy_state->TILTACUM.value, address);
    AddRegister16(registers, ss, "HOFF", SUZY_HOFFL, suzy_state->HOFF.value, address);
    AddRegister16(registers, ss, "VOFF", SUZY_VOFFL, suzy_state->VOFF.value, address);
    AddRegister16(registers, ss, "VIDBAS", SUZY_VIDBASL, suzy_state->VIDBAS.value, address);
    AddRegister16(registers, ss, "COLLBAS", SUZY_COLLBASL, suzy_state->COLLBAS.value, address);
    AddRegister16(registers, ss, "VIDADR", SUZY_VIDADRL, suzy_state->VIDADR.value, address);
    AddRegister16(registers, ss, "COLLADR", SUZY_COLLADRL, suzy_state->COLLADR.value, address);
    AddRegister16(registers, ss, "SCBNEXT", SUZY_SCBNEXTL, suzy_state->SCBNEXT.value, address);
    AddRegister16(registers, ss, "SPRDLINE", SUZY_SPRDLINEL, suzy_state->SPRDLINE.value, address);
    AddRegister16(registers, ss, "HPOSSTRT", SUZY_HPOSSTRTL, suzy_state->HPOSSTRT.value, address);
    AddRegister16(registers, ss, "VPOSSTRT", SUZY_VPOSSTRTL, suzy_state->VPOSSTRT.value, address);
    AddRegister16(registers, ss, "SPRHSIZ", SUZY_SPRHSIZL, suzy_state->SPRHSIZ.value, address);
    AddRegister16(registers, ss, "SPRVSIZ", SUZY_SPRVSIZL, suzy_state->SPRVSIZ.value, address);
    AddRegister16(registers, ss, "STRETCH", SUZY_STRETCHL, suzy_state->STRETCH.value, address);
    AddRegister16(registers, ss, "TILT", SUZY_TILTL, suzy_state->TILT.value, address);
    AddRegister16(registers, ss, "SPRDOFF", SUZY_SPRDOFFL, suzy_state->SPRDOFF.value, address);
    AddRegister16(registers, ss, "SPRVPOS", SUZY_SPRVPOSL, suzy_state->SPRVPOS.value, address);
    AddRegister16(registers, ss, "COLLOFF", SUZY_COLLOFFL, suzy_state->COLLOFF.value, address);
    AddRegister16(registers, ss, "VSIZACUM", SUZY_VSIZACUML, suzy_state->VSIZACUM.value, address);
    AddRegister16(registers, ss, "HSIZOFF", SUZY_HSIZOFFL, suzy_state->HSIZOFF.value, address);
    AddRegister16(registers, ss, "VSIZOFF", SUZY_VSIZOFFL, suzy_state->VSIZOFF.value, address);
    AddRegister16(registers, ss, "SCBADR", SUZY_SCBADRL, suzy_state->SCBADR.value, address);
    AddRegister16(registers, ss, "PROCADR", SUZY_PROCADRL, suzy_state->PROCADR.value, address);

    // Math registers ($FC52-$FC57, $FC60-$FC63, $FC6C-$FC6F)
    AddRegister(registers, ss, "MATHD", SUZY_MATHD, suzy->Read<true>(SUZY_MATHD), address);
    AddRegister(registers, ss, "MATHC", SUZY_MATHC, suzy->Read<true>(SUZY_MATHC), address);
    AddRegister(registers, ss, "MATHB", SUZY_MATHB, suzy->Read<true>(SUZY_MATHB), address);
    AddRegister(registers, ss, "MATHA", SUZY_MATHA, suzy->Read<true>(SUZY_MATHA), address);
    AddRegister(registers, ss, "MATHP", SUZY_MATHP, suzy->Read<true>(SUZY_MATHP), address);
    AddRegister(registers, ss, "MATHN", SUZY_MATHN, suzy->Read<true>(SUZY_MATHN), address);
    AddRegister(registers, ss, "MATHH", SUZY_MATHH, suzy->Read<true>(SUZY_MATHH), address);
    AddRegister(registers, ss, "MATHG", SUZY_MATHG, suzy->Read<true>(SUZY_MATHG), address);
    AddRegister(registers, ss, "MATHF", SUZY_MATHF, suzy->Read<true>(SUZY_MATHF), address);
    AddRegister(registers, ss, "MATHE", SUZY_MATHE, suzy->Read<true>(SUZY_MATHE), address);
    AddRegister(registers, ss, "MATHM", SUZY_MATHM, suzy->Read<true>(SUZY_MATHM), address);
    AddRegister(registers, ss, "MATHL", SUZY_MATHL, suzy->Read<true>(SUZY_MATHL), address);
    AddRegister(registers, ss, "MATHK", SUZY_MATHK, suzy->Read<true>(SUZY_MATHK), address);
    AddRegister(registers, ss, "MATHJ", SUZY_MATHJ, suzy->Read<true>(SUZY_MATHJ), address);

    // Sprite control registers ($FC80-$FC83)
    AddRegister(registers, ss, "SPRCTL0", SUZY_SPRCTL0, suzy_state->SPRCTL0, address);
    AddRegister(registers, ss, "SPRCTL1", SUZY_SPRCTL1, suzy_state->SPRCTL1, address);
    AddRegister(registers, ss, "SPRCOLL", SUZY_SPRCOLL, suzy_state->SPRCOLL, address);
    AddRegister(registers, ss, "SPRINIT", SUZY_SPRINIT, suzy_state->SPRINIT, address);

    // Hardware revision ($FC88-$FC89)
    AddRegister(registers, ss, "SUZYHREV", SUZY_SUZYHREV, suzy->Read<true>(SUZY_SUZYHREV), address);
    AddRegister(registers, ss, "SUZYSREV", SUZY_SUZYSREV, suzy->Read<true>(SUZY_SUZYSREV), address);

    // Sprite engine control ($FC90-$FC92)
    AddRegister(registers, ss, "SUZYBUSEN", SUZY_SUZYBUSEN, suzy_state->SUZYBUSEN, address);
    AddRegister(registers, ss, "SPRGO", SUZY_SPRGO, suzy_state->SPRGO, address);
    AddRegister(registers, ss, "SPRSYS", SUZY_SPRSYS, sprsys, address);

    // Input registers ($FCB0-$FCB3)
    AddRegister(registers, ss, "JOYSTICK", SUZY_JOYSTICK, joystick, address);
    AddRegister(registers, ss, "SWITCHES", SUZY_SWITCHES, switches, address);
    AddRegister(registers, ss, "RCART0", SUZY_RCART0, suzy->Read<true>(SUZY_RCART0), address);
    AddRegister(registers, ss, "RCART1", SUZY_RCART1, suzy->Read<true>(SUZY_RCART1), address);

    // Misc registers ($FCC0-$FCC4)
    AddRegister(registers, ss, "LEDS", SUZY_LEDS, suzy->Read<true>(SUZY_LEDS), address);
    AddRegister(registers, ss, "PPORTSTAT", SUZY_PPORTSTAT, suzy->Read<true>(SUZY_PPORTSTAT), address);
    AddRegister(registers, ss, "PPORTDATA", SUZY_PPORTDATA, suzy->Read<true>(SUZY_PPORTDATA), address);
    AddRegister(registers, ss, "HOWIE", SUZY_HOWIE, suzy->Read<true>(SUZY_HOWIE), address);

    if (address != 0xFFFF && registers.empty())
    {
        json result;
        result["error"] = "Invalid Suzy register address";
        return result;
    }

    json result;
    result["fields"] = json::array({"name", "address", "value"});
    result["registers"] = registers;

    return result;
}

json DebugAdapter::WriteSuzyRegister(u16 address, u8 value)
{
    json result;

    if (address < 0xFC00 || address > 0xFCFF)
    {
        result["error"] = "Invalid Suzy address (must be FC00-FCFF)";
        return result;
    }

    Suzy* suzy = m_core->GetSuzy();
    suzy->Write<true>(address, value);

    result["success"] = true;
    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');
    ss << std::setw(4) << address;
    result["address"] = ss.str();
    ss.str("");
    ss << std::setw(2) << (int)value;
    result["value"] = ss.str();

    return result;
}

json DebugAdapter::GetUARTStatus()
{
    Mikey* mikey = m_core->GetMikey();
    Mikey::Mikey_State* mikey_state = mikey->GetState();

    json status;
    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    status["baud_rate"] = GLYNX_MASTER_CLOCK / mikey->GetUartBitCycles();

    // Register values
    json registers;
    ss << std::setw(2) << (int)mikey_state->SERCTL;
    registers["SERCTL"] = ss.str();
    ss.str("");
    ss << std::setw(2) << (int)mikey_state->SERDAT;
    registers["SERDAT"] = ss.str();
    ss.str("");
    status["registers"] = registers;

    // IRQ status
    bool irq_enabled = (mikey_state->uart.tx_int_en || mikey_state->uart.rx_int_en);
    bool irq_asserted = IS_SET_BIT(mikey_state->irq_pending, 4);
    status["irq_enabled"] = irq_enabled;
    status["irq_asserted"] = irq_asserted;

    // Control flags
    json control;
    control["tx_irq_enabled"] = mikey_state->uart.tx_int_en;
    control["rx_irq_enabled"] = mikey_state->uart.rx_int_en;
    control["parity_enabled"] = mikey_state->uart.par_en;
    control["tx_open"] = mikey_state->uart.tx_open;
    control["tx_break"] = mikey_state->uart.tx_brk;
    control["parity_even"] = mikey_state->uart.par_even;
    status["control"] = control;

    // Status flags
    json flags;
    flags["tx_ready"] = mikey_state->uart.tx_ready;
    flags["rx_ready"] = mikey_state->uart.rx_ready;
    flags["tx_empty"] = mikey_state->uart.tx_empty;
    flags["parity_error"] = mikey_state->uart.par_err;
    flags["overrun_error"] = mikey_state->uart.ovr_err;
    flags["framing_error"] = mikey_state->uart.fram_err;
    flags["rx_break"] = mikey_state->uart.rx_break;
    flags["parity_bit"] = mikey_state->uart.par_bit;
    status["status"] = flags;

    // Data registers
    json data;
    ss << std::setw(2) << (int)mikey_state->uart.tx_hold_data;
    data["tx_holding"] = ss.str();
    ss.str("");
    ss << std::setw(2) << (int)mikey_state->uart.tx_data;
    data["tx_data"] = ss.str();
    ss.str("");
    ss << std::setw(2) << (int)mikey_state->uart.rx_data;
    data["rx_data"] = ss.str();
    ss.str("");
    data["tx_bit_index"] = mikey_state->uart.tx_bit_index;
    status["data"] = data;

    ComLynxStatus comlynx = emu_comlynx_get_status();
    json network;
    network["transport"] = "shared_memory";
    network["session"] = comlynx.session;
    network["local_peer_id"] = comlynx.local_peer_id;
    network["peer_count"] = comlynx.peer_count;
    network["frames_published"] = comlynx.frames_published;
    network["line_samples"] = comlynx.line_samples;
    network["low_samples"] = comlynx.low_samples;
    network["barrier_waits"] = comlynx.barrier_waits;
    network["barrier_wait_us"] = comlynx.barrier_wait_us;
    network["barrier_wait_max_us"] = comlynx.barrier_wait_max_us;
    network["barrier_wait_over_1ms"] = comlynx.barrier_wait_over_1ms;
    network["barrier_wait_over_10ms"] = comlynx.barrier_wait_over_10ms;
    network["barrier_wait_over_50ms"] = comlynx.barrier_wait_over_50ms;
    network["sync_gap_max_us"] = comlynx.sync_gap_max_us;
    network["sync_gap_over_50ms"] = comlynx.sync_gap_over_50ms;
    network["peer_detaches"] = comlynx.peer_detaches;
    network["peer_detach_max_age_us"] = comlynx.peer_detach_max_age_us;
    network["reattachments"] = comlynx.reattachments;
    network["pacing_peer"] = comlynx.pacing_peer;
    status["comlynx"] = network;

    return status;
}

json DebugAdapter::ResetComLynxMetrics()
{
    emu_comlynx_reset_metrics();
    return {{"success", true}};
}

static const char* get_eeprom_type_name(GLYNX_EEPROM type)
{
    s32 base_type = type & 0x0F;

    switch (base_type)
    {
        case GLYNX_EEPROM_93C46:
            return "93C46";
        case GLYNX_EEPROM_93C56:
            return "93C56";
        case GLYNX_EEPROM_93C66:
            return "93C66";
        case GLYNX_EEPROM_93C76:
            return "93C76";
        case GLYNX_EEPROM_93C86:
            return "93C86";
        default:
            return "Unknown";
    }
}

json DebugAdapter::GetCartStatus()
{
    Media* media = m_core->GetMedia();
    bool ready = media->IsReady();

    json result;
    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    result["ready"] = ready;

    // Address generation
    json address_gen;
    if (ready)
    {
        ss << std::setw(2) << (int)media->GetAddressShift();
        address_gen["addr_shift"] = ss.str();
        ss.str("");

        ss << std::setw(3) << media->GetCounterValue();
        address_gen["page_offset"] = ss.str();
        ss.str("");
        address_gen["page_offset_decimal"] = (int)media->GetCounterValue();

        address_gen["strobe"] = media->GetShiftRegisterStrobe();
        address_gen["shift_bit"] = media->GetShiftRegisterBit();
    }
    if (ready)
        result["address_generation"] = address_gen;

    json banks = json::array();
    for (int bank = 0; bank < Media::CART_BANK_COUNT; bank++)
    {
        if (cart_bank_available(media, bank))
            banks.push_back(make_cart_bank_json(media, bank, ss));
    }
    if (!banks.empty())
        result["banks"] = banks;

    // AUDIN
    json audin;
    if (ready)
    {
        audin["active"] = media->GetAudin();
        if (media->GetAudin())
        {
            audin["value"] = media->GetAudinValue();
        }
    }
    if (ready)
        result["audin"] = audin;

    return result;
}

json DebugAdapter::GetEepromStatus()
{
    Media* media = m_core->GetMedia();
    Mikey* mikey = m_core->GetMikey();
    EEPROM* eeprom = media->GetEEPROMInstance();
    Mikey::Mikey_State* mikey_state = mikey->GetState();

    json result;
    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    bool available = eeprom->IsAvailable();
    result["available"] = available;

    // Info
    json info;
    if (available)
    {
        GLYNX_EEPROM type = eeprom->GetType();
        info["type"] = get_eeprom_type_name(type);
        info["size_bytes"] = eeprom->GetSize();
        info["mode"] = (type & GLYNX_EEPROM_8BIT) ? "8-bit" : "16-bit";
    }
    if (available)
        result["info"] = info;

    // State
    json state;
    if (available)
    {
        state["dirty"] = eeprom->IsDirty();
        state["output_bit"] = eeprom->OutputBit();
    }
    if (available)
        result["state"] = state;

    // IO Pins
    json io_pins;
    u8 iodir = mikey_state->IODIR;
    u8 iodat = mikey_state->IODAT;
    u8 iodat_read = mikey->Read<true>(MIKEY_IODAT);

    ss << std::setw(2) << (int)iodir;
    io_pins["IODIR"] = ss.str();
    ss.str("");

    ss << std::setw(2) << (int)iodat_read;
    io_pins["IODAT"] = ss.str();
    ss.str("");

    // CS on bit 2, CLK on bit 1, DI on bit 0
    bool cs = IS_SET_BIT(iodat, 2) && IS_SET_BIT(iodir, 2);
    bool clk = IS_SET_BIT(iodat, 1);
    bool di = IS_SET_BIT(iodat, 0);

    io_pins["CS"] = cs;
    io_pins["CLK"] = clk;
    io_pins["DI"] = di;

    result["io_pins"] = io_pins;

    return result;
}

json DebugAdapter::GetScreenshot()
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    // Get runtime info for screen dimensions
    GLYNX_Runtime_Info runtime;
    m_core->GetRuntimeInfo(runtime);

    // Get PNG screenshot from emu
    unsigned char* png_buffer = NULL;
    int png_size = emu_get_screenshot_png(&png_buffer);

    if (png_size == 0 || !png_buffer)
    {
        result["error"] = "Failed to capture screenshot";
        return result;
    }

    // Encode PNG data to base64
    std::string base64_png = base64_encode(png_buffer, png_size);

    // Free the buffer allocated by stbi_write_png_to_mem (uses malloc internally)
    free(png_buffer);

    result["__mcp_image"] = true;
    result["data"] = base64_png;
    result["mimeType"] = "image/png";
    result["width"] = runtime.screen_width;
    result["height"] = runtime.screen_height;

    return result;
}

static const char* const k_video_recording_ratios[] = { "screen", "square", "4:3", "16:9", "16:10" };
static const char* const k_video_recording_qualities[] = { "low", "medium", "high", "lossless", "lossless_compressed" };
static const int k_video_recording_ratio_count = sizeof(k_video_recording_ratios) / sizeof(k_video_recording_ratios[0]);
static const int k_video_recording_quality_count = sizeof(k_video_recording_qualities) / sizeof(k_video_recording_qualities[0]);

static int find_video_recording_option(const std::string& value, const char* const* options, int count)
{
    for (int i = 0; i < count; i++)
    {
        if (value == options[i])
            return i;
    }
    return -1;
}

json DebugAdapter::StartVideoRecording(const std::string& file_path, int scale, const std::string& aspect_ratio, const std::string& quality)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        Log("[MCP] StartVideoRecording failed: No media loaded");
        return result;
    }

    if (emu_is_video_recording())
    {
        result["error"] = "Video recording is already active";
        return result;
    }

    int ratio = aspect_ratio.empty() ? config_video.recording_ratio : find_video_recording_option(aspect_ratio, k_video_recording_ratios, k_video_recording_ratio_count);
    int quality_index = quality.empty() ? config_video.recording_quality : find_video_recording_option(quality, k_video_recording_qualities, k_video_recording_quality_count);

    if ((scale != 0) && ((scale < 1) || (scale > 20)))
    {
        result["error"] = "Invalid scale";
        return result;
    }

    if ((ratio < 0) || (quality_index < 0))
    {
        result["error"] = "Invalid aspect ratio or quality";
        return result;
    }

    if (scale != 0)
        config_video.recording_scale = scale;
    config_video.recording_ratio = ratio;
    config_video.recording_quality = quality_index;

    if (!gui_action_start_video_recording(file_path.empty() ? NULL : file_path.c_str()))
    {
        result["error"] = "Failed to start video recording";
        Log("[MCP] StartVideoRecording failed: %s", file_path.c_str());
        return result;
    }

    result["success"] = true;
    result["file_path"] = video_recorder_get_file_path();
    result["scale"] = config_video.recording_scale;
    result["aspect_ratio"] = k_video_recording_ratios[config_video.recording_ratio];
    result["quality"] = k_video_recording_qualities[config_video.recording_quality];

    return result;
}

json DebugAdapter::StopVideoRecording()
{
    json result;

    if (!gui_action_stop_video_recording())
    {
        const char* error = video_recorder_get_error();
        result["error"] = error ? error : "Video recording is not active";
        return result;
    }

    result["success"] = true;
    result["file_path"] = video_recorder_get_file_path();
    result["frames"] = video_recorder_get_frame_count();

    return result;
}

json DebugAdapter::GetFrameBuffer(const std::string& buffer_type)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    int buffer_index = 0;
    std::string buffer_name;

    if (buffer_type == "vidbas")
    {
        buffer_index = 0;
        buffer_name = "VIDBAS (Suzy)";
    }
    else if (buffer_type == "dispadr")
    {
        buffer_index = 1;
        buffer_name = "DISPADR (Mikey)";
    }
    else
    {
        result["error"] = "Invalid buffer type. Use 'vidbas' or 'dispadr'";
        return result;
    }

    // Get PNG frame buffer from emu
    unsigned char* png_buffer = NULL;
    int png_size = emu_get_framebuffer_png(buffer_index, &png_buffer);

    if (png_size == 0 || !png_buffer)
    {
        result["error"] = "Failed to capture frame buffer";
        return result;
    }

    // Encode PNG data to base64
    std::string base64_png = base64_encode(png_buffer, png_size);

    // Free the buffer allocated by stbi_write_png_to_mem (uses malloc internally)
    free(png_buffer);

    result["__mcp_image"] = true;
    result["data"] = base64_png;
    result["mimeType"] = "image/png";
    result["width"] = GLYNX_SCREEN_WIDTH;
    result["height"] = GLYNX_SCREEN_HEIGHT;
    result["buffer"] = buffer_name;

    return result;
}

json DebugAdapter::GetSprite(int index, const std::string& format, bool checkerboard)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    emu_debug_refresh_sprites();

    if (emu_debug_scb_count == 0)
    {
        result["error"] = "No sprites drawn in the last frame. Run or step to another frame";
        return result;
    }

    if (index < 0 || index >= emu_debug_scb_count)
    {
        result["error"] = "Invalid sprite index";
        return result;
    }

    GLYNX_Debug_SCB_Info& info = emu_debug_scb_info[index];
    int width = emu_debug_sprite_widths[index];
    int height = emu_debug_sprite_heights[index];

    if (format == "info")
    {
        std::ostringstream ss;
        ss << std::hex << std::uppercase << std::setfill('0');

        result["scb_index"] = index;
        ss << std::setw(4) << info.scb_address;
        result["scb_address"] = ss.str(); ss.str("");
        ss << std::setw(4) << info.scb_next;
        result["scb_next"] = ss.str(); ss.str("");
        ss << std::setw(2) << (int)info.sprctl0;
        result["sprctl0"] = ss.str(); ss.str("");
        ss << std::setw(2) << (int)info.sprctl1;
        result["sprctl1"] = ss.str(); ss.str("");
        ss << std::setw(2) << (int)info.sprcoll;
        result["sprcoll"] = ss.str(); ss.str("");
        result["hpos"] = info.hpos;
        result["vpos"] = info.vpos;
        result["width"] = width;
        result["height"] = height;
        result["bpp"] = info.bpp;
        result["type"] = info.type;
        result["h_flip"] = info.h_flip;
        result["v_flip"] = info.v_flip;
        result["literal_only"] = info.literal_only;
        result["reload_depth"] = info.reload_depth;
        result["reload_palette"] = info.reload_palette;
        ss << std::setw(4) << info.sprdline;
        result["sprdline"] = ss.str(); ss.str("");
        ss << std::setw(4) << info.sprhsiz;
        result["sprhsiz"] = ss.str(); ss.str("");
        ss << std::setw(4) << info.sprvsiz;
        result["sprvsiz"] = ss.str(); ss.str("");
        ss << std::setw(4) << info.stretch;
        result["stretch"] = ss.str(); ss.str("");
        ss << std::setw(4) << info.tilt;
        result["tilt"] = ss.str(); ss.str("");
        result["collision_id"] = info.sprcoll & 0x0F;
        result["collision_disabled"] = IS_SET_BIT(info.sprcoll, 5);
        result["skipped"] = info.skipped;
        result["status"] = scb_status_name(info.status);
        result["bbox_x"] = info.bbox_x;
        result["bbox_y"] = info.bbox_y;
        result["hoff"] = info.hoff;
        result["voff"] = info.voff;

        // Include pen_map
        json pen = json::array();
        for (int i = 0; i < 16; i++)
            pen.push_back(info.pen_map[i]);
        result["pen_map"] = pen;

        return result;
    }

    // format == "image"
    if (width <= 0 || height <= 0)
    {
        result["error"] = "Sprite has no rendered data";
        return result;
    }

    unsigned char* png_buffer = NULL;
    int png_size = emu_get_sprite_png(index, checkerboard, &png_buffer);

    if (png_size == 0 || !png_buffer)
    {
        result["error"] = "Failed to capture sprite";
        return result;
    }

    std::string base64_png = base64_encode(png_buffer, png_size);
    free(png_buffer);

    result["__mcp_image"] = true;
    result["data"] = base64_png;
    result["mimeType"] = "image/png";
    result["width"] = width;
    result["height"] = height;

    return result;
}

json DebugAdapter::StartLoadMedia(const std::string& file_path)
{
    json result;

    if (file_path.empty())
    {
        result["error"] = "File path is required";
        Log("[MCP] LoadMedia failed: File path is required");
        return result;
    }

    if (!gui_load_rom(file_path.c_str(), NULL, gui_RomLoadNoAutoState))
    {
        result["error"] = "Another media load is already in progress";
        Log("[MCP] LoadMedia failed: load already in progress");
        return result;
    }

    result["file_path"] = file_path;

    return result;
}

bool DebugAdapter::IsMediaLoading() const
{
    return gui_is_rom_loading() && emu_is_rom_loading();
}

json DebugAdapter::FinishLoadMedia(const std::string& file_path)
{
    json result;

    if (gui_is_rom_loading() && !gui_finish_loading_rom())
    {
        result["error"] = "Failed to load media file";
        Log("[MCP] LoadMedia failed: %s", file_path.c_str());
        return result;
    }

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "Failed to load media file";
        Log("[MCP] LoadMedia failed: %s", file_path.c_str());
        return result;
    }

    result["success"] = true;
    result["file_path"] = file_path;
    result["rom_name"] = m_core->GetMedia()->GetFileName();
    result["softpatch_applied"] = m_core->GetMedia()->IsSoftpatchApplied();
    if (m_core->GetMedia()->IsSoftpatchApplied())
        result["softpatch_path"] = m_core->GetMedia()->GetSoftpatchPath();

    Media::GLYNX_Media_Type type = m_core->GetMedia()->GetType();
    switch (type)
    {
        case Media::MEDIA_HOMEBREW:
            result["media_type"] = "Homebrew";
            break;
        case Media::MEDIA_EPYX_HEADERLESS:
            result["media_type"] = "Epyx Headerless";
            break;
        default:
            result["media_type"] = "Lynx";
            break;
    }

    return result;
}

json DebugAdapter::LoadBios(const std::string& file_path)
{
    json result;

    if (file_path.empty())
    {
        result["error"] = "File path is required";
        Log("[MCP] LoadBios failed: File path is required");
        return result;
    }

    GLYNX_Bios_State bios_result = emu_load_bios(file_path.c_str());

    if (bios_result == BIOS_LOAD_FILE_ERROR)
    {
        result["error"] = "Failed to load BIOS file: file not found";
        Log("[MCP] LoadBios failed: file not found: %s", file_path.c_str());
        return result;
    }
    else if (bios_result == BIOS_LOAD_INVALID_SIZE)
    {
        result["error"] = "Failed to load BIOS file: must be exactly 512 bytes";
        Log("[MCP] LoadBios failed: invalid size: %s", file_path.c_str());
        return result;
    }

    result["success"] = true;
    result["file_path"] = file_path;

    if (bios_result == BIOS_LOAD_INVALID_CRC)
    {
        result["valid_crc"] = false;
        result["warning"] = "CRC does not match original BIOS. Expected md5: fcd403db69f54290b51035d82f835e7b";
    }
    else
        result["valid_crc"] = true;

    return result;
}

json DebugAdapter::LoadSymbols(const std::string& file_path)
{
    json result;

    if (file_path.empty())
    {
        result["error"] = "File path is required";
        Log("[MCP] LoadSymbols failed: File path is required");
        return result;
    }

    gui_debug_load_symbols_file(file_path.c_str());

    result["success"] = true;
    result["file_path"] = file_path;

    return result;
}

json DebugAdapter::ListSaveStateSlots()
{
    json result;
    json slots = json::array();
    json empty_slots = json::array();

    update_savestates_data();

    for (int i = 0; i < 5; i++)
    {
        json slot;
        slot["slot"] = i + 1;

        if (emu_savestates[i].rom_name[0] != 0)
        {
            slot["rom_name"] = emu_savestates[i].rom_name;
            slot["timestamp"] = emu_savestates[i].timestamp;
            slot["version"] = emu_savestates[i].version;
            slot["valid"] = (emu_savestates[i].version == GLYNX_SAVESTATE_VERSION);
            slot["has_screenshot"] = IsValidPointer(emu_savestates_screenshots[i].data);

            if (emu_savestates[i].emu_build[0] != 0)
                slot["emu_build"] = emu_savestates[i].emu_build;

            slots.push_back(slot);
        }
        else
        {
            empty_slots.push_back(i + 1);
        }
    }

    result["current_slot"] = config_emulator.save_slot + 1;
    result["empty_slots"] = empty_slots;
    result["slots"] = slots;

    return result;
}

json DebugAdapter::SelectSaveStateSlot(int slot)
{
    json result;

    if (slot < 1 || slot > 5)
    {
        result["error"] = "Invalid slot number (must be 1-5)";
        Log("[MCP] SelectSaveStateSlot failed: Invalid slot %d", slot);
        return result;
    }

    config_emulator.save_slot = slot - 1;

    result["success"] = true;
    result["slot"] = slot;

    return result;
}

json DebugAdapter::SaveState()
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        Log("[MCP] SaveState failed: No media loaded");
        return result;
    }

    int slot = config_emulator.save_slot + 1;
    emu_save_state_slot(slot);

    result["success"] = true;
    result["slot"] = slot;
    result["rom_name"] = m_core->GetMedia()->GetFileName();

    return result;
}

json DebugAdapter::LoadState()
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        Log("[MCP] LoadState failed: No media loaded");
        return result;
    }

    int slot = config_emulator.save_slot + 1;

    update_savestates_data();

    if (emu_savestates[config_emulator.save_slot].rom_name[0] == 0)
    {
        result["error"] = "Save state slot is empty";
        Log("[MCP] LoadState failed: Slot %d is empty", slot);
        return result;
    }

    emu_load_state_slot(slot);

    result["success"] = true;
    result["slot"] = slot;

    return result;
}

json DebugAdapter::SaveStateFile(const std::string& file_path)
{
    json result;

    if (file_path.empty())
    {
        result["error"] = "File path is required";
        Log("[MCP] SaveStateFile failed: File path is required");
        return result;
    }

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        Log("[MCP] SaveStateFile failed: No media loaded");
        return result;
    }

    if (!m_core->SaveState(file_path.c_str(), -1, false))
    {
        result["error"] = "Failed to save state file";
        Log("[MCP] SaveStateFile failed: %s", file_path.c_str());
        return result;
    }

    result["success"] = true;
    result["file_path"] = file_path;

    return result;
}

json DebugAdapter::LoadStateFile(const std::string& file_path)
{
    json result;

    if (file_path.empty())
    {
        result["error"] = "File path is required";
        Log("[MCP] LoadStateFile failed: File path is required");
        return result;
    }

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        Log("[MCP] LoadStateFile failed: No media loaded");
        return result;
    }

    if (!m_core->LoadState(file_path.c_str()))
    {
        result["error"] = "Failed to load state file";
        Log("[MCP] LoadStateFile failed: %s", file_path.c_str());
        return result;
    }

    emu_debug_state_restored();

    if (config_debug.debug)
        emu_debug_update();

    events_sync_input();
    rewind_reset();

    result["success"] = true;
    result["file_path"] = file_path;

    return result;
}

json DebugAdapter::SetFastForwardSpeed(int speed)
{
    json result;

    if (speed < 0 || speed > 4)
    {
        result["error"] = "Invalid speed (must be 0-4: 0=1.5x, 1=2x, 2=2.5x, 3=3x, 4=Unlimited)";
        Log("[MCP] SetFastForwardSpeed failed: Invalid speed %d", speed);
        return result;
    }

    config_emulator.ffwd_speed = speed;

    result["success"] = true;
    result["speed"] = speed;
    
    const char* speed_names[] = {"1.5x", "2x", "2.5x", "3x", "Unlimited"};
    result["speed_name"] = speed_names[speed];

    return result;
}

json DebugAdapter::ToggleFastForward(bool enabled)
{
    json result;

    config_emulator.ffwd = enabled;
    gui_action_ffwd();

    result["success"] = true;
    result["enabled"] = config_emulator.ffwd;
    result["speed"] = config_emulator.ffwd_speed;

    return result;
}

json DebugAdapter::ControllerButton(const std::string& button, const std::string& action)
{
    json result;

    // Validate action
    if (action != "press" && action != "release" && action != "press_and_release")
    {
        result["error"] = "Invalid action (must be: press, release, press_and_release)";
        return result;
    }

    std::string button_lower = button;
    std::transform(button_lower.begin(), button_lower.end(), button_lower.begin(), ::tolower);

    GLYNX_Keys key = (GLYNX_Keys)0;
    if (button_lower == "a") key = GLYNX_KEY_A;
    else if (button_lower == "b") key = GLYNX_KEY_B;
    else if (button_lower == "option1") key = GLYNX_KEY_OPTION1;
    else if (button_lower == "option2") key = GLYNX_KEY_OPTION2;
    else if (button_lower == "pause") key = GLYNX_KEY_PAUSE;
    else if (button_lower == "up") key = GLYNX_KEY_UP;
    else if (button_lower == "down") key = GLYNX_KEY_DOWN;
    else if (button_lower == "left") key = GLYNX_KEY_LEFT;
    else if (button_lower == "right") key = GLYNX_KEY_RIGHT;
    else
    {
        result["error"] = "Invalid button name (must be: a, b, option1, option2, pause, up, down, left, right)";
        return result;
    }

    if (action == "press")
    {
        emu_key_pressed(key);
    }
    else if (action == "release")
    {
        emu_key_released(key);
    }
    else if (action == "press_and_release")
    {
        emu_key_pressed(key);
        // Mark for delayed release - McpManager will handle releasing after some frames
        result["__delayed_release"] = true;
    }

    result["success"] = true;
    result["button"] = button;
    result["action"] = action;

    return result;
}

json DebugAdapter::GetInputState()
{
    static const char* button_names[] = {"up", "down", "left", "right", "a", "b", "option1", "option2", "pause"};
    static const GLYNX_Keys button_keys[] = {
        GLYNX_KEY_UP, GLYNX_KEY_DOWN, GLYNX_KEY_LEFT, GLYNX_KEY_RIGHT, GLYNX_KEY_A,
        GLYNX_KEY_B, GLYNX_KEY_OPTION1, GLYNX_KEY_OPTION2, GLYNX_KEY_PAUSE
    };

    json pressed = json::array();
    Input* input = m_core->GetInput();

    for (size_t i = 0; i < sizeof(button_keys) / sizeof(button_keys[0]); i++)
    {
        if (input->IsKeyPressed(button_keys[i]))
            pressed.push_back(button_names[i]);
    }

    return {{"players", json::array({{{"player", 1}, {"pressed", pressed}}})}};
}

// Disassembler operations

json DebugAdapter::RunToAddress(u16 address)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    emu_debug_enable();
    gui_debug_runto_address(address);

    result["success"] = true;
    result["address"] = address;

    return result;
}

json DebugAdapter::AddDisassemblerBookmark(u16 address, const std::string& name)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    gui_debug_add_disassembler_bookmark(address, name.c_str());

    result["success"] = true;
    result["address"] = address;
    result["name"] = name.empty() ? "auto-generated" : name;

    return result;
}

json DebugAdapter::RemoveDisassemblerBookmark(u16 address)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    gui_debug_remove_disassembler_bookmark(address);

    result["success"] = true;
    result["address"] = address;

    return result;
}

json DebugAdapter::AddSymbol(u16 address, const std::string& name)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    char symbol[128];
    snprintf(symbol, sizeof(symbol), "%04X %s", address, name.c_str());
    gui_debug_add_symbol(symbol);

    result["success"] = true;
    result["address"] = address;
    result["name"] = name;

    return result;
}

json DebugAdapter::RemoveSymbol(u16 address)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    gui_debug_remove_symbol(address);

    result["success"] = true;
    result["address"] = address;

    return result;
}

// Memory editor operations

json DebugAdapter::SelectMemoryRange(int editor, int start_address, int end_address)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid editor number";
        return result;
    }

    MemoryAreaInfo info = GetMemoryAreaInfo(editor);
    if (!IsValidPointer(info.data) || info.size == 0)
    {
        result["error"] = "Memory area unavailable";
        return result;
    }

    u32 start_offset = 0;
    u32 end_offset = 0;
    if (!NormalizeMemoryAreaAddress(info, (u32)start_address, &start_offset) ||
        !NormalizeMemoryAreaAddress(info, (u32)end_address, &end_offset))
    {
        result["error"] = "Selection range outside memory area";
        return result;
    }

    if (start_offset > end_offset)
        std::swap(start_offset, end_offset);

    u32 display_start = info.cpu_offset + start_offset;
    u32 display_end = info.cpu_offset + end_offset;

    if (!gui_debug_memory_select_range(editor, (int)display_start, (int)display_end))
    {
        result["error"] = "Unable to apply memory selection";
        return result;
    }

    int actual_start = -1;
    int actual_end = -1;
    gui_debug_memory_get_selection(editor, &actual_start, &actual_end);
    if (actual_start < 0 || actual_end < actual_start || (u32)actual_end >= info.size)
    {
        result["error"] = "Unable to read applied memory selection";
        return result;
    }

    u32 actual_display_start = info.cpu_offset + (u32)actual_start;
    u32 actual_display_end = info.cpu_offset + (u32)actual_end;

    std::ostringstream start_ss, end_ss;
    start_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << actual_display_start;
    end_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << actual_display_end;

    result["success"] = true;
    result["area"] = editor;
    result["start_address"] = start_ss.str();
    result["end_address"] = end_ss.str();

    return result;
}

json DebugAdapter::SetMemorySelectionValue(int editor, u8 value)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid editor number";
        return result;
    }

    gui_debug_memory_set_selection_value(editor, value);

    result["success"] = true;
    result["editor"] = editor;
    result["value"] = value;

    return result;
}

json DebugAdapter::AddMemoryBookmark(int editor, int address, const std::string& name)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid editor number";
        return result;
    }

    gui_debug_memory_add_bookmark(editor, address, name.c_str());

    result["success"] = true;
    result["editor"] = editor;
    result["address"] = address;
    result["name"] = name.empty() ? "auto-generated" : name;

    return result;
}

json DebugAdapter::RemoveMemoryBookmark(int editor, int address)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid editor number";
        return result;
    }

    gui_debug_memory_remove_bookmark(editor, address);

    result["success"] = true;
    result["editor"] = editor;
    result["address"] = address;

    return result;
}

json DebugAdapter::AddMemoryWatch(int editor, int address, const std::string& notes, int size)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid editor number";
        return result;
    }

    MemoryAreaInfo info = GetMemoryAreaInfo(editor);
    if (!MemoryAreaContainsDisplayAddress(info, (u32)address))
    {
        result["error"] = "Watch address outside memory area";
        return result;
    }

    if (!gui_debug_memory_add_watch(editor, address, notes.c_str(), size))
    {
        result["error"] = "Unable to add memory watch";
        return result;
    }

    result["success"] = true;
    result["editor"] = editor;
    result["address"] = address;
    result["notes"] = notes;
    result["size"] = size;

    return result;
}

json DebugAdapter::RemoveMemoryWatch(int editor, int address)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid editor number";
        return result;
    }

    gui_debug_memory_remove_watch(editor, address);

    result["success"] = true;
    result["editor"] = editor;
    result["address"] = address;

    return result;
}

json DebugAdapter::ListDisassemblerBookmarks()
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    void* bookmarks_ptr = NULL;
    int count = gui_debug_get_disassembler_bookmarks(&bookmarks_ptr);

    std::vector<DisassemblerBookmark>* bookmarks = (std::vector<DisassemblerBookmark>*)bookmarks_ptr;

    json bookmarks_array = json::array();

    if (bookmarks)
    {
        for (const DisassemblerBookmark& bookmark : *bookmarks)
        {
            json bookmark_obj;

            std::ostringstream addr_ss;
            addr_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << bookmark.address;
            bookmark_obj["address"] = addr_ss.str();
            bookmark_obj["name"] = bookmark.name;

            bookmarks_array.push_back(bookmark_obj);
        }
    }

    result["bookmarks"] = bookmarks_array;
    result["count"] = count;

    return result;
}

json DebugAdapter::ListSymbols()
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    void* symbols_ptr = NULL;
    gui_debug_get_symbols(&symbols_ptr);

    DebugSymbol** fixed_symbols = (DebugSymbol**)symbols_ptr;

    json symbols_array = json::array();

    if (fixed_symbols)
    {
        for (int address = 0; address < 0x10000; address++)
        {
            if (fixed_symbols[address])
            {
                json symbol_obj;

                std::ostringstream addr_ss;
                addr_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << address;

                symbol_obj["address"] = addr_ss.str();
                symbol_obj["name"] = fixed_symbols[address]->text;

                symbols_array.push_back(symbol_obj);
            }
        }
    }

    result["symbols"] = symbols_array;
    result["count"] = symbols_array.size();

    return result;
}

json DebugAdapter::LookupSymbolByName(const std::string& name)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    std::vector<DebugSymbol*> symbols;
    gui_debug_find_symbols(name.c_str(), symbols);

    json matches = json::array();
    for (size_t i = 0; i < symbols.size(); i++)
    {
        std::ostringstream address_ss;
        address_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << symbols[i]->address;

        matches.push_back({
            {"address", address_ss.str()},
            {"name", symbols[i]->text}
        });
    }

    result["matches"] = matches;
    result["count"] = matches.size();
    return result;
}

json DebugAdapter::LookupSymbolAtAddress(u16 address)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    std::ostringstream address_ss;
    address_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << address;

    DebugSymbol* symbol = gui_debug_get_symbol(address);
    result["found"] = IsValidPointer(symbol);
    result["address"] = address_ss.str();

    if (IsValidPointer(symbol))
        result["name"] = symbol->text;

    return result;
}

json DebugAdapter::ListCallStack()
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    M6502* processor = m_core->GetM6502();
    std::stack<M6502::GLYNX_CallStackEntry> temp_stack = *processor->GetDisassemblerCallStack();

    void* symbols_ptr = NULL;
    gui_debug_get_symbols(&symbols_ptr);
    DebugSymbol** fixed_symbols = (DebugSymbol**)symbols_ptr;

    json stack_array = json::array();

    while (!temp_stack.empty())
    {
        M6502::GLYNX_CallStackEntry entry = temp_stack.top();
        temp_stack.pop();

        json entry_obj;

        // Format addresses as hex strings
        std::ostringstream dest_ss, src_ss, back_ss;
        dest_ss << "$" << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << entry.dest;
        src_ss << "$" << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << entry.src;
        back_ss << "$" << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << entry.back;

        entry_obj["function"] = dest_ss.str();
        entry_obj["source"] = src_ss.str();
        entry_obj["return"] = back_ss.str();

        // Try to find symbol for destination address
        if (fixed_symbols && fixed_symbols[entry.dest])
        {
            entry_obj["symbol"] = fixed_symbols[entry.dest]->text;
        }

        stack_array.push_back(entry_obj);
    }

    result["stack"] = stack_array;
    result["depth"] = stack_array.size();

    return result;
}

json DebugAdapter::ListMemoryBookmarks(int area)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (area < 0 || area >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid area number";
        return result;
    }

    void* bookmarks_ptr = NULL;
    int count = gui_debug_memory_get_bookmarks(area, &bookmarks_ptr);

    std::vector<MemEditor::Bookmark>* bookmarks = (std::vector<MemEditor::Bookmark>*)bookmarks_ptr;

    json bookmarks_array = json::array();

    if (bookmarks)
    {
        for (const MemEditor::Bookmark& bookmark : *bookmarks)
        {
            json bookmark_obj;

            std::ostringstream addr_ss;
            addr_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << bookmark.address;
            bookmark_obj["address"] = addr_ss.str();
            bookmark_obj["name"] = bookmark.name;

            bookmarks_array.push_back(bookmark_obj);
        }
    }

    result["area"] = area;
    result["bookmarks"] = bookmarks_array;
    result["count"] = count;

    return result;
}

json DebugAdapter::ListMemoryWatches(int area)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (area < 0 || area >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid area number";
        return result;
    }

    void* watches_ptr = NULL;
    int count = gui_debug_memory_get_watches(area, &watches_ptr);

    std::vector<MemEditor::Watch>* watches = (std::vector<MemEditor::Watch>*)watches_ptr;

    json watches_array = json::array();

    if (watches)
    {
        const char* size_names[] = {"8", "16", "24", "32"};
        const char* format_names[] = {"hex", "binary", "decimal_unsigned", "decimal_signed"};

        for (const MemEditor::Watch& watch : *watches)
        {
            json watch_obj;

            std::ostringstream addr_ss;
            addr_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << watch.address;
            watch_obj["address"] = addr_ss.str();
            watch_obj["notes"] = watch.notes;

            int size_idx = (watch.size >= 0 && watch.size <= 3) ? watch.size : 0;
            int fmt_idx = (watch.format >= 0 && watch.format <= 3) ? watch.format : 0;
            watch_obj["size"] = size_names[size_idx];
            watch_obj["format"] = format_names[fmt_idx];

            watches_array.push_back(watch_obj);
        }
    }

    result["area"] = area;
    result["watches"] = watches_array;
    result["count"] = count;

    return result;
}

json DebugAdapter::GetMemorySelection(int area)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (area < 0 || area >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid area number";
        return result;
    }

    int start = -1;
    int end = -1;
    gui_debug_memory_get_selection(area, &start, &end);

    result["area"] = area;

    if (start >= 0 && end >= 0 && start <= end)
    {
        std::ostringstream start_ss, end_ss;
        start_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << start;
        end_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << end;

        result["selected"] = true;
        result["start"] = start_ss.str();
        result["end"] = end_ss.str();
        result["size"] = end - start + 1;
    }
    else
    {
        result["selected"] = false;
        result["size"] = 0;
    }

    return result;
}

json DebugAdapter::MemorySearchCapture(int area)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (area < 0 || area >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid area number";
        return result;
    }

    gui_debug_memory_search_capture(area);

    result["success"] = true;
    result["area"] = area;

    return result;
}

json DebugAdapter::MemorySearch(int area, const std::string& op, const std::string& compare_type, int compare_value, const std::string& data_type)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (area < 0 || area >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid area number";
        return result;
    }

    int op_index = 0;
    if (op == "<") op_index = 0;
    else if (op == ">") op_index = 1;
    else if (op == "==") op_index = 2;
    else if (op == "!=") op_index = 3;
    else if (op == "<=") op_index = 4;
    else if (op == ">=") op_index = 5;
    else
    {
        result["error"] = "Invalid operator";
        return result;
    }

    int compare_type_index = 0;
    if (compare_type == "previous") compare_type_index = 0;
    else if (compare_type == "value") compare_type_index = 1;
    else if (compare_type == "address") compare_type_index = 2;
    else
    {
        result["error"] = "Invalid compare_type";
        return result;
    }

    if (compare_type_index == 2)
    {
        MemoryAreaInfo info = GetMemoryAreaInfo(area);
        u32 compare_offset = 0;
        if (!NormalizeMemoryAreaAddress(info, (u32)compare_value, &compare_offset))
        {
            result["error"] = "Compare address outside memory area";
            return result;
        }

        compare_value = (int)compare_offset;
    }

    int data_type_index = 0;
    if (data_type == "hex") data_type_index = 0;
    else if (data_type == "signed") data_type_index = 1;
    else if (data_type == "unsigned") data_type_index = 2;
    else
    {
        result["error"] = "Invalid data_type";
        return result;
    }

    void* results_ptr = NULL;
    int count = gui_debug_memory_search(area, op_index, compare_type_index, compare_value, data_type_index, &results_ptr);

    result["area"] = area;
    result["count"] = count;
    result["fields"] = json::array({"address", "value", "previous"});
    result["results"] = json::array();

    if (count > 0 && IsValidPointer(results_ptr))
    {
        std::vector<MemEditor::Search>* results = (std::vector<MemEditor::Search>*)results_ptr;

        int max_results = MIN(count, 1000);

        for (int i = 0; i < max_results; i++)
        {
            MemEditor::Search& search = (*results)[i];
            json item = json::array();

            std::ostringstream addr_ss;
            addr_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << search.address;

            item.push_back(addr_ss.str());
            item.push_back(search.value);
            item.push_back(search.prev_value);

            result["results"].push_back(item);
        }

        if (count > 1000)
        {
            result["total_matches"] = count;
        }
    }

    return result;
}

json DebugAdapter::MemoryFind(int area, const std::string& value, bool text, bool case_sensitive)
{
    json result;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if (area < 0 || area >= MEMORY_EDITOR_MAX)
    {
        result["error"] = "Invalid area number";
        return result;
    }

    if (value.empty())
    {
        result["error"] = text ? "text is empty" : "hex_bytes is empty";
        return result;
    }

    int addresses[100];
    int count = gui_debug_memory_find(area, value.c_str(), text, case_sensitive, addresses, 100);

    if (count < 0)
    {
        if (text)
            result["error"] = "text must not exceed 512 bytes";
        else
            result["error"] = "hex_bytes must contain valid hex byte pairs";
        return result;
    }

    result["area"] = area;
    result["count"] = count;
    result["addresses"] = json::array();

    int max_results = MIN(count, 100);

    for (int i = 0; i < max_results; i++)
    {
        std::ostringstream addr_ss;
        addr_ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << addresses[i];
        result["addresses"].push_back(addr_ss.str());
    }

    if (count > 100)
    {
        result["total_matches"] = count;
    }

    return result;
}

json DebugAdapter::GetLcdStatus()
{
    Mikey* mikey = m_core->GetMikey();
    Mikey::Mikey_State* mikey_state = mikey->GetState();
    LcdScreen* lcd = mikey->GetLcdScreen();
    LcdScreen::LcdScreen_State* lcd_state = lcd->GetState();

    // Calculate line info
    u8 timer2_counter = mikey_state->timers[2].counter;
    u8 timer2_backup = mikey_state->timers[2].backup;
    int current_line = timer2_backup - timer2_counter;

    json result;
    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0');

    // Line Status
    json line_status;
    line_status["line_number"] = current_line;
    ss << std::setw(2) << current_line;
    line_status["line_number_hex"] = ss.str();
    ss.str("");

    // Determine line type: VISIBLE or VBLANK
    // Visualization: Lines 0-2 are VBLANK, Lines 3-104 are VISIBLE 0-101
    bool is_vblank = lcd_state->in_vblank;
    if (current_line >= 3 && current_line <= (timer2_backup + 1))
    {
        // Visible lines 3-104 (VISIBLE 0-101)
        line_status["type"] = "VISIBLE";
        line_status["visible_line"] = current_line - 3;
    }
    else
    {
        // VBLANK lines 0-2
        line_status["type"] = "VBLANK";
        line_status["vblank_line"] = current_line;
    }

    line_status["cycle"] = lcd_state->current_cycle;
    line_status["cycles_per_line"] = lcd_state->line_cycles;
    result["line"] = line_status;

    // Pixel Processing
    json pixel;
    if (!is_vblank)
    {
        bool pixel_active = lcd_state->pixel_count < GLYNX_SCREEN_WIDTH;

        pixel["count"] = lcd_state->pixel_count;
        pixel["total"] = GLYNX_SCREEN_WIDTH;
        pixel["next_at_cycle"] = lcd_state->pixel_next_at;

        if (pixel_active && lcd_state->pixel_next_at > lcd_state->current_cycle)
            pixel["cycles_until_next"] = lcd_state->pixel_next_at - lcd_state->current_cycle;
        else if (pixel_active)
            pixel["cycles_until_next"] = 0;
        else
            pixel["cycles_until_next"] = "N/A";

        // Next pixel info (pen and color)
        if (pixel_active)
        {
            u8 pen = lcd_state->dma_buffer[lcd_state->pixel_buffer_read_pos];
            u16 color = lcd_state->current_palette[pen];
            pixel["next_pen"] = pen;
            ss << std::setw(3) << (color & 0x0FFF);
            pixel["next_color_rgb444"] = ss.str();
            ss.str("");
        }

        result["pixel"] = pixel;
    }

    // Video DMA
    if (!is_vblank)
    {
        json dma;
        bool dma_active = lcd_state->dma_burst_count < k_dma_bursts_per_line;

        ss << std::setw(4) << lcd_state->dma_current_src_addr;
        dma["source_address"] = ss.str();
        ss.str("");
        dma["burst_count"] = lcd_state->dma_burst_count;
        dma["bursts_per_line"] = k_dma_bursts_per_line;
        dma["next_at_cycle"] = lcd_state->dma_next_at;

        if (dma_active && lcd_state->dma_next_at > lcd_state->current_cycle)
            dma["cycles_until_next"] = lcd_state->dma_next_at - lcd_state->current_cycle;
        else if (dma_active)
            dma["cycles_until_next"] = 0;
        else
            dma["cycles_until_next"] = "N/A";

        result["dma"] = dma;
    }

    return result;
}

void DebugAdapter::AddRegister(json& registers, std::ostringstream& ss, const char* name, u16 addr, u8 value, u16 filter_address)
{
    if (filter_address != 0xFFFF && filter_address != addr)
        return;

    json reg = json::array();
    reg.push_back(name);
    ss << std::setw(4) << addr;
    reg.push_back(ss.str());
    ss.str("");
    ss << std::setw(2) << (int)value;
    reg.push_back(ss.str());
    ss.str("");
    registers.push_back(reg);
}

void DebugAdapter::AddRegister16(json& registers, std::ostringstream& ss, const char* name, u16 addr, u16 value, u16 filter_address)
{
    if (filter_address != 0xFFFF && filter_address != addr && filter_address != (u16)(addr + 1))
        return;

    json reg = json::array();
    reg.push_back(name);
    ss << std::setw(4) << addr;
    reg.push_back(ss.str());
    ss.str("");
    ss << std::setw(4) << value;
    reg.push_back(ss.str());
    ss.str("");
    registers.push_back(reg);
}

json DebugAdapter::GetTraceLogLegacy(int start, int count)
{
    json result;
    TraceLogger* logger = m_core->GetTraceLogger();
    if (!logger)
        return {{"error", "Trace logger not available"}};

    u32 total = logger->GetCount();
    count = CLAMP(count < 1 ? 100 : count, 1, 1000);
    u32 actual_start = start < 0 ?
        (total > (u32)count ? total - (u32)count : 0) : (u32)start;

    result["total_entries"] = total;
    result["start"] = actual_start;
    result["lines"] = json::array();

    if (actual_start >= total)
    {
        result["count"] = 0;
        return result;
    }

    u32 actual_count = MIN((u32)count, total - actual_start);
    for (u32 i = 0; i < actual_count; i++)
    {
        u32 index = actual_start + i;
        GLYNX_Trace_Format_Options options = {};
        options.registers = true;
        options.flags = true;
        options.bytes = true;
        options.cycles = true;
        if (index > 0)
            options.previous = &logger->GetEntry(index - 1);
        char line[GLYNX_TRACE_FORMAT_BUFFER_SIZE];
        trace_logger_format_entry(logger->GetEntry(index),
            options, line, sizeof(line));
        result["lines"].push_back(line);
    }

    result["count"] = actual_count;
    return result;
}

json DebugAdapter::SetTraceLog(bool enabled, u32 flags, bool debug_output, const std::string& output,
    const std::string& memory_size, const std::string& disk_size, const std::string& output_path)
{
    json arguments = {{"enabled", enabled}, {"debug_output", debug_output}};
    if (!output.empty()) arguments["output"] = output;
    if (!memory_size.empty()) arguments["memory_size"] = memory_size;
    if (!disk_size.empty()) arguments["disk_size"] = disk_size;
    if (!output_path.empty()) arguments["output_path"] = output_path;
    json filters = json::array();
    if (flags & TRACE_FLAG_CPU) filters.push_back("cpu.instructions");
    if (flags & TRACE_FLAG_CPU_IRQ) filters.push_back("cpu.irqs");
    if (flags & TRACE_FLAG_SUZY_MATH)
    {
        filters.push_back("suzy.math.operations");
        filters.push_back("suzy.math.completions");
    }
    if (flags & TRACE_FLAG_SUZY_SPRITE)
    {
        filters.push_back("suzy.sprites.engine");
        filters.push_back("suzy.sprites.scbs");
        filters.push_back("suzy.sprites.skips");
        filters.push_back("suzy.sprites.collisions");
        filters.push_back("suzy.sprites.rows");
        filters.push_back("suzy.bus");
    }
    if (flags & TRACE_FLAG_SUZY_INPUT) filters.push_back("suzy.input.reads");
    if (flags & TRACE_FLAG_MIKEY_TIMER)
    {
        filters.push_back("mikey.timers.registers");
        filters.push_back("mikey.timers.underflows");
        filters.push_back("mikey.timers.irqs");
        filters.push_back("mikey.timers.links");
    }
    if (flags & TRACE_FLAG_MIKEY_INTERRUPT)
        filters.push_back("mikey.interrupts");
    if (flags & TRACE_FLAG_MIKEY_DISPLAY)
    {
        filters.push_back("mikey.display.registers");
        filters.push_back("mikey.display.palette");
        filters.push_back("mikey.display.dma");
        filters.push_back("mikey.display.timing");
    }
    if (flags & TRACE_FLAG_MIKEY_UART)
    {
        filters.push_back("mikey.uart.registers");
        filters.push_back("mikey.uart.transfers");
        filters.push_back("mikey.uart.irqs");
        filters.push_back("mikey.uart.problems");
        filters.push_back("mikey.uart.breaks");
        filters.push_back("mikey.uart.comlynx");
    }
    if (flags & TRACE_FLAG_REDEYE)
    {
        filters.push_back("redeye.packets");
        filters.push_back("redeye.problems");
    }
    if (flags & TRACE_FLAG_MIKEY_AUDIO)
    {
        filters.push_back("mikey.audio.channels");
        filters.push_back("mikey.audio.mixer");
        filters.push_back("mikey.audio.clocks");
    }
    if (flags & TRACE_FLAG_CARTRIDGE)
    {
        filters.push_back("cartridge.address");
        filters.push_back("cartridge.accesses");
        filters.push_back("cartridge.eeprom");
        filters.push_back("cartridge.audin");
        filters.push_back("cartridge.storage");
    }
    if (flags & TRACE_FLAG_DEBUG_MSG) filters.push_back("debug.messages");
    if (enabled)
        arguments["filters"] = filters.empty() ? json::array({"cpu.instructions", "cpu.irqs"}) : filters;
    return SetTraceLog(arguments);
}

json DebugAdapter::GetTraceLog(s64 start, int count)
{
    json result;
    const char* stop_reason = gui_debug_trace_logger_get_stop_reason();
    result["enabled"] = gui_debug_trace_logger_is_enabled();

    if (IsValidPointer(stop_reason))
        result["stopped_by"] = stop_reason;


    TraceLogger* tl = m_core->GetTraceLogger();
    if (!tl)
    {
        result["error"] = "Trace logger not available";
        return result;
    }

    u32 retained = tl->GetCount();
    u64 total = tl->GetSequence();
    u64 oldest = total - retained;

    if (count < 1) count = 100;
    if (count > 1000) count = 1000;

    u64 actual_start;
    bool overrun = false;
    if (start < 0)
    {
        u64 tail = (u64)(-(start + 1)) + 1;
        actual_start = (total - oldest > tail) ? (total - tail) : oldest;
    }
    else
    {
        actual_start = (u64)start;
        if (actual_start < oldest)
        {
            actual_start = oldest;
            overrun = true;
        }
    }

    if (actual_start >= total)
    {
        result["total_entries"] = retained;
        result["total_logged"] = total;
        result["oldest_sequence"] = oldest;
        result["start"] = actual_start;
        result["next_sequence"] = actual_start;
        result["count"] = 0;
        result["overrun"] = overrun;
        result["lines"] = json::array();
        return result;
    }

    u32 actual_count = (u32)count;
    if ((u64)actual_count > total - actual_start)
        actual_count = (u32)(total - actual_start);
    u32 buffer_start = (u32)(actual_start - oldest);

    json lines = json::array();
    for (u32 i = 0; i < actual_count; i++)
    {
        const GLYNX_Trace_Entry& entry = tl->GetEntry(buffer_start + i);
        char buf[GLYNX_TRACE_FORMAT_BUFFER_SIZE];

        GLYNX_Trace_Format_Options options = {};
        options.registers = true;
        options.flags = true;
        options.bytes = true;
        options.cycles = true;
        if (buffer_start + i > 0)
            options.previous = &tl->GetEntry(buffer_start + i - 1);
        trace_logger_format_entry(entry, options, buf, sizeof(buf));
        lines.push_back(buf);
    }

    result["total_entries"] = retained;
    result["total_logged"] = total;
    result["oldest_sequence"] = oldest;
    result["start"] = actual_start;
    result["next_sequence"] = actual_start + actual_count;
    result["count"] = actual_count;
    result["overrun"] = overrun;
    result["lines"] = lines;
    return result;
}

struct GLYNX_Trace_Filter_Definition
{
    const char* name;
    GLYNX_Trace_Type type;
    u32 mask;
};

static const GLYNX_Trace_Filter_Definition k_trace_filters[] =
{
    {"cpu.instructions", TRACE_CPU, 0},
    {"cpu.irqs", TRACE_CPU_IRQ, 0},
    {"suzy.math.operations", TRACE_SUZY_MATH, TRACE_SUZY_MATH_FILTER_OPERATIONS},
    {"suzy.math.completions", TRACE_SUZY_MATH, TRACE_SUZY_MATH_FILTER_COMPLETIONS},
    {"suzy.sprites.engine", TRACE_SUZY_SPRITE, TRACE_SUZY_SPRITE_FILTER_ENGINE},
    {"suzy.sprites.scbs", TRACE_SUZY_SPRITE, TRACE_SUZY_SPRITE_FILTER_SCBS},
    {"suzy.sprites.skips", TRACE_SUZY_SPRITE, TRACE_SUZY_SPRITE_FILTER_SKIPS},
    {"suzy.sprites.collisions", TRACE_SUZY_SPRITE, TRACE_SUZY_SPRITE_FILTER_COLLISIONS},
    {"suzy.sprites.rows", TRACE_SUZY_SPRITE, TRACE_SUZY_SPRITE_FILTER_ROWS},
    {"suzy.bus", TRACE_SUZY_SPRITE, TRACE_SUZY_SPRITE_FILTER_BUS},
    {"suzy.input.reads", TRACE_SUZY_INPUT, TRACE_SUZY_INPUT_FILTER_READS},
    {"mikey.timers.registers", TRACE_MIKEY_TIMER, TRACE_MIKEY_TIMER_FILTER_REGISTERS},
    {"mikey.timers.underflows", TRACE_MIKEY_TIMER, TRACE_MIKEY_TIMER_FILTER_UNDERFLOWS},
    {"mikey.timers.irqs", TRACE_MIKEY_TIMER, TRACE_MIKEY_TIMER_FILTER_IRQS},
    {"mikey.timers.links", TRACE_MIKEY_TIMER, TRACE_MIKEY_TIMER_FILTER_LINKS},
    {"mikey.interrupts", TRACE_MIKEY_INTERRUPT, TRACE_MIKEY_INTERRUPT_FILTER_ALL},
    {"mikey.display.registers", TRACE_MIKEY_DISPLAY, TRACE_MIKEY_DISPLAY_FILTER_REGISTERS},
    {"mikey.display.palette", TRACE_MIKEY_DISPLAY, TRACE_MIKEY_DISPLAY_FILTER_PALETTE},
    {"mikey.display.dma", TRACE_MIKEY_DISPLAY, TRACE_MIKEY_DISPLAY_FILTER_DMA},
    {"mikey.display.timing", TRACE_MIKEY_DISPLAY, TRACE_MIKEY_DISPLAY_FILTER_TIMING},
    {"mikey.display.missed_vblank", TRACE_MIKEY_DISPLAY, TRACE_MIKEY_DISPLAY_FILTER_MISSED_VBLANK},
    {"mikey.audio.channels", TRACE_MIKEY_AUDIO, TRACE_MIKEY_AUDIO_FILTER_CHANNELS},
    {"mikey.audio.mixer", TRACE_MIKEY_AUDIO, TRACE_MIKEY_AUDIO_FILTER_MIXER},
    {"mikey.audio.clocks", TRACE_MIKEY_AUDIO, TRACE_MIKEY_AUDIO_FILTER_CLOCKS},
    {"mikey.uart.registers", TRACE_MIKEY_UART, TRACE_MIKEY_UART_FILTER_REGISTERS},
    {"mikey.uart.transfers", TRACE_MIKEY_UART, TRACE_MIKEY_UART_FILTER_TRANSFERS},
    {"mikey.uart.irqs", TRACE_MIKEY_UART, TRACE_MIKEY_UART_FILTER_IRQS},
    {"mikey.uart.problems", TRACE_MIKEY_UART, TRACE_MIKEY_UART_FILTER_PROBLEMS},
    {"mikey.uart.breaks", TRACE_MIKEY_UART, TRACE_MIKEY_UART_FILTER_BREAKS},
    {"mikey.uart.comlynx", TRACE_MIKEY_UART, TRACE_MIKEY_UART_FILTER_COMLYNX},
    {"redeye.packets", TRACE_REDEYE, TRACE_REDEYE_FILTER_PACKETS},
    {"redeye.problems", TRACE_REDEYE, TRACE_REDEYE_FILTER_PROBLEMS},
    {"cartridge.address", TRACE_CARTRIDGE, TRACE_CARTRIDGE_FILTER_ADDRESS},
    {"cartridge.accesses", TRACE_CARTRIDGE, TRACE_CARTRIDGE_FILTER_ACCESSES},
    {"cartridge.eeprom", TRACE_CARTRIDGE, TRACE_CARTRIDGE_FILTER_EEPROM},
    {"cartridge.audin", TRACE_CARTRIDGE, TRACE_CARTRIDGE_FILTER_AUDIN},
    {"cartridge.storage", TRACE_CARTRIDGE, TRACE_CARTRIDGE_FILTER_STORAGE},
    {"debug.messages", TRACE_DEBUG_MESSAGE, TRACE_DEBUG_FILTER_MESSAGES},
};

json DebugAdapter::SetTraceLog(const json& arguments)
{
    static const char* const k_vblank_watch_operations[] = { "read", "write", "read_write" };
    TraceLogger* logger = m_core->GetTraceLogger();
    if (!logger)
        return {{"error", "Trace logger not available"}};

    bool enabled = arguments["enabled"].get<bool>();
    bool has_debug_output = arguments.contains("debug_output");
    bool debug_output = has_debug_output ? arguments["debug_output"].get<bool>() :
        m_core->GetMikey()->IsDebugOutputEnabled();

    if (!enabled)
    {
        if (!gui_debug_trace_logger_stop())
            return {{"error", "Unable to stop trace logger cleanly"}};
        if (has_debug_output)
        {
            m_core->GetMikey()->SetDebugOutputEnabled(debug_output);
            config_debug.debug_output_enabled = debug_output;
        }
        return {{"status", "stopped"}, {"debug_output", debug_output},
            {"total_entries", logger->GetCount()}};
    }

    u32 flags = 0;
    u32 masks[TRACE_TYPE_COUNT] = {};
    json requested = arguments.contains("filters") ? arguments["filters"] :
        json::array({"cpu.instructions", "cpu.irqs"});
    for (json::const_iterator it = requested.begin(); it != requested.end(); ++it)
    {
        std::string name = it->get<std::string>();
        bool found = false;
        for (size_t i = 0; i < sizeof(k_trace_filters) / sizeof(k_trace_filters[0]); i++)
        {
            if (name == k_trace_filters[i].name)
            {
                flags |= 1U << k_trace_filters[i].type;
                masks[k_trace_filters[i].type] |= k_trace_filters[i].mask;
                found = true;
                break;
            }
        }
        if (!found)
            return {{"error", "Unknown trace filter: " + name}};
    }

    int output = gui_debug_trace_logger_is_enabled() ? config_debug.trace_output : gui_TraceOutput_Memory;
    if (arguments.contains("output"))
    {
        std::string requested_output = arguments["output"].get<std::string>();
        if (requested_output == "memory")
            output = gui_TraceOutput_Memory;
        else if (requested_output == "disk")
            output = gui_TraceOutput_Disk;
        else
            return {{"error", "Invalid trace output"}};
    }
    int memory_size = config_debug.trace_capacity;
    int disk_size = config_debug.trace_disk_size;
    if (arguments.contains("memory_size"))
    {
        std::string requested_size = arguments["memory_size"].get<std::string>();
        memory_size = gui_debug_trace_logger_memory_size_index(requested_size.c_str());
        if (memory_size < 0)
            return {{"error", "Invalid trace memory size"}};
    }
    if (arguments.contains("disk_size"))
    {
        std::string requested_size = arguments["disk_size"].get<std::string>();
        disk_size = gui_debug_trace_logger_disk_size_index(requested_size.c_str());
        if (disk_size < 0)
            return {{"error", "Invalid trace disk size"}};
    }
    std::string output_path = arguments.value("output_path", "");

    int vblank_watch_address_value = config_debug.trace_vblank_watch_address;
    std::string vblank_watch_address = arguments.value("vblank_watch_address", "");
    if (!vblank_watch_address.empty())
    {
        u16 address = 0;
        if (!parse_hex_with_prefix(vblank_watch_address, &address))
            return {{"error", "Invalid vblank watch address"}};
        vblank_watch_address_value = address;
    }

    int vblank_watch_operation_value = config_debug.trace_vblank_watch_operation;
    std::string vblank_watch_operation = arguments.value("vblank_watch_operation", "");
    if (!vblank_watch_operation.empty())
    {
        vblank_watch_operation_value = -1;
        for (int i = 0; i < 3; i++)
        {
            if (vblank_watch_operation == k_vblank_watch_operations[i])
                vblank_watch_operation_value = i;
        }
        if (vblank_watch_operation_value < 0)
            return {{"error", "Invalid vblank watch operation"}};
    }

    bool was_enabled = gui_debug_trace_logger_is_enabled();
    bool storage_change = arguments.contains("output") && output != config_debug.trace_output;
    if (output == gui_TraceOutput_Memory)
        storage_change = storage_change || memory_size != config_debug.trace_capacity;
    else
    {
        storage_change = storage_change || disk_size != config_debug.trace_disk_size;
        if (!output_path.empty())
        {
            storage_change = storage_change || config_debug.trace_disk_dir_option != Directory_Location_Custom ||
                output_path != config_debug.trace_disk_path;
        }
    }

    int old_output = config_debug.trace_output;
    int old_memory_size = config_debug.trace_capacity;
    int old_disk_size = config_debug.trace_disk_size;
    int old_directory_option = config_debug.trace_disk_dir_option;
    std::string old_output_path = config_debug.trace_disk_path;
    u32 old_flags = logger->GetEnabledFlags();
    u32 old_masks[TRACE_TYPE_COUNT];
    for (int i = 0; i < TRACE_TYPE_COUNT; i++)
        old_masks[i] = logger->GetEventFilter((GLYNX_Trace_Type)i);

    bool storage_ready = true;
    if (storage_change)
    {
        if (was_enabled && !gui_debug_trace_logger_stop())
            return {{"error", "Unable to stop trace logger cleanly; staged entries preserved"}};
        storage_ready = gui_debug_trace_logger_configure(output, memory_size, disk_size, output_path.c_str());
    }
    if (storage_ready)
        storage_ready = gui_debug_trace_logger_start(flags);

    if (!storage_ready)
    {
        if (gui_debug_trace_logger_is_enabled())
            gui_debug_trace_logger_stop();
        gui_debug_trace_logger_configure(old_output, old_memory_size, old_disk_size, "");
        config_debug.trace_disk_dir_option = old_directory_option;
        gui_debug_trace_logger_set_output_directory(old_output_path.c_str());
        if (was_enabled)
            gui_debug_trace_logger_start(old_flags);
        gui_debug_trace_logger_set_event_filters(old_masks);
        logger->SetEnabledFlags(was_enabled ? old_flags : 0);
        return {{"error", "Unable to replace trace storage; previous configuration restored"}};
    }

    gui_debug_trace_logger_set_event_filters(masks);
    logger->SetEnabledFlags(flags);
    m_core->GetMikey()->SetDebugOutputEnabled(debug_output);
    config_debug.debug_output_enabled = debug_output;

    config_debug.trace_cpu = (flags & TRACE_FLAG_CPU) != 0;
    config_debug.trace_cpu_irq = (flags & TRACE_FLAG_CPU_IRQ) != 0;
    config_debug.trace_suzy_math = (flags & TRACE_FLAG_SUZY_MATH) != 0;
    config_debug.trace_suzy_sprites = (flags & TRACE_FLAG_SUZY_SPRITE) != 0;
    config_debug.trace_suzy_input = (flags & TRACE_FLAG_SUZY_INPUT) != 0;
    config_debug.trace_mikey_timers = (flags & TRACE_FLAG_MIKEY_TIMER) != 0;
    config_debug.trace_mikey_interrupts = (flags & TRACE_FLAG_MIKEY_INTERRUPT) != 0;
    config_debug.trace_mikey_display = (flags & TRACE_FLAG_MIKEY_DISPLAY) != 0;
    config_debug.trace_mikey_uart = (flags & TRACE_FLAG_MIKEY_UART) != 0;
    config_debug.trace_redeye = (flags & TRACE_FLAG_REDEYE) != 0;
    config_debug.trace_mikey_audio = (flags & TRACE_FLAG_MIKEY_AUDIO) != 0;
    config_debug.trace_cart = (flags & TRACE_FLAG_CARTRIDGE) != 0;
    config_debug.trace_debug_messages = (flags & TRACE_FLAG_DEBUG_MSG) != 0;
    config_debug.trace_suzy_math_events = (int)masks[TRACE_SUZY_MATH];
    config_debug.trace_suzy_sprite_events = (int)masks[TRACE_SUZY_SPRITE];
    config_debug.trace_suzy_input_events = (int)masks[TRACE_SUZY_INPUT];
    config_debug.trace_mikey_timer_events = (int)masks[TRACE_MIKEY_TIMER];
    config_debug.trace_mikey_interrupt_events = (int)masks[TRACE_MIKEY_INTERRUPT];
    config_debug.trace_mikey_display_events = (int)masks[TRACE_MIKEY_DISPLAY];
    config_debug.trace_mikey_uart_events = (int)masks[TRACE_MIKEY_UART];
    config_debug.trace_redeye_events = (int)masks[TRACE_REDEYE];
    config_debug.trace_mikey_audio_events = (int)masks[TRACE_MIKEY_AUDIO];
    config_debug.trace_cartridge_events = (int)masks[TRACE_CARTRIDGE];
    config_debug.trace_debug_events = (int)masks[TRACE_DEBUG_MESSAGE];
    config_debug.trace_vblank_watch_address = vblank_watch_address_value;
    config_debug.trace_vblank_watch_operation = vblank_watch_operation_value;
    gui_debug_trace_logger_sync_vblank_watch();

    json active = json::array();
    for (size_t i = 0; i < sizeof(k_trace_filters) / sizeof(k_trace_filters[0]); i++)
    {
        u32 type_flag = 1U << k_trace_filters[i].type;
        if ((flags & type_flag) && (k_trace_filters[i].mask == 0 ||
            (masks[k_trace_filters[i].type] & k_trace_filters[i].mask) == k_trace_filters[i].mask))
            active.push_back(k_trace_filters[i].name);
    }

    json result = {{"status", "started"}, {"debug_output", debug_output},
        {"output", output == gui_TraceOutput_Disk ? "disk" : "memory"},
        {"memory_size", gui_debug_trace_logger_memory_size_name(memory_size)},
        {"disk_size", gui_debug_trace_logger_disk_size_name(disk_size)}, {"filters", active},
        {"total_entries", logger->GetCount()}};
    if ((flags & TRACE_FLAG_MIKEY_DISPLAY) && (masks[TRACE_MIKEY_DISPLAY] & TRACE_MIKEY_DISPLAY_FILTER_MISSED_VBLANK))
    {
        char address[8];
        snprintf(address, sizeof(address), "%04X", config_debug.trace_vblank_watch_address);
        result["vblank_watch_address"] = address;
        result["vblank_watch_operation"] = k_vblank_watch_operations[config_debug.trace_vblank_watch_operation];
    }
    if (output == gui_TraceOutput_Disk)
        result["output_path"] = gui_debug_trace_logger_get_output_path();
    return result;
}

json DebugAdapter::GetRewindStatus()
{
    json result;
    result["enabled"] = config_rewind.enabled;
    result["snapshot_count"] = rewind_get_snapshot_count();
    result["capacity"] = rewind_get_capacity();
    result["frames_per_snapshot"] = rewind_get_frames_per_snapshot();
    result["buffer_seconds"] = config_rewind.buffer_seconds;

    int fps = rewind_get_frames_per_snapshot();
    if (fps < 1) fps = 1;
    result["buffered_seconds"] = (double)(rewind_get_snapshot_count() * fps) / 60.0;

    return result;
}

json DebugAdapter::RewindSeek(int snapshot)
{
    bool paused = emu_is_paused() || emu_is_debug_idle();

    if (!paused)
        return {{"error", "Pause the emulator before seeking the rewind buffer"}};

    int count = rewind_get_snapshot_count();

    if (count == 0)
        return {{"error", "No rewind snapshots available"}};

    if (snapshot < 1 || snapshot > count)
        return {{"error", "Snapshot out of range (1-" + std::to_string(count) + ")"}};

    int age = count - snapshot;

    if (!gui_debug_rewind_seek(age))
        return {{"error", "Failed to load snapshot"}};

    M6502::M6502_State* cpu = m_core->GetM6502()->GetState();
    std::ostringstream ss;
    ss << std::hex << std::uppercase << std::setfill('0') << std::setw(4) << cpu->PC.GetValue();

    int fps = rewind_get_frames_per_snapshot();
    if (fps < 1) fps = 1;

    json result;
    result["success"] = true;
    result["snapshot"] = snapshot;
    result["total"] = count;
    result["age_seconds"] = (double)(age * fps) / 60.0;
    result["pc"] = ss.str();
    return result;
}

struct ProfilerEntry
{
    u32 index;
    u64 key;
    std::string name;
    const char* symbol;
};

static const char* const k_profiler_type_names[] = { "root", "halt", "call", "irq" };

static bool profiler_entry_compare(const ProfilerEntry& a, const ProfilerEntry& b)
{
    if (a.key != b.key)
        return a.key > b.key;
    return a.index < b.index;
}

static double profiler_round(double value)
{
    return floor((value * 100.0) + 0.5) / 100.0;
}

json DebugAdapter::SetProfiler(const std::string& action)
{
    json result;

    Profiler* profiler = m_core->GetProfiler();
    if (!IsValidPointer(profiler))
    {
        result["error"] = "Profiler not available";
        return result;
    }

    if (action == "start")
    {
        emu_debug_enable();
        gui_debug_profiler_show(true);
    }
    else if (action == "stop")
        gui_debug_profiler_show(false);
    else if (action == "reset")
    {
        profiler->Reset();
        gui_debug_profiler_reset();
    }
    else
    {
        result["error"] = "Invalid profiler action";
        return result;
    }

    result["success"] = true;
    result["action"] = action;
    result["window_open"] = config_debug.show_profiler;
    return result;
}

json DebugAdapter::GetProfilerData(const std::string& sort, int count, const std::string& filter)
{
    json result;

    Profiler* profiler = m_core->GetProfiler();
    if (!IsValidPointer(profiler) || !IsValidPointer(profiler->GetFunctions()))
    {
        result["error"] = "Profiler not available";
        return result;
    }

    if (count < 1)
        count = 50;
    if (count > 1000)
        count = 1000;

    profiler->Sync();

    const GLYNX_Profiler_Function* functions = profiler->GetFunctions();
    u32 function_count = profiler->GetFunctionCount();
    u64 total = profiler->GetTotalCycles();
    u32 frame_cycles = gui_debug_profiler_get_frame_cycles();
    double frames = (double)profiler->GetFrameCount();

    std::string filter_upper = filter;
    std::transform(filter_upper.begin(), filter_upper.end(), filter_upper.begin(), ::toupper);

    std::vector<ProfilerEntry> entries;

    for (u32 i = 0; i < function_count; i++)
    {
        const GLYNX_Profiler_Function& function = functions[i];
        bool pseudo = (function.type == PROFILER_FUNCTION_ROOT) || (function.type == PROFILER_FUNCTION_HALT);

        ProfilerEntry entry;
        entry.index = i;
        entry.key = 0;
        entry.symbol = "none";

        if (function.type == PROFILER_FUNCTION_ROOT)
            entry.name = "[Root]";
        else if (function.type == PROFILER_FUNCTION_HALT)
            entry.name = "[HALT]";
        else
        {
            bool is_manual = false;
            const char* name = gui_debug_get_symbol_name(function.address, &is_manual);
            if (IsValidPointer(name))
            {
                entry.name = name;
                entry.symbol = is_manual ? "manual" : "auto";
            }
        }

        if (!filter_upper.empty())
        {
            std::string name_upper = entry.name;
            std::transform(name_upper.begin(), name_upper.end(), name_upper.begin(), ::toupper);

            char address[8];
            snprintf(address, sizeof(address), "%04X", function.address);

            bool name_match = (name_upper.find(filter_upper) != std::string::npos);
            bool address_match = !pseudo && (std::string(address).find(filter_upper) != std::string::npos);

            if (!name_match && !address_match)
                continue;
        }

        if (sort == "exclusive")
            entry.key = function.exclusive_cycles;
        else if (sort == "calls")
            entry.key = function.calls;
        else if (sort == "average")
            entry.key = (function.completed > 0) ? function.inclusive_cycles / function.completed : 0;
        else if (sort == "max")
            entry.key = (function.completed > 0) ? function.max_cycles : 0;
        else
            entry.key = function.inclusive_cycles;

        entries.push_back(entry);
    }

    std::sort(entries.begin(), entries.end(), profiler_entry_compare);

    json functions_array = json::array();

    for (size_t i = 0; (i < entries.size()) && (i < (size_t)count); i++)
    {
        const GLYNX_Profiler_Function& function = functions[entries[i].index];
        bool root = (function.type == PROFILER_FUNCTION_ROOT);
        bool pseudo = root || (function.type == PROFILER_FUNCTION_HALT);
        json item;
        char text[16];

        item["name"] = entries[i].name;
        item["type"] = k_profiler_type_names[function.type];

        if (!pseudo)
        {
            item["symbol"] = entries[i].symbol;
            snprintf(text, sizeof(text), "%04X", function.address);
            item["address"] = text;
        }

        if (!root)
        {
            item["calls"] = function.calls;
            item["calls_per_frame"] = (frames > 0.0) ? profiler_round((double)function.calls / frames) : 0.0;
            item["inclusive_cycles"] = function.inclusive_cycles;
            item["inclusive_percent"] = (total > 0) ? profiler_round(((double)function.inclusive_cycles * 100.0) / (double)total) : 0.0;
        }

        item["exclusive_cycles"] = function.exclusive_cycles;
        item["exclusive_percent"] = (total > 0) ? profiler_round(((double)function.exclusive_cycles * 100.0) / (double)total) : 0.0;

        if (!root && (function.completed > 0))
        {
            item["average_cycles"] = function.inclusive_cycles / function.completed;
            item["min_cycles"] = function.min_cycles;
            item["max_cycles"] = function.max_cycles;
        }

        functions_array.push_back(item);
    }

    result["collecting"] = profiler->IsEnabled();
    result["window_open"] = config_debug.show_profiler;
    result["total_cycles"] = total;
    result["frame_cycles"] = frame_cycles;
    result["frames"] = profiler_round(frames);
    result["function_count"] = function_count - 2;
    result["sort"] = sort;
    result["count"] = functions_array.size();
    result["functions"] = functions_array;

    return result;
}

json DebugAdapter::ListCheats()
{
    json result;
    json cheats = json::array();
    int count = gui_cheats_get_count();

    for (int i = 0; i < count; i++)
        cheats.push_back(cheat_to_json(i, gui_cheats_get(i)));

    result["count"] = count;
    result["max"] = GUI_CHEATS_MAX;
    result["cheats"] = cheats;

    return result;
}

json DebugAdapter::AddCheat(const std::string& code, const std::string& description)
{
    json result;
    gui_CheatEntry entry;

    if (!m_core || !m_core->GetMedia()->IsReady())
    {
        result["error"] = "No media loaded";
        return result;
    }

    if ((code.length() >= sizeof(entry.code)) || !GearlynxCore::IsValidCheat(code.c_str()))
    {
        result["error"] = "Invalid cheat code. Use AAAA:VV or AAAA?CC:VV, join codes with +";
        return result;
    }

    int index = gui_cheats_add(code.c_str(), description.c_str());

    if (index < 0)
    {
        result["error"] = "Maximum number of cheats reached";
        return result;
    }

    const gui_CheatEntry* added = gui_cheats_get(index);
    result = cheat_to_json(index, added);
    result["success"] = true;

    if (!added->active)
        result["warning"] = "Cheat code does not apply to the loaded game";

    return result;
}

json DebugAdapter::RemoveCheat(int index)
{
    json result;

    if (!gui_cheats_remove(index))
    {
        result["error"] = "Invalid cheat index";
        return result;
    }

    result["success"] = true;
    result["count"] = gui_cheats_get_count();

    return result;
}
