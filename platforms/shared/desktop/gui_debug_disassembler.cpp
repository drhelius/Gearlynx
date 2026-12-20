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

#define GUI_DEBUG_DISASSEMBLER_IMPORT
#include "gui_debug_disassembler.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <vector>

#include "imgui.h"
#include "fonts/IconsMaterialDesign.h"
#include "gearlynx.h"
#include "gui_debug_constants.h"
#include "gui_debug_text.h"
#include "gui_debug_memory.h"
#include "gui.h"
#include "gui_actions.h"
#include "gui_filedialogs.h"
#include "config.h"
#include "emu.h"
#include "utils.h"

struct DisassemblerLine
{
    u16 address;
    bool is_breakpoint;
    GLYNX_Disassembler_Record* record;
    char name_enhanced[128];
    const char* tooltip_name;
    const char* tooltip_color;
    u16 tooltip_address;
    int name_real_length;
    DebugSymbol* symbol;
    bool is_auto_symbol;
};

struct EffectiveAddress
{
    bool valid;
    bool jump;
    bool indirect;
    bool shadow_ram;
    char index;
    u8 offset;
    u16 pointer;
    u16 base;
    u16 address;
    int value;
    int editor;
};

struct DisassemblerBookmark
{
    u16 address;
    char name[32];
};

struct SymbolEntry
{
    DebugSymbol* symbol;
    bool is_fixed;
};

struct AssemblerLabelDefinition
{
    char name[64];
    u16 address;
};

struct ElfSection
{
    u32 type;
    u32 offset;
    u32 size;
    u32 link;
    u32 entry_size;
};

enum GotoRequest
{
    GotoNone,
    GotoAddress,
    GotoSymbol,
    GotoDecodeSymbol
};

static bool symbols_dirty = true;
static bool show_auto_symbols = false;
static DebugSymbol** fixed_symbols = NULL;
static DebugSymbol** dynamic_symbols = NULL;
static std::vector<SymbolEntry> fixed_symbol_list;
static std::vector<SymbolEntry> dynamic_symbol_list;
static std::vector<DisassemblerLine> disassembler_lines(0x10000);
static std::vector<DisassemblerBookmark> bookmarks;
static int selected_address = -1;
static char new_breakpoint_buffer[10] = "";
static bool new_breakpoint_read = false;
static bool new_breakpoint_write = false;
static bool new_breakpoint_execute = true;
static char runto_address[5] = "";
static char goto_address[5] = "";
static GotoRequest goto_request = GotoNone;
static u16 goto_address_target = 0;
static bool reveal_disassembler = false;
static char symbol_message[128] = "";
static bool goto_back_requested = false;
static int goto_back = 0;
static int pc_pos = 0;
static int goto_address_pos = 0;
static bool add_bookmark_open = false;
static bool add_symbol_open = false;

static void draw_controls(void);
static void draw_breakpoints(void);
static void draw_breakpoints_content(void);
static void prepare_drawable_lines(void);
static void draw_disassembly(void);
static EffectiveAddress resolve_effective_address(const GLYNX_Disassembler_Record* record);
static void draw_context_menu(DisassemblerLine* line, const EffectiveAddress* effective);
static void add_symbol(const char* line);
static void add_fixed_symbol(u16 address, const char* symbol);
static bool load_llvm_mos_elf_symbols(const char* file_path);
static bool parse_symbol_address(const std::string& address_string, u16* address);
static bool parse_symbol_address_u32(const std::string& address_string, u32* address);
static bool is_nm_symbol_type(char type);
static bool is_symbol_name_visible(const std::string& symbol);
static bool file_range_valid(size_t file_size, size_t offset, size_t size);
static bool read_elf_section(const std::vector<u8>& data, size_t section_header_offset, ElfSection* section);
static const char* get_elf_string(const std::vector<u8>& data, size_t string_offset, size_t string_size, u32 name_offset);
static void add_breakpoint();
static void request_goto_address(u16 addr);
static void request_symbol_address(u16 address, bool decode);
static void show_missing_symbol(u16 address);
static int get_address_editor(u16 address);
static void draw_memory_action(u16 address, int editor, bool mapping_changed = false);
static bool is_return_instruction(u8 opcode);
static void draw_disassembler_tooltip(DisassemblerLine* line, const EffectiveAddress& effective);
static void set_disassembler_tooltip(DisassemblerLine* line, const char* color, const char* name, u16 address);
static void replace_symbols(DisassemblerLine* line, const char* jump_color, const char* operand_color, const char* auto_color, const char* original_color);
static bool replace_labels(DisassemblerLine* line, const char* color, const char* original_color);
static bool collect_assembler_symbol_definition(DisassemblerLine* line, std::vector<AssemblerLabelDefinition>& definitions);
static bool collect_assembler_label_definition(DisassemblerLine* line, std::vector<AssemblerLabelDefinition>& definitions);
static void add_assembler_definition(std::vector<AssemblerLabelDefinition>& definitions, const char* name, u16 address);
static void add_assembler_label_definition(std::vector<AssemblerLabelDefinition>& definitions, const char* label, u16 address);
static bool symbol_label_is_exported(const char* name, u16 address);
static void write_assembler_header(FILE* file);
static void write_assembler_label_definitions(FILE* file, const std::vector<AssemblerLabelDefinition>& definitions);
static void draw_instruction_name(DisassemblerLine* line, bool is_pc);
static void disassembler_menu(void);
static void add_bookmark_popup(void);
static void add_symbol_popup(void);
static void save_full_disassembler(FILE* file);
static void save_current_disassembler(FILE* file);
static bool symbol_sort_address_asc(const SymbolEntry& a, const SymbolEntry& b);
static bool symbol_sort_address_desc(const SymbolEntry& a, const SymbolEntry& b);
static bool symbol_sort_name_asc(const SymbolEntry& a, const SymbolEntry& b);
static bool symbol_sort_name_desc(const SymbolEntry& a, const SymbolEntry& b);
static bool disassembler_uses_assembler_syntax(void);

void gui_debug_disassembler_init(void)
{
    fixed_symbols = new DebugSymbol*[0x10000];
    dynamic_symbols = new DebugSymbol*[0x10000];

    for (int i = 0; i < 0x10000; i++)
    {
        InitPointer(fixed_symbols[i]);
        InitPointer(dynamic_symbols[i]);
    }
}

void gui_debug_disassembler_destroy(void)
{
    for (int i = 0; i < 0x10000; i++)
    {
        SafeDelete(fixed_symbols[i]);
        SafeDelete(dynamic_symbols[i]);
    }

    SafeDeleteArray(fixed_symbols);
    SafeDeleteArray(dynamic_symbols);
}

void gui_debug_disassembler_reset(void)
{
    selected_address = -1;
    goto_request = GotoNone;
    goto_back_requested = false;
    goto_back = 0;
    reveal_disassembler = false;
    symbol_message[0] = 0;
}

void gui_debug_reset_symbols(void)
{
    for (int i = 0; i < 0x10000; i++)
    {
        SafeDelete(fixed_symbols[i]);
        SafeDelete(dynamic_symbols[i]);
    }

    fixed_symbol_list.clear();
    dynamic_symbol_list.clear();
    symbols_dirty = true;
}

void gui_debug_reset_breakpoints(void)
{
    emu_get_core()->GetM6502()->ResetBreakpoints();
    new_breakpoint_buffer[0] = 0;
    for (int i = 0; i < 8; i++)
        emu_debug_irq_breakpoints[i] = false;
}

void gui_debug_reset_disassembler_bookmarks(void)
{
    bookmarks.clear();
}

bool gui_debug_load_symbols_file(const char* file_path)
{
    std::ifstream file;
    open_ifstream_utf8(file, file_path, std::ios::in | std::ios::binary);

    if (file.is_open())
    {
        char magic[4] = { 0, 0, 0, 0 };
        file.read(magic, sizeof(magic));
        if ((file.gcount() == 4) && (magic[0] == 0x7F) && (magic[1] == 'E') && (magic[2] == 'L') && (magic[3] == 'F'))
        {
            file.close();
            return load_llvm_mos_elf_symbols(file_path);
        }

        file.clear();
        file.seekg(0, std::ios::beg);

        Log("Loading symbol file %s", file_path);

        std::string line;
        bool valid_section = true;

        while (std::getline(file, line))
        {
            size_t comment = line.find_first_of(';');
            if (comment != std::string::npos)
                line = line.substr(0, comment);
            line = line.erase(0, line.find_first_not_of(" \t\r\n"));
            line = line.erase(line.find_last_not_of(" \t\r\n") + 1);
            while (!line.empty() && (line[0] == ' '))
                line = line.substr(1);

            // if (line.find("Bank") == 0)
            //     continue;

            if (line.empty())
                continue;

            // if (line.find("[") != std::string::npos)
            // {
            //     valid_section = false;
            //     if (line.find("[symbols]") != std::string::npos)
            //         valid_section = true;
            //     else if (line.find("[labels]") != std::string::npos)
            //         valid_section = true;

            //     continue;
            // }

            // mads hea file
            if (line.rfind("; CONSTANS", 0) == 0)
            {
                valid_section = false;
                continue;
            }
            // mads hea file
            if (line.rfind("; VARIABLES", 0) == 0)
            {
                valid_section = false;
                continue;
            }
            // mads hea file
            if (line.rfind("; PROCEDURES", 0) == 0)
            {
                valid_section = true;
                continue;
            }

            if (valid_section)
                add_symbol(line.c_str());
        }

        file.close();
        return true;
    }
    else
    {
        Debug("Symbol file %s not found", file_path);
        return false;
    }
}

void gui_debug_toggle_breakpoint(void)
{
    if (selected_address >= 0)
    {
        if (emu_get_core()->GetM6502()->IsBreakpoint(selected_address))
            emu_get_core()->GetM6502()->RemoveBreakpoint(selected_address);
        else
            emu_get_core()->GetM6502()->AddBreakpoint(selected_address);
    }
}

void gui_debug_add_bookmark(void)
{
    add_bookmark_open = true;
}

void gui_debug_add_symbol(void)
{
    add_symbol_open = true;
}

void gui_debug_runtocursor(void)
{
    if (selected_address >= 0)
    {
        gui_debug_runto_address(selected_address);
    }
}

void gui_debug_runto_address(u16 address)
{
    emu_get_core()->GetM6502()->AddRunToBreakpoint(address);
    emu_debug_continue();
}

void gui_debug_go_back(void)
{
    goto_request = GotoNone;
    symbol_message[0] = 0;
    goto_back_requested = true;
}

void gui_debug_window_disassembler(void)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::SetNextWindowPos(ImVec2(170, 26), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(426, 564), ImGuiCond_FirstUseEver);

    ImGuiWindowFlags flags = ImGuiWindowFlags_MenuBar;
    bool keep_symbols_focus = reveal_disassembler && symbol_message[0];
    if (reveal_disassembler)
    {
        reveal_disassembler = false;
        ImGui::SetNextWindowCollapsed(false);
        if (keep_symbols_focus)
            flags |= ImGuiWindowFlags_NoFocusOnAppearing;
        else
            ImGui::SetNextWindowFocus();
    }

    ImGui::Begin("Disassembler", &config_debug.show_disassembler, flags);
    if (keep_symbols_focus)
        ImGui::SetWindowFocus("Symbols");

    disassembler_menu();
    draw_controls();

    ImGui::Separator();

    draw_breakpoints();
    if (symbol_message[0])
        ImGui::TextWrapped("%s", symbol_message);
    draw_disassembly();

    add_bookmark_popup();
    add_symbol_popup();

    ImGui::End();
    ImGui::PopStyleVar();
}

bool gui_debug_save_disassembler(const char* file_path, bool full)
{
    FILE* file = fopen_utf8(file_path, "w");

    if (IsValidPointer(file))
    {
        if (full)
            save_full_disassembler(file);
        else
            save_current_disassembler(file);

        fclose(file);
        return true;
    }

    return false;
}

static void draw_controls(void)
{
    ImGui::PushFont(gui_material_icons_font);

    if (ImGui::Button(ICON_MD_PLAY_ARROW))
    {
        emu_debug_continue();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Start / Continue (%s)", config_hotkeys[config_HotkeyIndex_DebugContinue].str);
    }

    ImGui::SameLine();
    if (ImGui::Button(ICON_MD_STOP))
    {
        emu_debug_break();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Stop (%s)", config_hotkeys[config_HotkeyIndex_DebugBreak].str);
    }

    ImGui::SameLine();
    if (ImGui::Button(ICON_MD_REDO))
    {
        emu_debug_step_over();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Step Over (%s)", config_hotkeys[config_HotkeyIndex_DebugStepOver].str);
    }

    ImGui::SameLine();
    if (ImGui::Button(ICON_MD_FILE_DOWNLOAD))
    {
        emu_debug_step_into();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Step Into (%s)", config_hotkeys[config_HotkeyIndex_DebugStepInto].str);
    }

    ImGui::SameLine();
    if (ImGui::Button(ICON_MD_FILE_UPLOAD))
    {
        emu_debug_step_out();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Step Out (%s)", config_hotkeys[config_HotkeyIndex_DebugStepOut].str);
    }

    ImGui::SameLine();
    if (ImGui::Button(ICON_MD_INPUT))
    {
        emu_debug_step_frame();
        gui_debug_memory_step_frame();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Step Frame (%s)", config_hotkeys[config_HotkeyIndex_DebugStepFrame].str);
    }

    ImGui::SameLine();
    if (ImGui::Button(ICON_MD_KEYBOARD_TAB))
    {
        gui_debug_runtocursor();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Run to Cursor (%s)", config_hotkeys[config_HotkeyIndex_DebugRunToCursor].str);
    }

    ImGui::SameLine();
    if (ImGui::Button(ICON_MD_REPLAY))
    {
        gui_action_reset();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Reset (%s)", config_hotkeys[config_HotkeyIndex_Reset].str);
    }

    ImGui::PopFont();

    ImGui::SameLine();
    ImGui::TextColored(emu_is_debug_idle() ? red : green, emu_is_debug_idle() ? "   PAUSED" : "   RUNNING");
}

static void draw_breakpoints_content(void)
{
    ImGui::Checkbox("Disable All##disable_mem", &emu_debug_disable_breakpoints); ImGui::SameLine();

    if (ImGui::Button("Remove All##clear_all", ImVec2(85, 0)))
    {
        gui_debug_reset_breakpoints();
    }

    ImGui::Separator();

    for (int i = 0; i < 8; i++)
    {
        char irq[32];
        snprintf(irq, 32, "IRQ %d   ", i);
        ImGui::Checkbox(irq, &emu_debug_irq_breakpoints[i]);
        if (i != 3 && i != 7)
            ImGui::SameLine();
    }

    ImGui::Columns(2, "breakpoints");
    ImGui::SetColumnOffset(1, 130);

    ImGui::Separator();

    ImGui::PushItemWidth(85);
    if (ImGui::InputTextWithHint("##add_breakpoint", "XXXX-XXXX", new_breakpoint_buffer, IM_ARRAYSIZE(new_breakpoint_buffer), ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue))
    {
        add_breakpoint();
    }
    ImGui::PopItemWidth();

    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Use hex XXXX format for single addresses or XXXX-XXXX for address ranges");

    ImGui::Checkbox("Read", &new_breakpoint_read);
    ImGui::Checkbox("Write", &new_breakpoint_write);
    ImGui::Checkbox("Execute", &new_breakpoint_execute);

    if (ImGui::Button("Add##add", ImVec2(85, 0)))
    {
        add_breakpoint();
    }

    ImGui::NextColumn();

    ImGui::BeginChild("breakpoints", ImVec2(0, 130), false);
    ImGui::PushFont(gui_default_font);

    int remove = -1;
    std::vector<M6502::GLYNX_Breakpoint>* breakpoints = emu_get_core()->GetM6502()->GetBreakpoints();

    for (long unsigned int b = 0; b < breakpoints->size(); b++)
    {
        M6502::GLYNX_Breakpoint* brk = &(*breakpoints)[b];

        ImGui::PushID(10000 + b);
        if (ImGui::SmallButton("X"))
        {
           remove = b;
           ImGui::PopID();
           continue;
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::BeginTooltip();
            ImGui::Text("Remove breakpoint");
            ImGui::EndTooltip();
        }

        ImGui::PopID();

        ImGui::SameLine();

        ImGui::PushID(20000 + b);
        if (ImGui::SmallButton(brk->enabled ? "-" : "+"))
        {
            brk->enabled = !brk->enabled;
        }
        ImGui::PopID();
        if (ImGui::IsItemHovered())
        {
            ImGui::BeginTooltip();
            ImGui::Text(brk->enabled ? "Disable breakpoint" : "Enable breakpoint");
            ImGui::EndTooltip();
        }

        ImGui::SameLine();

        if ((*breakpoints)[b].range)
            ImGui::TextColored(brk->enabled ? cyan : gray, "%04X-%04X", brk->address1, brk->address2);
        else
            ImGui::TextColored(brk->enabled ? cyan : gray, "%04X", brk->address1);

        ImGui::SameLine(0, 0); ImGui::TextColored(brk->enabled && brk->read ? orange : gray, " R");
        ImGui::SameLine(0, 2); ImGui::TextColored(brk->enabled && brk->write ? orange : gray, "W");

        ImGui::SameLine(0, 2); ImGui::TextColored(brk->enabled && brk->execute ? orange : gray, "X");

        GLYNX_Disassembler_Record* record = emu_get_core()->GetMemory()->GetDisassemblerRecord(brk->address1);

        bool symbol_shown = false;

        if (!brk->range && IsValidPointer(record))
        {
            DebugSymbol* symbol = fixed_symbols[brk->address1];
            if (!IsValidPointer(symbol))
                symbol = dynamic_symbols[brk->address1];
            if (IsValidPointer(symbol))
            {
                ImGui::SameLine(0, 0);
                ImGui::TextColored(brk->enabled ? green : gray, " %s", symbol->text);
                symbol_shown = true;
            }
            else if (record->auto_symbol[0] != 0)
            {
                ImGui::SameLine(0, 0);
                ImGui::TextColored(brk->enabled ? green : gray, " %s", record->auto_symbol);
                symbol_shown = true;
            }
        }

        if (!symbol_shown && brk->execute && IsValidPointer(record))
        {
            ImGui::SameLine(0, 0);
            ImGui::PushStyleColor(ImGuiCol_Text, brk->enabled ? white : gray);
            TextColoredEx(" %s", record->name);
            ImGui::PopStyleColor();
        }
    }

    ImGui::PopFont();

    if (remove >= 0)
    {
        breakpoints->erase(breakpoints->begin() + remove);
    }

    ImGui::EndChild();
    ImGui::Columns(1);
    ImGui::Separator();
}

static void draw_breakpoints(void)
{
    if (ImGui::CollapsingHeader("Breakpoints"))
    {
        draw_breakpoints_content();
    }
}

void gui_debug_window_breakpoints(void)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::SetNextWindowPos(ImVec2(340, 26), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(408, 264), ImGuiCond_FirstUseEver);

    ImGui::Begin("Breakpoints", &config_debug.show_breakpoints);

    draw_breakpoints_content();

    ImGui::End();
    ImGui::PopStyleVar();
}

static void prepare_drawable_lines(void)
{
    Memory* memory = emu_get_core()->GetMemory();
    M6502* processor = emu_get_core()->GetM6502();
    M6502::M6502_State* proc_state = processor->GetState();
    u16 pc = proc_state->PC.GetValue();
    u16 hit_address = 0;
    bool breakpoint_hit = processor->GetBreakpointHitAddress(&hit_address);
    u16 focus_address = breakpoint_hit ? hit_address : pc;

    disassembler_lines.clear();
    pc_pos = 0;
    goto_address_pos = goto_request == GotoAddress ? 0 : -1;

    for (int i = 0; i < 0x10000; i++)
    {
        GLYNX_Disassembler_Record* record = memory->GetDisassemblerRecord(i);

        if (IsValidPointer(record) && (record->name[0] != 0))
        {
            if (i >= 0xFC00)
            {
                Memory::DebugRegion region = memory->GetDebugRegion((u16)i);
                if (region != (record->rom ? Memory::DebugRegionBIOS : Memory::DebugRegionRAM))
                    continue;
            }

            if (record->auto_symbol[0] != 0)
            {
                DebugSymbol* existing = dynamic_symbols[i];
                if (!IsValidPointer(existing))
                {
                    existing = new DebugSymbol;
                    existing->address = (u16)i;
                    snprintf(existing->text, 64, "%s", record->auto_symbol);
                    dynamic_symbols[i] = existing;

                    SymbolEntry entry;
                    entry.symbol = existing;
                    entry.is_fixed = false;
                    dynamic_symbol_list.push_back(entry);

                    if (show_auto_symbols)
                        symbols_dirty = true;
                }
                else if (strcmp(existing->text, record->auto_symbol) != 0)
                {
                    snprintf(existing->text, 64, "%s", record->auto_symbol);
                    if (show_auto_symbols)
                        symbols_dirty = true;
                }
            }

            bool fixed_symbol_found = false;
            if (config_debug.dis_show_symbols)
            {
                DebugSymbol* symbol = fixed_symbols[i];

                if (IsValidPointer(symbol))
                {
                    DisassemblerLine line;
                    line.address = (u16)i;
                    line.symbol = symbol;
                    line.is_auto_symbol = false;
                    disassembler_lines.push_back(line);
                    fixed_symbol_found = true;
                }
            }

            if (config_debug.dis_show_symbols && config_debug.dis_show_auto_symbols && !fixed_symbol_found)
            {
                DebugSymbol* symbol = dynamic_symbols[i];

                if (IsValidPointer(symbol))
                {
                    DisassemblerLine line;
                    line.address = (u16)i;
                    line.symbol = symbol;
                    line.is_auto_symbol = true;
                    disassembler_lines.push_back(line);
                }
            }

            DisassemblerLine line;
            line.address = (u16)i;
            line.symbol = NULL;
            line.is_breakpoint = false;
            line.record = record;
            snprintf(line.name_enhanced, sizeof(line.name_enhanced), "%s", line.record->name);
            line.tooltip_name = NULL;
            line.tooltip_color = NULL;
            line.tooltip_address = 0;

            std::vector<M6502::GLYNX_Breakpoint>* breakpoints = emu_get_core()->GetM6502()->GetBreakpoints();

            for (long unsigned int b = 0; b < breakpoints->size(); b++)
            {
                M6502::GLYNX_Breakpoint* brk = &(*breakpoints)[b];

                if (brk->execute && (brk->address1 == i))
                {
                    line.is_breakpoint = true;
                    break;
                }
            }

            if (breakpoint_hit && hit_address == i)
                line.is_breakpoint = true;

            if ((u16)i == focus_address)
                pc_pos = (int)disassembler_lines.size();

            if (goto_request != GotoNone && (i == goto_address_target ||
                (goto_request == GotoAddress && i < goto_address_target)))
            {
                goto_address_pos = (int)disassembler_lines.size();
                if ((goto_address_pos > 0) && disassembler_lines[goto_address_pos - 1].symbol)
                    goto_address_pos--;
            }

            disassembler_lines.push_back(line);
        }
    }
}

static void draw_disassembly(void)
{
    ImVec4 hover_color = (config_emulator.theme == config_Theme_Light) ?
                         ImGui::GetStyle().Colors[ImGuiCol_HeaderHovered] : (ImVec4)mid_gray;

    ImGui::PushFont(gui_default_font);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, hover_color);

    bool window_visible = ImGui::BeginChild("##dis", ImVec2(ImGui::GetContentRegionAvail().x, 0), true, ImGuiWindowFlags_HorizontalScrollbar);

    if (window_visible)
    {
        M6502* processor = emu_get_core()->GetM6502();
        M6502::M6502_State* proc_state = processor->GetState();
        u16 pc = proc_state->PC.GetValue();

        bool symbol_request = goto_request == GotoSymbol || goto_request == GotoDecodeSymbol;
        if (symbol_request)
        {
            bool stopped = emu_is_debug_idle() || emu_is_paused();
            bool decode = goto_request == GotoDecodeSymbol && stopped;
            if (!processor->ResolveDisassemblerAddress(goto_address_target, decode))
            {
                if (goto_request == GotoSymbol)
                    show_missing_symbol(goto_address_target);
                else if (!stopped)
                    snprintf(symbol_message, sizeof(symbol_message), "Stop execution to decode $%04X.", goto_address_target);
                else
                    snprintf(symbol_message, sizeof(symbol_message),
                        "Cannot decode $%04X. Check the memory map and instruction boundaries.", goto_address_target);
                goto_request = GotoNone;
            }
        }

        prepare_drawable_lines();

        if (emu_debug_pc_changed && !symbol_request)
        {
            symbol_message[0] = 0;
            float window_offset = ImGui::GetWindowHeight() / 2.0f;
            float offset = window_offset - (ImGui::GetTextLineHeightWithSpacing() - 2.0f);
            ImGui::SetScrollY((pc_pos * ImGui::GetTextLineHeightWithSpacing()) - offset);
        }
        emu_debug_pc_changed = false;

        if (goto_request != GotoNone && goto_address_pos >= 0)
        {
            if (symbol_request)
                selected_address = goto_address_target;
            goto_back = (int)ImGui::GetScrollY();
            ImGui::SetScrollY((goto_address_pos * ImGui::GetTextLineHeightWithSpacing()) + 2);
        }
        goto_request = GotoNone;

        if (goto_back_requested)
        {
            goto_back_requested = false;
            ImGui::SetScrollY((float)goto_back);
        }

        ImGuiListClipper clipper;
        clipper.Begin((int)disassembler_lines.size(), ImGui::GetTextLineHeightWithSpacing());

        while (clipper.Step())
        {
            for (int item = clipper.DisplayStart; item < clipper.DisplayEnd; item++)
            {
                DisassemblerLine line = disassembler_lines[item];

                if (line.symbol)
                {
                    bool dim = line.is_auto_symbol && config_debug.dis_dim_auto_symbols;
                    ImGui::TextColored(dim ? dim_green : green, "%s:", line.symbol->text);
                    continue;
                }

                ImGui::PushID(item);

                bool is_selected = (selected_address == line.address);

                if (ImGui::Selectable("", is_selected, ImGuiSelectableFlags_AllowDoubleClick))
                {
                    if (ImGui::IsMouseDoubleClicked(0) && line.record->jump)
                    {
                        request_goto_address(line.record->jump_address);
                    }
                    else if (is_selected)
                    {
                        selected_address = -1;
                        new_breakpoint_buffer[0] = 0;
                    }
                    else
                        selected_address = line.address;
                }

                bool enable_bg_color = false;
                ImVec4 bg_color;

                if (is_selected)
                {
                    ImGui::SetItemDefaultFocus();
                }
                else if (line.is_breakpoint && !ImGui::IsItemHovered())
                {
                    enable_bg_color = true;
                    bg_color = dark_red;
                }
                else if ((line.address == pc) && !ImGui::IsItemHovered())
                {
                    enable_bg_color = true;
                    bg_color = dark_yellow;
                }
                else if (line.record->subroutine && !ImGui::IsItemHovered())
                {
                    enable_bg_color = true;
                    if (config_emulator.theme == config_Theme_Light)
                        bg_color = ImGui::GetStyle().Colors[ImGuiCol_Header];
                    else
                        bg_color = dark_gray;
                }

                if (enable_bg_color)
                {
                    ImVec2 p_min = ImGui::GetItemRectMin();
                    ImVec2 p_max = ImGui::GetItemRectMax();
                    ImGui::GetWindowDrawList()->AddRectFilled(p_min, p_max, ImGui::GetColorU32(bg_color));
                }

                bool show_effective = config_debug.dis_effective_addresses == 2 ||
                    (config_debug.dis_effective_addresses == 1 && line.address == pc);
                EffectiveAddress effective = {};
                if (show_effective)
                    effective = resolve_effective_address(line.record);

                draw_context_menu(&line, show_effective ? &effective : NULL);

                ImVec4 color_segment = line.is_breakpoint ? red : magenta;
                ImVec4 color_addr = line.is_breakpoint ? red : cyan;
                ImVec4 color_mem = line.is_breakpoint ? red : (config_emulator.theme == config_Theme_Light ? gray : mid_gray);

                if (config_debug.dis_show_segment)
                {
                    ImGui::SameLine();
                    ImGui::TextColored(color_segment, "%s ", line.record->segment);
                }

                ImGui::SameLine();
                ImGui::TextColored(color_addr, "%04X", line.address);

                ImGui::SameLine();
                if (line.address == pc)
                {
                    ImGui::TextColored(yellow, "->");
                }
                else
                {
                    ImGui::TextColored(yellow, "  ");
                }

                ImGui::SameLine();
                draw_instruction_name(&line, line.address == pc);

                bool hovered = ImGui::IsItemHovered();
                if (config_debug.dis_show_mem || effective.valid)
                {
                    int padding = MAX(0, 28 - line.name_real_length);
                    ImGui::SameLine();
                    if (config_debug.dis_show_mem)
                    {
                        int width = effective.valid ? 9 : 0;
                        ImGui::TextColored(color_mem, "%*s;%-*s", padding, "", width, line.record->bytes);
                        padding = 0;
                    }

                    if (effective.valid)
                    {
                        ImVec4 color_value = line.is_breakpoint ? red : orange;
                        if (config_debug.dis_show_mem)
                            ImGui::SameLine();
                        ImGui::BeginGroup();
                        ImGui::TextColored(color_mem, "%*s; ", padding, "");
                        ImGui::SameLine(0, 0);
                        ImGui::TextColored(color_addr, "$%04X", effective.address);
                        if (!effective.jump)
                        {
                            ImGui::SameLine(0, 0);
                            if (effective.value >= 0)
                                ImGui::TextColored(color_value, " ($%02X)", effective.value);
                            else
                                ImGui::TextColored(color_mem, " (--)");
                        }
                        ImGui::EndGroup();
                        hovered |= ImGui::IsItemHovered();
                    }
                }

                if (hovered)
                {
                    if (!show_effective)
                        effective = resolve_effective_address(line.record);
                    if (line.tooltip_name || effective.valid)
                        draw_disassembler_tooltip(&line, effective);
                }

                bool is_ret = is_return_instruction(line.record->opcodes[0]);
                if (is_ret)
                {
                    ImVec4 separator_color;
                    if (config_emulator.theme == config_Theme_Light)
                        separator_color = ImGui::GetStyle().Colors[ImGuiCol_Separator];
                    else
                        separator_color = dark_green;
                    ImDrawList* draw_list = ImGui::GetWindowDrawList();
                    float y = ImGui::GetCursorScreenPos().y - ImGui::GetStyle().ItemSpacing.y * 0.5f;
                    draw_list->AddLineH(draw_list->GetClipRectMin().x, draw_list->GetClipRectMax().x,
                        y, ImGui::GetColorU32(separator_color), ImGui::GetStyle().SeparatorSize);
                }

                ImGui::PopID();
            }
        }
    }

    ImGui::EndChild();

    ImGui::PopStyleColor();
    ImGui::PopFont();
}

static void draw_memory_action(u16 address, int editor, bool mapping_changed)
{
    ImGui::BeginDisabled(editor < 0 || mapping_changed);
    if (ImGui::Selectable("Show in Memory Editor"))
    {
        symbol_message[0] = 0;
        gui_debug_memory_goto(editor, address);
    }
    ImGui::EndDisabled();

    if ((editor < 0 || mapping_changed) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        if (mapping_changed)
            ImGui::SetTooltip("The memory mapping changed. Reopen this menu.");
        else if (emu_get_core()->GetMemory()->GetDebugRegion(address) == Memory::DebugRegionHardware)
            ImGui::SetTooltip("$%04X is a hardware register.", address);
        else
            ImGui::SetTooltip("No matching memory editor for $%04X.", address);
    }
}

static void draw_context_menu(DisassemblerLine* line, const EffectiveAddress* effective)
{
    ImGui::PopFont();
    if (ImGui::BeginPopupContextItem())
    {
        selected_address = line->address;

        static EffectiveAddress target;
        static Memory::DebugRegion region;
        Memory* memory = emu_get_core()->GetMemory();
        if (ImGui::IsWindowAppearing())
        {
            target = effective ? *effective : resolve_effective_address(line->record);
            region = memory->GetDebugRegion(target.address);
        }

        if (ImGui::Selectable("Run To Cursor"))
        {
            gui_debug_runtocursor();
        }

        if (target.valid && !target.jump)
            draw_memory_action(target.address, target.editor, region != memory->GetDebugRegion(target.address));

        if (ImGui::Selectable("Add Bookmark..."))
        {
            gui_debug_add_bookmark();
        }

        if (ImGui::Selectable("Add Symbol..."))
        {
            gui_debug_add_symbol();
        }

        if (ImGui::Selectable("Toggle Breakpoint"))
        {
            gui_debug_toggle_breakpoint();
        }

        ImGui::EndPopup();
    }
    ImGui::PushFont(gui_default_font);
}

static void add_fixed_symbol(u16 address, const char* symbol)
{
    if (!IsValidPointer(symbol) || (symbol[0] == 0))
        return;

    DebugSymbol* existing = fixed_symbols[address];
    if (IsValidPointer(existing))
    {
        for (size_t i = 0; i < fixed_symbol_list.size(); i++)
        {
            if (fixed_symbol_list[i].symbol == existing)
            {
                fixed_symbol_list.erase(fixed_symbol_list.begin() + i);
                break;
            }
        }
        SafeDelete(fixed_symbols[address]);
    }

    DebugSymbol* new_symbol = new DebugSymbol;
    new_symbol->address = address;
    snprintf(new_symbol->text, 64, "%s", symbol);

    fixed_symbols[address] = new_symbol;

    SymbolEntry entry;
    entry.symbol = new_symbol;
    entry.is_fixed = true;
    fixed_symbol_list.push_back(entry);
    symbols_dirty = true;
}

static bool parse_symbol_address_u32(const std::string& address_string, u32* address)
{
    if (address_string.empty())
        return false;

    return parse_hex_with_prefix(address_string, address);
}

static bool parse_symbol_address(const std::string& address_string, u16* address)
{
    u32 address32 = 0;
    if (!parse_symbol_address_u32(address_string, &address32) || (address32 > 0xFFFF))
        return false;

    *address = (u16)address32;
    return true;
}

static bool is_nm_symbol_type(char type)
{
    switch (type)
    {
        case 'T':
        case 't':
        case 'D':
        case 'd':
        case 'B':
        case 'b':
        case 'R':
        case 'r':
        case 'A':
        case 'a':
        case 'S':
        case 's':
            return true;
        default:
            return false;
    }
}

static bool is_symbol_name_visible(const std::string& symbol)
{
    if (symbol.empty() || (symbol[0] == '$'))
        return false;

    if ((symbol.length() > 4) && (symbol.rfind("__rc", 0) == 0))
    {
        for (size_t i = 4; i < symbol.length(); i++)
        {
            if ((symbol[i] < '0') || (symbol[i] > '9'))
                return true;
        }
        return false;
    }

    return true;
}

static bool file_range_valid(size_t file_size, size_t offset, size_t size)
{
    return (offset <= file_size) && (size <= (file_size - offset));
}

static bool read_elf_section(const std::vector<u8>& data, size_t section_header_offset, ElfSection* section)
{
    if (!file_range_valid(data.size(), section_header_offset, 40))
        return false;

    const u8* header = &data[section_header_offset];
    section->type = read_u32_le(header + 4);
    section->offset = read_u32_le(header + 16);
    section->size = read_u32_le(header + 20);
    section->link = read_u32_le(header + 24);
    section->entry_size = read_u32_le(header + 36);
    return true;
}

static const char* get_elf_string(const std::vector<u8>& data, size_t string_offset, size_t string_size, u32 name_offset)
{
    if (name_offset >= string_size)
        return NULL;

    size_t offset = string_offset + name_offset;
    if (!file_range_valid(data.size(), offset, 1))
        return NULL;

    size_t end = string_offset + string_size;
    for (size_t i = offset; i < end; i++)
    {
        if (data[i] == 0)
            return (const char*)&data[offset];
    }

    return NULL;
}

static bool load_llvm_mos_elf_symbols(const char* file_path)
{
    std::ifstream file;
    open_ifstream_utf8(file, file_path, std::ios::in | std::ios::binary);

    if (!file.is_open())
        return false;

    file.seekg(0, std::ios::end);
    std::streamoff file_size = file.tellg();
    if (file_size <= 0)
        return false;

    std::vector<u8> data((size_t)file_size);
    file.seekg(0, std::ios::beg);
    file.read((char*)&data[0], (std::streamsize)file_size);
    if (!file)
        return false;

    if (data.size() < 52)
        return false;

    if ((data[0] != 0x7F) || (data[1] != 'E') || (data[2] != 'L') || (data[3] != 'F'))
        return false;
    if ((data[4] != 1) || (data[5] != 1))
        return false;

    u16 machine = read_u16_le(&data[18]);
    if (machine != 0x1966)
        return false;

    u32 section_header_offset = read_u32_le(&data[32]);
    u16 section_header_size = read_u16_le(&data[46]);
    u16 section_count = read_u16_le(&data[48]);
    if ((section_header_offset == 0) || (section_header_size < 40) || (section_count == 0))
        return false;
    if (!file_range_valid(data.size(), section_header_offset, (size_t)section_header_size * section_count))
        return false;

    Log("Loading llvm-mos ELF symbols %s", file_path);

    std::vector<ElfSection> sections(section_count);
    for (u16 i = 0; i < section_count; i++)
    {
        if (!read_elf_section(data, (size_t)section_header_offset + ((size_t)section_header_size * i), &sections[i]))
            return false;
    }

    int symbols_loaded = 0;

    for (u16 section_index = 0; section_index < section_count; section_index++)
    {
        ElfSection& symbols = sections[section_index];
        if ((symbols.type != 2) && (symbols.type != 11))
            continue;

        if ((symbols.link >= section_count) || (symbols.entry_size < 16))
            continue;
        if (!file_range_valid(data.size(), symbols.offset, symbols.size))
            continue;

        ElfSection& strings = sections[symbols.link];
        if (!file_range_valid(data.size(), strings.offset, strings.size))
            continue;

        u32 symbol_count = symbols.size / symbols.entry_size;
        for (u32 i = 0; i < symbol_count; i++)
        {
            size_t symbol_offset = symbols.offset + ((size_t)i * symbols.entry_size);
            if (!file_range_valid(data.size(), symbol_offset, 16))
                continue;

            const u8* elf_symbol = &data[symbol_offset];
            u32 name_offset = read_u32_le(elf_symbol);
            u32 value = read_u32_le(elf_symbol + 4);
            u8 type = elf_symbol[12] & 0x0F;
            u16 section = read_u16_le(elf_symbol + 14);

            if ((name_offset == 0) || (section == 0) || (value > 0xFFFF))
                continue;
            if ((type != 0) && (type != 1) && (type != 2))
                continue;

            const char* name = get_elf_string(data, strings.offset, strings.size, name_offset);
            if (!IsValidPointer(name))
                continue;

            std::string symbol(name);
            if (!is_symbol_name_visible(symbol))
                continue;

            add_fixed_symbol((u16)value, symbol.c_str());
            symbols_loaded++;
        }
    }

    Debug("Loaded %d llvm-mos ELF symbols", symbols_loaded);
    UNUSED(symbols_loaded);
    return true;
}

static void add_symbol(const char* line)
{
    Debug("Loading symbol %s", line);

    std::string str(line);

    // Clean up the string
    str.erase(std::remove(str.begin(), str.end(), '\r'), str.end());
    str.erase(std::remove(str.begin(), str.end(), '\n'), str.end());
    std::replace(str.begin(), str.end(), '\t', ' ');

    // Trim leading/trailing whitespace
    size_t first = str.find_first_not_of(' ');
    if (std::string::npos == first)
        str = "";
    else
    {
        size_t last = str.find_last_not_of(' ');
        str = str.substr(first, (last - first + 1));
    }

    // Remove comments
    std::size_t comment = str.find(";");
    if (comment != std::string::npos)
        str = str.substr(0, comment);

    // Tokenize the string
    std::vector<std::string> tokens;
    std::istringstream iss(str);
    std::string token;
    while (iss >> token) {
        tokens.push_back(token);
    }

    // Need at least 2 tokens (address and symbol) for valid format
    if (tokens.size() >= 2)
    {
        std::string addr_str;
        std::string symbol;

        // Handle different formats
        if ((tokens.size() == 3) && (tokens[0] == "al"))
        {
            // cc65 VICE label file
            // al <address> <symbolname>

            addr_str = tokens[1];

            if (tokens[2][0] == '.')
                symbol = tokens[2].substr(1);
            else
                symbol = tokens[2];
        }
        else if ((tokens.size() >= 3) && (tokens[0] == "add_label"))
        {
            // llvm-mos vicelbl output
            // add_label <address> <symbolname>

            addr_str = tokens[1];

            if (tokens[2][0] == '.')
                symbol = tokens[2].substr(1);
            else
                symbol = tokens[2];
        }
        else if ((tokens.size() == 3) && (tokens[1] == "EQU"))
        {
            // lyxass equ file
            // <symbolname> EQU $<address>

            symbol = tokens[0];

            if (tokens[2][0] == '$')
                addr_str = tokens[2].substr(1);
            else
                addr_str = tokens[2];
        }
        else if ((tokens.size() >= 3) && (tokens[1].length() == 1) && is_nm_symbol_type(tokens[1][0]))
        {
            // llvm-nm output
            // <address> <type> <symbolname>

            u32 address32 = 0;
            if (parse_symbol_address_u32(tokens[0], &address32) && (address32 <= 0xFFFF) && is_symbol_name_visible(tokens[2]))
            {
                addr_str = tokens[0];
                symbol = tokens[2];
            }
        }
        else if ((tokens.size() == 3))
        {
            if (tokens[0] == "00")
            {
                // mads label file
                // <bank> <address> <symbolname>

                addr_str = tokens[1];

                if (tokens[2].rfind("LYNX.", 0) == 0)
                    symbol = tokens[2].substr(5);
            }
            else if (tokens[1] == "=")
            {
                // mads hea file
                // <symbolname> = $<address>

                if (tokens[0].rfind("LYNX.", 0) == 0)
                    symbol = tokens[0].substr(5);

                if (tokens[2][0] == '$')
                    addr_str = tokens[2].substr(1);
                else
                    addr_str = tokens[2];
            }
        }
        else if (tokens.size() == 2)
        {
            //<address> <symbolname>

            addr_str = tokens[0];

            if (tokens[1][0] == '.')
                symbol = tokens[1].substr(1);
            else
                symbol = tokens[1];
        }

        // Parse address
        u16 address_value = 0;
        if (parse_symbol_address(addr_str, &address_value))
            add_fixed_symbol(address_value, symbol.c_str());
    }
}

static void add_breakpoint()
{
    bool read = new_breakpoint_read;
    bool write = new_breakpoint_write;
    bool execute = new_breakpoint_execute;

    if (emu_get_core()->GetM6502()->AddBreakpoint(new_breakpoint_buffer, read, write, execute))
        new_breakpoint_buffer[0] = 0;
}

static void request_goto_address(u16 address)
{
    symbol_message[0] = 0;
    goto_request = GotoAddress;
    goto_address_target = address;
}

static void request_symbol_address(u16 address, bool decode)
{
    config_debug.show_disassembler = true;
    reveal_disassembler = true;
    goto_back_requested = false;
    goto_address_target = address;
    symbol_message[0] = 0;
    goto_request = decode ? GotoDecodeSymbol : GotoSymbol;

    if (!decode && !emu_get_core()->GetM6502()->ResolveDisassemblerAddress(address, false))
    {
        goto_request = GotoNone;
        emu_debug_pc_changed = false;
        show_missing_symbol(address);
    }
}

static void show_missing_symbol(u16 address)
{
    if (get_address_editor(address) < 0)
        snprintf(symbol_message, sizeof(symbol_message), "$%04X is not mapped to RAM or BIOS.", address);
    else
        snprintf(symbol_message, sizeof(symbol_message),
            "No instruction at $%04X. Double-click to decode while stopped or right-click to view memory.", address);
}

void gui_debug_goto_address(u16 address)
{
    request_goto_address(address);
}

static bool is_return_instruction(u8 opcode)
{
    switch (opcode)
    {
        case 0x60: // RTS
        case 0x40: // RTI
            return true;
        default:
            return false;
    }
}

static int get_address_editor(u16 address)
{
    Memory::DebugRegion region = emu_get_core()->GetMemory()->GetDebugRegion(address);
    if (region == Memory::DebugRegionRAM)
        return MEMORY_EDITOR_RAM;
    if (region == Memory::DebugRegionBIOS)
        return MEMORY_EDITOR_BIOS;
    return -1;
}

static int peek_address(Memory* memory, u16 address, bool write = false)
{
    if (write && address == 0xFFF9)
        return -1;

    if (address >= 0xFE00 && memory->GetDebugRegion(address) == Memory::DebugRegionUnavailable)
        return -1;

    if (address >= 0xFC00 && address < 0xFE00 && memory->GetDebugRegion(address) == Memory::DebugRegionHardware)
    {
        bool readable = address <= SUZY_PROCADRH ||
            (address >= MIKEY_TIM0BKUP && address <= MIKEY_AUD3MISC) ||
            (address >= MIKEY_GREEN0 && address <= MIKEY_BLUEREDF);

        if (!write && !readable)
        {
            readable = (address >= 0xFC40 && address <= 0xFC6F) ||
                address == SUZY_SUZYHREV || address == SUZY_SPRSYS ||
                (address >= SUZY_JOYSTICK && address <= SUZY_RCART1) ||
                address == MIKEY_INTRST || address == MIKEY_INTSET || address == MIKEY_AUDIN ||
                address == MIKEY_MIKEYHREV || (address >= MIKEY_IODAT && address <= MIKEY_SERDAT);
        }

        if ((address >= MIKEY_ATTEN_A && address <= MIKEY_MPAN) || address == MIKEY_MSTEREO)
            readable = emu_get_core()->GetMedia()->GetConsoleType() == GLYNX_CONSOLE_MODEL_II;

        if (!readable)
            return -1;
    }

    return memory->Read<true>(address);
}

static EffectiveAddress resolve_effective_address(const GLYNX_Disassembler_Record* record)
{
    EffectiveAddress result = {};
    u8 opcode = record->opcodes[0];
    bool bit_branch = (opcode & 0x0F) == 0x0F;
    if (!bit_branch && (!record->has_operand_address || record->jump))
        return result;

    if (record->size != (record->operand_is_zp ? 2 : 3))
        return result;

    Memory* memory = emu_get_core()->GetMemory();
    for (int i = 0; i < record->size; i++)
    {
        if (peek_address(memory, (u16)(record->address + i)) != record->opcodes[i])
            return result;
    }

    M6502::M6502_State* cpu = emu_get_core()->GetM6502()->GetState();
    result.base = bit_branch ? record->opcodes[1] : record->operand_address;
    result.jump = opcode == 0x6C || opcode == 0x7C;
    switch (opcode)
    {
        case 0x01: case 0x21: case 0x41: case 0x61: case 0x81: case 0xA1: case 0xC1: case 0xE1:
        case 0x7C:
            result.indirect = true;
            result.index = 'X';
            break;
        case 0x11: case 0x31: case 0x51: case 0x71: case 0x91: case 0xB1: case 0xD1: case 0xF1:
            result.indirect = true;
            result.index = 'Y';
            break;
        case 0x12: case 0x32: case 0x52: case 0x72: case 0x92: case 0xB2: case 0xD2: case 0xF2:
        case 0x6C:
            result.indirect = true;
            break;
        case 0x15: case 0x16: case 0x34: case 0x35: case 0x36: case 0x55: case 0x56: case 0x74:
        case 0x75: case 0x76: case 0x94: case 0x95: case 0xB4: case 0xB5: case 0xD5: case 0xD6:
        case 0xF5: case 0xF6:
        case 0x1D: case 0x1E: case 0x3C: case 0x3D: case 0x3E: case 0x5D: case 0x5E: case 0x7D:
        case 0x7E: case 0x9D: case 0x9E: case 0xBC: case 0xBD: case 0xDD: case 0xDE: case 0xFD:
        case 0xFE:
            result.index = 'X';
            break;
        case 0x96: case 0xB6:
        case 0x19: case 0x39: case 0x59: case 0x79: case 0x99: case 0xB9: case 0xBE: case 0xD9: case 0xF9:
            result.index = 'Y';
            break;
    }

    if (result.index)
        result.offset = result.index == 'X' ? cpu->X.GetValue() : cpu->Y.GetValue();

    u16 mask = record->operand_is_zp ? 0xFF : 0xFFFF;
    if (result.indirect)
    {
        result.pointer = (result.base + (result.index == 'X' ? result.offset : 0)) & mask;
        int low = peek_address(memory, result.pointer);
        int high = peek_address(memory, (result.pointer + 1) & mask);
        if (low < 0 || high < 0)
            return result;
        result.base = (u16)(low | (high << 8));
        result.address = result.base + (result.index == 'Y' ? result.offset : 0);
    }
    else
        result.address = (result.base + result.offset) & mask;

    result.valid = true;
    result.value = -1;
    if (result.jump)
        return result;

    result.editor = get_address_editor(result.address);
    if (result.editor != MEMORY_EDITOR_RAM)
    {
        switch (opcode)
        {
            case 0x81: case 0x8C: case 0x8D: case 0x8E: case 0x91: case 0x92: case 0x99:
            case 0x9C: case 0x9D: case 0x9E:
                if (result.editor == MEMORY_EDITOR_BIOS)
                {
                    result.shadow_ram = true;
                    result.editor = MEMORY_EDITOR_RAM;
                    result.value = memory->GetRAM()[result.address];
                }
                else
                    result.value = peek_address(memory, result.address, true);
                return result;
            case 0x0C: case 0x1C: case 0x0E: case 0x1E: case 0x2E: case 0x3E: case 0x4E: case 0x5E:
            case 0x6E: case 0x7E: case 0xCE: case 0xDE: case 0xEE: case 0xFE:
                if (result.editor == MEMORY_EDITOR_BIOS)
                    result.editor = -1;
                else
                    result.value = peek_address(memory, result.address, true);
                return result;
        }
    }

    result.value = peek_address(memory, result.address);
    return result;
}

static void draw_disassembler_tooltip(DisassemblerLine* line, const EffectiveAddress& effective)
{
    ImGui::BeginTooltip();
    if (line->tooltip_name)
        TextColoredEx("%s%s%s = %s$%04X", line->tooltip_color, line->tooltip_name, c_white.c_str(),
            c_cyan.c_str(), line->tooltip_address);

    if (effective.valid)
    {
        if (effective.indirect)
            ImGui::Text("Pointer $%04X = $%04X", effective.pointer, effective.base);
        else if (effective.index && !line->tooltip_name)
            ImGui::Text("Base = $%04X", effective.base);
        if (effective.index)
            ImGui::Text("%c = $%02X", effective.index, effective.offset);

        if (!line->tooltip_name || effective.indirect || effective.index ||
            effective.shadow_ram || effective.address != line->tooltip_address)
        {
            bool manual = false;
            const char* name = gui_debug_get_symbol_name(effective.address, &manual);
            const char* label = effective.jump ? "Destination" : (effective.shadow_ram ? "RAM" : "Address");
            ImGui::TextColored(cyan, "%s = $%04X", label, effective.address);
            if (name && (manual || config_debug.dis_show_auto_symbols))
            {
                ImGui::SameLine();
                ImGui::TextColored(green, "%s", name);
            }
        }
    }

    if (effective.valid && !effective.jump && effective.value < 0)
        ImGui::TextDisabled("Value unavailable");
    else if (effective.valid && effective.value >= 0)
    {
        u8 value = (u8)effective.value;
        ImGui::Separator();
        ImGui::TextColored(orange, "Hex: ");
        ImGui::SameLine(0, 0);
        ImGui::TextColored(white, "$%02X", value);
        ImGui::TextColored(orange, "Dec: ");
        ImGui::SameLine(0, 0);
        ImGui::TextColored(white, "%u (%d)", value, (s8)value);
        ImGui::TextColored(orange, "Bin: ");
        ImGui::SameLine(0, 0);
        ImGui::TextColored(white, BYTE_TO_BINARY_PATTERN_SPACED, BYTE_TO_BINARY(value));
        ImGui::TextColored(orange, "Ascii: ");
        ImGui::SameLine(0, 0);
        ImGui::TextColored(white, "%c", (value >= 32 && value < 127) ? value : '.');
    }

    ImGui::EndTooltip();
}

static void set_disassembler_tooltip(DisassemblerLine* line, const char* color, const char* name, u16 address)
{
    line->tooltip_name = name;
    line->tooltip_color = color;
    line->tooltip_address = address;
}

static bool replace_operand_in_string(GLYNX_Disassembler_Record* record, std::string& instr, const char* replacement_text)
{
    if (record->operand_length <= 0)
        return false;

    if ((record->operand_offset < 0) || ((record->operand_offset + record->operand_length) > (int)instr.length()))
        return false;

    instr.replace(record->operand_offset, record->operand_length, replacement_text);
    return true;
}

static void add_assembler_definition(std::vector<AssemblerLabelDefinition>& definitions, const char* name, u16 address)
{
    if (name == NULL)
        return;

    for (size_t i = 0; i < definitions.size(); i++)
    {
        if (definitions[i].address == address && strcmp(definitions[i].name, name) == 0)
            return;
    }

    AssemblerLabelDefinition definition;
    strncpy_fit(definition.name, name, sizeof(definition.name));
    definition.address = address;
    definitions.push_back(definition);
}

static void add_assembler_label_definition(std::vector<AssemblerLabelDefinition>& definitions, const char* label, u16 address)
{
    if (label == NULL)
        return;

    char name[64];
    snprintf(name, sizeof(name), "%s_%04X", label, address);
    add_assembler_definition(definitions, name, address);
}

static bool symbol_label_is_exported(const char* name, u16 address)
{
    if (name == NULL)
        return false;

    for (size_t i = 0; i < disassembler_lines.size(); i++)
    {
        DisassemblerLine& line = disassembler_lines[i];
        if (line.symbol && line.address == address && strcmp(line.symbol->text, name) == 0)
            return true;
    }

    return false;
}

static void write_assembler_header(FILE* file)
{
    switch (config_debug.dis_syntax)
    {
        case GLYNX_Disassembler_Syntax_CC65:
            fprintf(file, ".setcpu \"65C02\"\n\n");
            break;
        case GLYNX_Disassembler_Syntax_MADS:
            fprintf(file, "    opt c+\n\n");
            break;
        default:
            break;
    }
}

static void write_assembler_label_definitions(FILE* file, const std::vector<AssemblerLabelDefinition>& definitions)
{
    for (size_t i = 0; i < definitions.size(); i++)
    {
        if (config_debug.dis_syntax == GLYNX_Disassembler_Syntax_LYXASS)
            fprintf(file, "%s EQU $%04X\n", definitions[i].name, definitions[i].address);
        else
            fprintf(file, "%s = $%04X\n", definitions[i].name, definitions[i].address);
    }

    if (!definitions.empty())
        fprintf(file, "\n");
}

static bool get_record_operand(GLYNX_Disassembler_Record* record, u16* out_address, bool* out_is_zp)
{
    if (record->jump)
    {
        *out_address = record->jump_address;
        *out_is_zp = false;
        return true;
    }
    else if (record->has_operand_address)
    {
        *out_address = record->operand_address;
        *out_is_zp = record->operand_is_zp;
        return true;
    }
    return false;
}

bool gui_debug_resolve_symbol(GLYNX_Disassembler_Record* record, std::string& instr, const char* color, const char* original_color, const char** out_name, u16* out_address)
{
    u16 lookup_address = 0;
    bool is_zp = false;

    if (!get_record_operand(record, &lookup_address, &is_zp))
        return false;

    DebugSymbol* symbol = fixed_symbols[lookup_address];
    if (IsValidPointer(symbol))
    {
        std::string replacement = std::string(color) + symbol->text + original_color;
        if (replace_operand_in_string(record, instr, replacement.c_str()))
        {
            if (out_name) *out_name = symbol->text;
            if (out_address) *out_address = lookup_address;
            return true;
        }
    }

    return false;
}

bool gui_debug_resolve_label(GLYNX_Disassembler_Record* record, std::string& instr, const char* color, const char* original_color, const char** out_name, u16* out_address)
{
    u16 lookup_address = 0;
    bool is_zp = false;

    if (get_record_operand(record, &lookup_address, &is_zp))
    {
        for (int i = 0; i < k_debug_label_count; i++)
        {
            if (k_debug_labels[i].address == lookup_address)
            {
                char label_address[5];
                snprintf(label_address, 5, "%04X", lookup_address);
                std::string replacement = std::string(color) + k_debug_labels[i].label + "_" + label_address + original_color;
                if (replace_operand_in_string(record, instr, replacement.c_str()))
                {
                    if (out_name) *out_name = k_debug_labels[i].label;
                    if (out_address) *out_address = lookup_address;
                    return true;
                }
            }
        }
    }

    return false;
}

static void replace_symbols(DisassemblerLine* line, const char* jump_color, const char* operand_color, const char* auto_color, const char* original_color)
{
    std::string instr = line->record->name;
    const char* color = line->record->jump ? jump_color : operand_color;
    const char* resolved_name = NULL;
    u16 resolved_address = 0;

    if (gui_debug_resolve_symbol(line->record, instr, color, original_color, &resolved_name, &resolved_address))
    {
        snprintf(line->name_enhanced, sizeof(line->name_enhanced), "%s", instr.c_str());
        set_disassembler_tooltip(line, color, resolved_name, resolved_address);
        return;
    }

    if (!config_debug.dis_show_auto_symbols)
        return;

    if (!line->record->jump)
        return;

    u16 lookup_address = 0;
    bool is_zp = false;

    if (!get_record_operand(line->record, &lookup_address, &is_zp))
        return;

    DebugSymbol* dynamic_symbol = dynamic_symbols[lookup_address];

    const char* auto_symbol_text = NULL;
    if (IsValidPointer(dynamic_symbol))
    {
        auto_symbol_text = dynamic_symbol->text;
    }
    else
    {
        GLYNX_Disassembler_Record* target = emu_get_core()->GetMemory()->GetDisassemblerRecord(lookup_address);
        if (IsValidPointer(target) && target->auto_symbol[0] != 0)
            auto_symbol_text = target->auto_symbol;
    }

    if (auto_symbol_text != NULL)
    {
        std::string replacement = std::string(auto_color) + auto_symbol_text + original_color;
        if (replace_operand_in_string(line->record, instr, replacement.c_str()))
        {
            snprintf(line->name_enhanced, sizeof(line->name_enhanced), "%s", instr.c_str());
            set_disassembler_tooltip(line, auto_color, auto_symbol_text, lookup_address);
        }
    }
}

static bool collect_assembler_symbol_definition(DisassemblerLine* line, std::vector<AssemblerLabelDefinition>& definitions)
{
    std::string instr = line->record->name;
    const char* resolved_name = NULL;
    u16 resolved_address = 0;

    if (gui_debug_resolve_symbol(line->record, instr, "", "", &resolved_name, &resolved_address))
    {
        if (!symbol_label_is_exported(resolved_name, resolved_address))
            add_assembler_definition(definitions, resolved_name, resolved_address);
        return true;
    }

    if (!config_debug.dis_show_auto_symbols)
        return false;

    if (!line->record->jump)
        return false;

    u16 lookup_address = 0;
    bool is_zp = false;

    if (!get_record_operand(line->record, &lookup_address, &is_zp))
        return false;

    DebugSymbol* dynamic_symbol = dynamic_symbols[lookup_address];
    const char* auto_symbol_text = NULL;

    if (IsValidPointer(dynamic_symbol))
    {
        auto_symbol_text = dynamic_symbol->text;
    }
    else
    {
        GLYNX_Disassembler_Record* target = emu_get_core()->GetMemory()->GetDisassemblerRecord(lookup_address);
        if (IsValidPointer(target) && target->auto_symbol[0] != 0)
            auto_symbol_text = target->auto_symbol;
    }

    if (auto_symbol_text != NULL)
    {
        if (replace_operand_in_string(line->record, instr, auto_symbol_text))
        {
            if (!symbol_label_is_exported(auto_symbol_text, lookup_address))
                add_assembler_definition(definitions, auto_symbol_text, lookup_address);
            return true;
        }
    }

    return false;
}

static bool collect_assembler_label_definition(DisassemblerLine* line, std::vector<AssemblerLabelDefinition>& definitions)
{
    std::string instr = line->record->name;
    const char* resolved_name = NULL;
    u16 resolved_address = 0;

    if (gui_debug_resolve_label(line->record, instr, "", "", &resolved_name, &resolved_address))
    {
        add_assembler_label_definition(definitions, resolved_name, resolved_address);
        return true;
    }

    return false;
}

static bool replace_labels(DisassemblerLine* line, const char* color, const char* original_color)
{
    std::string instr = line->record->name;
    const char* resolved_name = NULL;
    u16 resolved_address = 0;

    if (gui_debug_resolve_label(line->record, instr, color, original_color, &resolved_name, &resolved_address))
    {
        snprintf(line->name_enhanced, sizeof(line->name_enhanced), "%s", instr.c_str());
        if (!line->tooltip_name)
            set_disassembler_tooltip(line, color, resolved_name, resolved_address);
        return true;
    }

    return false;
}

static void draw_instruction_name(DisassemblerLine* line, bool is_pc)
{
    const char* name_color;
    const char* operands_color;
    const char* symbol_color;
    const char* label_color;
    const char* extra_color;

    if (is_pc)
    {
        name_color = c_yellow;
        operands_color = c_yellow;
        symbol_color = c_yellow;
        label_color = c_yellow;
        extra_color = c_yellow;
    }
    else if (line->is_breakpoint)
    {
        name_color = c_red;
        operands_color = c_red;
        symbol_color = c_red;
        label_color = c_red;
        extra_color = c_red;
    }
    else
    {
        name_color = c_white;
        operands_color = c_brown;
        symbol_color = c_green;
        label_color = c_orange;
        extra_color = c_blue;
    }

    if (config_debug.dis_replace_symbols)
    {
        const char* auto_symbol_color = config_debug.dis_dim_auto_symbols ? c_dim_green : symbol_color;
        replace_symbols(line, symbol_color, label_color, auto_symbol_color, operands_color);
    }

    if (config_debug.dis_replace_labels)
    {
        replace_labels(line, label_color, operands_color);
    }

    std::string instr = line->name_enhanced;
    size_t pos = instr.find("{n}");
    if (pos != std::string::npos)
        instr.replace(pos, 3, name_color);
    pos = instr.find("{e}");
    if (pos != std::string::npos)
        instr.replace(pos, 3, extra_color);
    pos = instr.find("{o}");
    if (pos != std::string::npos)
        instr.replace(pos, 3, operands_color);

    ImGui::BeginGroup();
    line->name_real_length = TextColoredEx("%s%s", name_color, instr.c_str());
    ImGui::EndGroup();
}

static void disassembler_menu(void)
{
    ImGui::BeginMenuBar();

    if (ImGui::BeginMenu("File"))
    {
        if (ImGui::MenuItem("Save All Disassembled Code As..."))
        {
            gui_file_dialog_save_disassembler(true);
        }

        if (ImGui::MenuItem("Save Current View As..."))
        {
            gui_file_dialog_save_disassembler(false);
        }

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("View"))
    {
        ImGui::MenuItem("Opcodes", NULL, &config_debug.dis_show_mem);
        ImGui::MenuItem("Symbols", NULL, &config_debug.dis_show_symbols);
        ImGui::MenuItem("Segment", NULL, &config_debug.dis_show_segment);

        if (ImGui::BeginMenu("Effective Addresses"))
        {
            ImGui::SetNextItemWidth(ImGui::CalcTextSize("Current Instruction").x + ImGui::GetFrameHeight() * 2);
            ImGui::Combo("##effective_addresses", &config_debug.dis_effective_addresses,
                "Off\0Current Instruction\0All Instructions\0\0");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Uses current registers and memory for every instruction.\n"
                    "Earlier instructions in the listing are not simulated.");
            ImGui::EndMenu();
        }

        ImGui::Separator();

        if (ImGui::BeginMenu("Syntax"))
        {
            static const char* syntax_names[GLYNX_Disassembler_Syntax_Count] = { GLYNX_TITLE, "cc65", "lyxass", "mads" };

            for (int i = 0; i < GLYNX_Disassembler_Syntax_Count; i++)
            {
                if (ImGui::MenuItem(syntax_names[i], NULL, config_debug.dis_syntax == i))
                {
                    config_debug.dis_syntax = i;
                    emu_set_disassembler_syntax(i);
                }
            }

            ImGui::Separator();
            ImGui::TextDisabled("Reload ROM to apply");
            ImGui::EndMenu();
        }

        ImGui::Separator();

        if (ImGui::BeginMenu("Decode Ahead"))
        {
            ImGui::PushItemWidth(200.0f);
            ImGui::SliderInt("##lookahead", &config_debug.dis_look_ahead_count, 0, 100, "%d instructions");
            ImGui::PopItemWidth();
            ImGui::EndMenu();
        }

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Go"))
    {
        if (ImGui::MenuItem("Back", config_hotkeys[config_HotkeyIndex_DebugGoBack].str))
        {
            gui_debug_go_back();
        }

        if (ImGui::MenuItem("Go To PC"))
        {
            M6502* processor = emu_get_core()->GetM6502();
            M6502::M6502_State* proc_state = processor->GetState();
            u16 pc = proc_state->PC.GetValue();
            request_goto_address(pc);
        }

        if (ImGui::BeginMenu("Go To Address..."))
        {
            bool go = false;
            ImGui::PushItemWidth(45);
            if (ImGui::InputTextWithHint("##goto_address", "XXXX", goto_address, IM_ARRAYSIZE(goto_address), ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase))
                go = true;

            ImGui::PopItemWidth();
            ImGui::SameLine();
            if (ImGui::Button("Go!", ImVec2(40, 0)))
                go = true;

            if (go)
            {
                u16 address_value = 0;
                if (parse_hex_string(goto_address, strlen(goto_address), &address_value))
                {
                    request_goto_address(address_value);
                }
                goto_address[0] = 0;
            }

            ImGui::EndMenu();
        }

        ImGui::EndMenu();
    }


    if (ImGui::BeginMenu("Run"))
    {
        if (ImGui::MenuItem("Start", config_hotkeys[config_HotkeyIndex_DebugContinue].str))
        {
            emu_debug_continue();
        }

        if (ImGui::MenuItem("Stop", config_hotkeys[config_HotkeyIndex_DebugBreak].str))
        {
            emu_debug_break();
        }

        if (ImGui::MenuItem("Step Over", config_hotkeys[config_HotkeyIndex_DebugStepOver].str))
        {
            emu_debug_step_over();
        }

        if (ImGui::MenuItem("Step Into", config_hotkeys[config_HotkeyIndex_DebugStepInto].str))
        {
            emu_debug_step_into();
        }

        if (ImGui::MenuItem("Step Out", config_hotkeys[config_HotkeyIndex_DebugStepOut].str))
        {
            emu_debug_step_out();
        }

        if (ImGui::MenuItem("Step Frame", config_hotkeys[config_HotkeyIndex_DebugStepFrame].str))
        {
            emu_debug_step_frame();
            gui_debug_memory_step_frame();
        }

        if (ImGui::MenuItem("Run to Cursor", config_hotkeys[config_HotkeyIndex_DebugRunToCursor].str))
        {
            gui_debug_runtocursor();
        }

        if (ImGui::MenuItem("Reset", config_hotkeys[config_HotkeyIndex_Reset].str))
        {
            gui_action_reset();
        }

        ImGui::Separator();

        ImGui::MenuItem("Skip IRQs on Step Into", NULL, &config_debug.step_skip_interrupts);

        ImGui::Separator();

        if (ImGui::BeginMenu("Run To Address..."))
        {
            bool go = false;
            ImGui::PushItemWidth(45);
            if (ImGui::InputTextWithHint("##runto_address", "XXXX", runto_address, IM_ARRAYSIZE(runto_address), ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase))
                go = true;

            ImGui::PopItemWidth();
            ImGui::SameLine();
            if (ImGui::Button("Run!", ImVec2(50, 0)))
                go = true;

            if (go)
            {
                u16 address_value = 0;
                if (parse_hex_string(runto_address, strlen(runto_address), &address_value))
                {
                    gui_debug_runto_address(address_value);
                }
                runto_address[0] = 0;
            }

            ImGui::EndMenu();
        }

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Breakpoints"))
    {
        ImGui::MenuItem("Breakpoints Window", NULL, &config_debug.show_breakpoints);

        ImGui::Separator();

        if (ImGui::MenuItem("Toggle Selected Line", config_hotkeys[config_HotkeyIndex_DebugBreakpoint].str))
        {
            gui_debug_toggle_breakpoint();
        }

        ImGui::Separator();

        if (ImGui::BeginMenu("IRQs"))
        {
            for (int i = 0; i < 8; i++)
            {
                char irq[32];
                snprintf(irq, 32, "Break on IRQ %d", i);
                ImGui::MenuItem(irq, 0, &emu_debug_irq_breakpoints[i]);
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("BRK #n"))
        {
            ImGui::MenuItem("Pause on BRK #n", NULL, &config_debug.pause_on_brk);

            ImGui::AlignTextToFramePadding();
            ImGui::Text("#n");
            ImGui::SameLine();
            u8 brk_value = (u8)(config_debug.pause_on_brk_value & 0xFF);
            u8 step = 1;
            u8 step_fast = 16;
            ImGui::PushItemWidth(80.0f);
            if (ImGui::InputScalar("##brk_value", ImGuiDataType_U8, &brk_value, &step, &step_fast, "%02X", ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase))
                config_debug.pause_on_brk_value = brk_value;
            ImGui::PopItemWidth();

            ImGui::MenuItem("Trigger IRQ", NULL, &config_debug.pause_on_brk_trigger_irq);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("When disabled, matching BRK #n pauses and runs as NOP");
            ImGui::EndMenu();
        }

        ImGui::Separator();

        if (ImGui::MenuItem("Remove All"))
        {
            gui_debug_reset_breakpoints();
        }

        ImGui::MenuItem("Disable All", 0, &emu_debug_disable_breakpoints);

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Bookmarks"))
    {
        if (ImGui::MenuItem("Add Bookmark..."))
        {
            gui_debug_add_bookmark();
        }

        if (ImGui::MenuItem("Remove All"))
        {
            bookmarks.clear();
        }

        if (bookmarks.size() > 0)
            ImGui::Separator();

        for (long unsigned int i = 0; i < bookmarks.size(); i++)
        {
            char label[80];
            snprintf(label, 80, "$%04X: %s", bookmarks[i].address, bookmarks[i].name);
            if (ImGui::MenuItem(label))
            {
                request_goto_address(bookmarks[i].address);
            }
        }

        ImGui::EndMenu();
    }

    bool open_symbols = false;

    if (ImGui::BeginMenu("Symbols"))
    {
        ImGui::MenuItem("Symbols Window", NULL, &config_debug.show_symbols);

        ImGui::Separator();
        ImGui::MenuItem("Hardware Labels", NULL, &config_debug.dis_replace_labels);

        ImGui::MenuItem("Automatic Symbols", NULL, &config_debug.dis_show_auto_symbols);
        if (!config_debug.dis_show_auto_symbols) ImGui::BeginDisabled();
        ImGui::MenuItem("Dim Automatic Symbols", NULL, &config_debug.dis_dim_auto_symbols);
        if (!config_debug.dis_show_auto_symbols) ImGui::EndDisabled();
        ImGui::MenuItem("Replace Address With Symbol", NULL, &config_debug.dis_replace_symbols);

        ImGui::Separator();

        if (ImGui::MenuItem("Add Symbol..."))
        {
            gui_debug_add_symbol();
        }

        if (ImGui::MenuItem("Load Symbols..."))
        {
            open_symbols = true;
        }

        if (ImGui::MenuItem("Clear Symbols"))
        {
            gui_debug_reset_symbols();
        }

        ImGui::EndMenu();
    }

    if (open_symbols)
        gui_file_dialog_load_symbols();

    ImGui::EndMenuBar();
}

static void add_bookmark_popup(void)
{
    if (add_bookmark_open)
    {
        ImGui::OpenPopup("Add Bookmark");
        add_bookmark_open = false;
    }

    gui_center_next_window();

    if (ImGui::BeginPopupModal("Add Bookmark", NULL, ImGuiWindowFlags_AlwaysAutoResize))
    {
        static char address_bookmark[5] = "";
        static char name_bookmark[32] = "";
        static bool bookmark_modified = false;
        u16 bookmark_address = (u16)selected_address;

        if (!bookmark_modified && selected_address >= 0)
            snprintf(address_bookmark, 5, "%04X", bookmark_address);

        ImGui::Text("Name:");
        ImGui::PushItemWidth(200);ImGui::SetItemDefaultFocus();
        ImGui::InputText("##name", name_bookmark, IM_ARRAYSIZE(name_bookmark));

        ImGui::Text("Address:");
        ImGui::PushItemWidth(50);
        if (ImGui::InputTextWithHint("##bookaddr", "XXXX", address_bookmark, IM_ARRAYSIZE(address_bookmark), ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase))
        {
            bookmark_modified = true;
        }

        ImGui::Separator();

        if (ImGui::Button("OK", ImVec2(90, 0)))
        {
            u16 bookmark_address = 0;
            if (parse_hex_string(address_bookmark, strlen(address_bookmark), &bookmark_address))
            {
                if (strlen(name_bookmark) == 0)
                {
                    Memory* memory = emu_get_core()->GetMemory();
                    GLYNX_Disassembler_Record* record = memory->GetDisassemblerRecord(bookmark_address);

                    if (IsValidPointer(record) && (record->name[0] != 0))
                    {
                        std::string instr = record->name;
                        size_t pos = instr.find("{}");
                        if (pos != std::string::npos)
                            instr.replace(pos, 2, "");
                        snprintf(name_bookmark, 32, "%s", instr.c_str());
                    }
                    else
                    {
                        snprintf(name_bookmark, 32, "Bookmark_%04X", bookmark_address);
                    }
                }

                DisassemblerBookmark bookmark;
                bookmark.address = bookmark_address;
                snprintf(bookmark.name, 32, "%s", name_bookmark);
                bookmarks.push_back(bookmark);
                ImGui::CloseCurrentPopup();

                address_bookmark[0] = 0;
                name_bookmark[0] = 0;
                bookmark_modified = false;
            }
        }

        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(90, 0)))
        {
            address_bookmark[0] = 0;
            name_bookmark[0] = 0;
            bookmark_modified = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

static void add_symbol_popup(void)
{
    if (add_symbol_open)
    {
        ImGui::OpenPopup("Add Symbol");
        add_symbol_open = false;
    }

    gui_center_next_window();

    if (ImGui::BeginPopupModal("Add Symbol", NULL, ImGuiWindowFlags_AlwaysAutoResize))
    {
        static char address[16] = "";
        static char name[32] = "";
        static bool symbol_modified = false;

        if (!symbol_modified && selected_address >= 0)
            snprintf(address, sizeof(address), "%04X", selected_address);

        ImGui::Text("Name:");
        ImGui::PushItemWidth(200);ImGui::SetItemDefaultFocus();
        ImGui::InputText("##symname", name, IM_ARRAYSIZE(name));

        ImGui::Text("Address:");
        ImGui::PushItemWidth(50);
        if (ImGui::InputTextWithHint("##symaddr", "XXXX", address, IM_ARRAYSIZE(address), ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_CharsUppercase))
        {
            symbol_modified = true;
        }

        ImGui::Separator();

        if (ImGui::Button("OK", ImVec2(90, 0)))
        {
            if (strlen(name) != 0 && strlen(address) != 0)
            {
                char symbol[128] = { };
                snprintf(symbol, 128, "%s %s", address, name);
                add_symbol(symbol);

                ImGui::CloseCurrentPopup();
                address[0] = 0;
                name[0] = 0;
                symbol_modified = false;
            }
        }

        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(90, 0)))
        {
            ImGui::CloseCurrentPopup();
            address[0] = 0;
            name[0] = 0;
            symbol_modified = false;
        }

        ImGui::EndPopup();
    }
}

void gui_debug_window_call_stack(void)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::SetNextWindowPos(ImVec2(340, 168), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(302, 228), ImGuiCond_FirstUseEver);

    ImGui::Begin("Mikey 65C02 Call Stack", &config_debug.show_call_stack);

    GearlynxCore* core = emu_get_core();
    Memory* memory = core->GetMemory();
    M6502* processor = core->GetM6502();
    std::stack<M6502::GLYNX_CallStackEntry> temp_stack = *processor->GetDisassemblerCallStack();

    char symbol_text[64] = { };

    ImGuiTableFlags flags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV | ImGuiTableFlags_Resizable;

    if (ImGui::BeginTable("call_stack", 3, flags))
    {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Subroutine", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthStretch, 0.5f);
        ImGui::TableSetupColumn("Return", ImGuiTableColumnFlags_WidthStretch, 0.5f);
        ImGui::TableHeadersRow();

        ImGui::PushFont(gui_default_font);

        int row_index = 0;
        while (!temp_stack.empty())
        {
            ImGui::TableNextRow();

            M6502::GLYNX_CallStackEntry entry = temp_stack.top();
            temp_stack.pop();

            symbol_text[0] = 0;

            GLYNX_Disassembler_Record* record = memory->GetDisassemblerRecord(entry.dest);

            if (IsValidPointer(record) && (record->name[0] != 0))
            {
                DebugSymbol* symbol = fixed_symbols[entry.dest];

                if (!IsValidPointer(symbol))
                    symbol = dynamic_symbols[entry.dest];

                if (IsValidPointer(symbol))
                    snprintf(symbol_text, sizeof(symbol_text), "%s", symbol->text);
                else if (record->auto_symbol[0] != 0)
                    snprintf(symbol_text, sizeof(symbol_text), "%s", record->auto_symbol);
            }

            ImGui::TableNextColumn();
            char selectable_id[32];
            snprintf(selectable_id, sizeof(selectable_id), "##cs%d", row_index);
            if (ImGui::Selectable(selectable_id, false, ImGuiSelectableFlags_SpanAllColumns))
            {
                request_goto_address(entry.dest);
            }

            ImGui::PopFont();
            if (ImGui::BeginPopupContextItem())
            {
                if (ImGui::Selectable("Add Breakpoint"))
                {
                    if (!emu_get_core()->GetM6502()->IsBreakpoint(entry.dest))
                        emu_get_core()->GetM6502()->AddBreakpoint(entry.dest);
                }

                if (ImGui::Selectable("Add Watch..."))
                {
                    gui_debug_memory_open_watch_popup(0, entry.dest, symbol_text[0] ? symbol_text : NULL);
                }

                ImGui::EndPopup();
            }
            ImGui::PushFont(gui_default_font);

            ImGui::SameLine(0, 0);
            ImGui::TextColored(cyan, "%04X", entry.dest);
            ImGui::SameLine();
            ImGui::TextColored(green, " %s", symbol_text);

            ImGui::TableNextColumn();
            ImGui::TextColored(cyan, "%04X", entry.src);

            ImGui::TableNextColumn();
            ImGui::TextColored(cyan, "%04X", entry.back);

            row_index++;
        }

        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextColored(gray, "----- Bottom of Stack");
        ImGui::TableNextColumn();
        ImGui::TextColored(gray, "-----");
        ImGui::TableNextColumn();
        ImGui::TextColored(gray, "-----");

        ImGui::PopFont();

        ImGui::EndTable();
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

void gui_debug_window_symbols(void)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::SetNextWindowPos(ImVec2(340, 400), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(330, 370), ImGuiCond_FirstUseEver);

    ImGui::Begin("Symbols", &config_debug.show_symbols);

    static char symbol_filter[64] = "";
    static std::vector<SymbolEntry> sorted_symbols;
    static int last_sort_column = -1;
    static int last_sort_direction = -1;

    bool prev_auto = show_auto_symbols;
    ImGui::Checkbox("Automatic Symbols", &show_auto_symbols);
    if (show_auto_symbols != prev_auto)
        symbols_dirty = true;
    ImGui::SameLine();
    ImGui::PushItemWidth(-1);
    if (ImGui::InputTextWithHint("##symbol_filter", "Filter...", symbol_filter, IM_ARRAYSIZE(symbol_filter)))
        symbols_dirty = true;
    ImGui::PopItemWidth();

    ImGui::Separator();

    ImGuiTableFlags flags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV | ImGuiTableFlags_Resizable | ImGuiTableFlags_Sortable;

    if (ImGui::BeginTable("symbols_table", 3, flags))
    {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Address", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_DefaultSort, 68.0f);
        ImGui::TableSetupColumn("Symbol", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort, 48.0f);
        ImGui::TableHeadersRow();

        if (ImGuiTableSortSpecs* sort_specs = ImGui::TableGetSortSpecs())
        {
            if (sort_specs->SpecsDirty || symbols_dirty)
            {
                sort_specs->SpecsDirty = false;
                symbols_dirty = true;
            }

            if (sort_specs->SpecsCount > 0)
            {
                last_sort_column = sort_specs->Specs[0].ColumnIndex;
                last_sort_direction = sort_specs->Specs[0].SortDirection;
            }
        }

        if (symbols_dirty)
        {
            symbols_dirty = false;
            sorted_symbols.clear();

            for (size_t i = 0; i < fixed_symbol_list.size(); i++)
            {
                SymbolEntry& e = fixed_symbol_list[i];

                if (symbol_filter[0] != 0)
                {
                    char addr_str[8];
                    snprintf(addr_str, sizeof(addr_str), "%04X", e.symbol->address);

                    char filter_upper[64];
                    char text_upper[64];
                    for (int j = 0; j < 63 && symbol_filter[j]; j++) { filter_upper[j] = toupper(symbol_filter[j]); filter_upper[j + 1] = 0; }
                    for (int j = 0; j < 63 && e.symbol->text[j]; j++) { text_upper[j] = toupper(e.symbol->text[j]); text_upper[j + 1] = 0; }

                    if (strstr(text_upper, filter_upper) == NULL && strstr(addr_str, filter_upper) == NULL)
                        continue;
                }

                sorted_symbols.push_back(e);
            }

            if (show_auto_symbols)
            {
                for (size_t i = 0; i < dynamic_symbol_list.size(); i++)
                {
                    SymbolEntry& e = dynamic_symbol_list[i];

                    if (IsValidPointer(fixed_symbols[e.symbol->address]))
                        continue;

                    if (symbol_filter[0] != 0)
                    {
                        char addr_str[8];
                        snprintf(addr_str, sizeof(addr_str), "%04X", e.symbol->address);

                        char filter_upper[64];
                        char text_upper[64];
                        for (int j = 0; j < 63 && symbol_filter[j]; j++) { filter_upper[j] = toupper(symbol_filter[j]); filter_upper[j + 1] = 0; }
                        for (int j = 0; j < 63 && e.symbol->text[j]; j++) { text_upper[j] = toupper(e.symbol->text[j]); text_upper[j + 1] = 0; }

                        if (strstr(text_upper, filter_upper) == NULL && strstr(addr_str, filter_upper) == NULL)
                            continue;
                    }

                    sorted_symbols.push_back(e);
                }
            }

            if (last_sort_column >= 0)
            {
                bool ascending = (last_sort_direction == ImGuiSortDirection_Ascending);

                if (last_sort_column == 0)
                {
                    std::sort(sorted_symbols.begin(), sorted_symbols.end(), ascending ? symbol_sort_address_asc : symbol_sort_address_desc);
                }
                else if (last_sort_column == 1)
                {
                    std::sort(sorted_symbols.begin(), sorted_symbols.end(), ascending ? symbol_sort_name_asc : symbol_sort_name_desc);
                }
            }
        }

        ImGui::PushFont(gui_default_font);

        int remove_address = -1;
        ImGuiListClipper clipper;
        clipper.Begin((int)sorted_symbols.size());
        while (clipper.Step())
        {
            for (int idx = clipper.DisplayStart; idx < clipper.DisplayEnd; idx++)
            {
                DebugSymbol* symbol = sorted_symbols[idx].symbol;
                bool is_fixed = sorted_symbols[idx].is_fixed;
                u16 address = symbol->address;

                ImGui::TableNextRow();

                ImGui::TableNextColumn();
                char selectable_id[32];
                snprintf(selectable_id, sizeof(selectable_id), "##sym%04X", address);
                if (ImGui::Selectable(selectable_id, false,
                    ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick))
                {
                    bool double_click = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                    bool already_revealed = selected_address == address && goto_address_target == address &&
                        !symbol_message[0];
                    if (!double_click || !already_revealed)
                        request_symbol_address(address, double_click);
                }
                if (symbol_message[0] && goto_address_target == address && ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", symbol_message);

                ImGui::PopFont();
                if (ImGui::BeginPopupContextItem())
                {
                    if (ImGui::Selectable("Show in Disassembler"))
                        request_symbol_address(address, true);

                    draw_memory_action(address, get_address_editor(address));

                    ImGui::Separator();
                    if (ImGui::Selectable("Add Breakpoint"))
                    {
                        if (!emu_get_core()->GetM6502()->IsBreakpoint(address))
                            emu_get_core()->GetM6502()->AddBreakpoint(address);
                    }

                    if (ImGui::Selectable("Add Watch..."))
                    {
                        gui_debug_memory_open_watch_popup(MEMORY_EDITOR_RAM, address, symbol->text);
                    }

                    if (is_fixed && ImGui::Selectable("Remove Symbol"))
                        remove_address = address;

                    ImGui::EndPopup();
                }
                ImGui::PushFont(gui_default_font);

                ImGui::SameLine(0, 0);
                ImGui::TextColored(cyan, " %04X", address);

                ImGui::TableNextColumn();
                ImGui::TextColored(is_fixed ? green : yellow, "%s", symbol->text);

                ImGui::TableNextColumn();
                if (is_fixed)
                    ImGui::TextColored(orange, "Manual");
                else
                    ImGui::TextColored(brown, "Auto");
            }
        }

        if (remove_address >= 0)
            gui_debug_remove_symbol((u16)remove_address);

        ImGui::PopFont();
        ImGui::EndTable();
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

void gui_debug_add_symbol(const char* symbol_str)
{
    add_symbol(symbol_str);
}

void gui_debug_remove_symbol(u16 address)
{
    DebugSymbol* symbol = fixed_symbols[address];
    if (IsValidPointer(symbol))
    {
        for (size_t i = 0; i < fixed_symbol_list.size(); i++)
        {
            if (fixed_symbol_list[i].symbol == symbol)
            {
                fixed_symbol_list.erase(fixed_symbol_list.begin() + i);
                break;
            }
        }
        delete symbol;
        fixed_symbols[address] = NULL;
        symbols_dirty = true;
    }
}

void gui_debug_add_disassembler_bookmark(u16 address, const char* name)
{
    DisassemblerBookmark bookmark;
    bookmark.address = address;

    if (name && strlen(name) > 0)
    {
        snprintf(bookmark.name, 32, "%s", name);
    }
    else
    {
        // Auto-generate name from instruction
        Memory* memory = emu_get_core()->GetMemory();
        GLYNX_Disassembler_Record* record = memory->GetDisassemblerRecord(address);

        if (IsValidPointer(record) && (record->name[0] != 0))
        {
            std::string instr = record->name;
            size_t pos = instr.find("{}");
            if (pos != std::string::npos)
                instr.replace(pos, 2, "");
            snprintf(bookmark.name, 32, "%s", instr.c_str());
        }
        else
        {
            snprintf(bookmark.name, 32, "Bookmark_%04X", address);
        }
    }

    bookmarks.push_back(bookmark);
}

void gui_debug_remove_disassembler_bookmark(u16 address)
{
    for (std::vector<DisassemblerBookmark>::iterator it = bookmarks.begin(); it != bookmarks.end(); ++it)
    {
        if (it->address == address)
        {
            bookmarks.erase(it);
            break;
        }
    }
}

int gui_debug_get_disassembler_bookmarks(void** bookmarks_ptr)
{
    *bookmarks_ptr = (void*)&bookmarks;
    return (int)bookmarks.size();
}

int gui_debug_get_symbols(void** symbols_ptr)
{
    *symbols_ptr = (void*)fixed_symbols;
    return 0x10000; // 64K address space
}

DebugSymbol* gui_debug_get_symbol(u16 address)
{
    if (!IsValidPointer(fixed_symbols))
        return NULL;

    return fixed_symbols[address];
}

const char* gui_debug_get_symbol_name(u16 address, bool* is_manual)
{
    *is_manual = false;

    if (IsValidPointer(fixed_symbols) && IsValidPointer(dynamic_symbols))
    {
        DebugSymbol* symbol = fixed_symbols[address];
        if (IsValidPointer(symbol))
        {
            *is_manual = true;
            return symbol->text;
        }

        symbol = dynamic_symbols[address];
        if (IsValidPointer(symbol))
            return symbol->text;
    }

    GLYNX_Disassembler_Record* record = emu_get_core()->GetMemory()->GetDisassemblerRecord(address);
    if (IsValidPointer(record) && (record->auto_symbol[0] != 0))
        return record->auto_symbol;

    return NULL;
}

void gui_debug_find_symbols(const char* name, std::vector<DebugSymbol*>& symbols)
{
    symbols.clear();

    for (size_t i = 0; i < fixed_symbol_list.size(); i++)
    {
        DebugSymbol* symbol = fixed_symbol_list[i].symbol;
        if (IsValidPointer(symbol) && strcmp(symbol->text, name) == 0)
            symbols.push_back(symbol);
    }
}

static void save_full_disassembler(FILE* file)
{
    Memory* memory = emu_get_core()->GetMemory();
    GLYNX_Disassembler_Record** records = memory->GetAllDisassemblerRecords();
    bool assembler_syntax = disassembler_uses_assembler_syntax();

    if (assembler_syntax)
        write_assembler_header(file);

    for (int i = 0; i < 0x200000; i++)
    {
        GLYNX_Disassembler_Record* record = records[i];

        if (IsValidPointer(record) && (record->name[0] != 0))
        {
            if (record->subroutine || record->irq)
                fprintf(file, "\n");

            char name[64];
            strcpy(name, record->name);
            RemoveColorFromString(name);

            int len = (int)strlen(name);
            char spaces[32];
            int offset = 28 - len;
            if (offset < 0)
                offset = 0;
            for (int i = 0; i < offset; i++)
                spaces[i] = ' ';
            spaces[offset] = 0;

            if (assembler_syntax)
                fprintf(file, "    %s%s; %06X: %s\n", name, spaces, i, record->bytes);
            else
                fprintf(file, "%06X:    %s%s;%s\n", i, name, spaces, record->bytes);

            if (is_return_instruction(record->opcodes[0]))
                fprintf(file, "\n");
        }
    }
}

static void save_current_disassembler(FILE* file)
{
    int total_lines = (int)disassembler_lines.size();
    bool assembler_syntax = disassembler_uses_assembler_syntax();
    std::vector<AssemblerLabelDefinition> definitions;

    if (assembler_syntax)
    {
        write_assembler_header(file);

        if (config_debug.dis_replace_symbols || config_debug.dis_replace_labels)
        {
            for (int i = 0; i < total_lines; i++)
            {
                DisassemblerLine line = disassembler_lines[i];
                if (!line.symbol)
                {
                    if (config_debug.dis_replace_symbols)
                        collect_assembler_symbol_definition(&line, definitions);
                    if (config_debug.dis_replace_labels)
                        collect_assembler_label_definition(&line, definitions);
                }
            }

            write_assembler_label_definitions(file, definitions);
        }
    }

    for (int i = 0; i < total_lines; i++)
    {
        DisassemblerLine line = disassembler_lines[i];

        if (line.symbol)
        {
            fprintf(file, "%s:\n", line.symbol->text);
            continue;
        }

        if (!assembler_syntax)
        {
            fprintf(file, "  ");

            if (config_debug.dis_show_segment)
                fprintf(file, "%s ", line.record->segment);

            fprintf(file, " %04X ", line.address);
        }

        if (config_debug.dis_replace_symbols)
        {
            replace_symbols(&line, "", "", "", "");
        }

        if (config_debug.dis_replace_labels)
        {
            replace_labels(&line, "", "");
        }

        char instr[64];
        snprintf(instr, sizeof(instr), "%s", line.name_enhanced);
        RemoveColorFromString(instr);

        if (assembler_syntax)
        {
            int len = (int)strlen(instr);
            char spaces[39];
            int offset = 38 - len;
            if (offset < 0)
                offset = 0;
            for (int i = 0; (i < offset) && (i < 38); i++)
                spaces[i] = ' ';
            spaces[offset] = 0;

            fprintf(file, "    %s%s", instr, spaces);

            if (config_debug.dis_show_mem)
            {
                fprintf(file, "; ");
                if (config_debug.dis_show_segment)
                    fprintf(file, "%s ", line.record->segment);
                fprintf(file, "%04X %s", line.address, line.record->bytes);
            }
        }
        else
        {
            fprintf(file, "   %s ", instr);

            if (config_debug.dis_show_mem)
            {
                int len = (int)strlen(instr);
                char spaces[39];
                int offset = 38 - len;
                if (offset < 0)
                    offset = 0;
                for (int i = 0; (i < offset) && (i < 38); i++)
                    spaces[i] = ' ';
                spaces[offset] = 0;

                fprintf(file, "%s;%s", spaces, line.record->bytes);
            }
        }

        fprintf(file, "\n");

        if (is_return_instruction(line.record->opcodes[0]))
        {
            fprintf(file, "\n\n");
        }
    }
}

static bool symbol_sort_address_asc(const SymbolEntry& a, const SymbolEntry& b)
{
    return a.symbol->address < b.symbol->address;
}

static bool symbol_sort_address_desc(const SymbolEntry& a, const SymbolEntry& b)
{
    return a.symbol->address > b.symbol->address;
}

static bool symbol_sort_name_asc(const SymbolEntry& a, const SymbolEntry& b)
{
    return strcmp(a.symbol->text, b.symbol->text) < 0;
}

static bool symbol_sort_name_desc(const SymbolEntry& a, const SymbolEntry& b)
{
    return strcmp(a.symbol->text, b.symbol->text) > 0;
}

static bool disassembler_uses_assembler_syntax(void)
{
    return config_debug.dis_syntax == GLYNX_Disassembler_Syntax_CC65 ||
        config_debug.dis_syntax == GLYNX_Disassembler_Syntax_LYXASS ||
        config_debug.dis_syntax == GLYNX_Disassembler_Syntax_MADS;
}
