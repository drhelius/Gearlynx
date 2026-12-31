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

#ifndef EMU_H
#define EMU_H

#include "gearlynx.h"
#include "comlynx/comlynx_manager.h"

#ifdef EMU_IMPORT
    #define EXTERN
#else
    #define EXTERN extern
#endif

#define DEBUG_MAX_SPRITES 200
#define EMU_DEBUG_CHECKER_SIZE(width, height) (((width) < 16) || ((height) < 16) ? 2 : 4)
#define EMU_DEBUG_CHECKER_LIGHT 0x90
#define EMU_DEBUG_CHECKER_DARK 0x60

enum Debug_Command
{
    Debug_Command_Continue,
    Debug_Command_Step,
    Debug_Command_StepFrame,
    Debug_Command_None
};

enum Directory_Location
{
    Directory_Location_Default = 0,
    Directory_Location_ROM = 1,
    Directory_Location_Custom = 2
};

enum Debug_SCB_Status
{
    Debug_SCB_Status_Drawn,
    Debug_SCB_Status_Skipped,
    Debug_SCB_Status_Offscreen,
    Debug_SCB_Status_NoPixels,
    Debug_SCB_Status_Invalid,
    Debug_SCB_Status_NotCaptured
};

struct GLYNX_Debug_SCB_Info
{
    u16 scb_address;
    u16 scb_next;
    u8 sprctl0;
    u8 sprctl1;
    u8 sprcoll;
    int bpp;
    bool h_flip;
    bool v_flip;
    int type;
    bool literal_only;
    int reload_depth;
    bool reload_palette;
    s16 hpos;
    s16 vpos;
    u16 sprdline;
    u16 sprhsiz;
    u16 sprvsiz;
    u16 stretch;
    u16 tilt;
    u8 pen_map[16];
    bool skipped;
    Debug_SCB_Status status;
    s32 bbox_x;
    s32 bbox_y;
    int bbox_w;
    int bbox_h;
    s16 hoff;
    s16 voff;
    u16 hsizoff;
    u16 vsizoff;
    bool vertical_stretch;
};

EXTERN u8* emu_frame_buffer;
EXTERN GLYNX_SaveState_Header emu_savestates[5];
EXTERN GLYNX_SaveState_Screenshot emu_savestates_screenshots[5];
EXTERN u32 emu_savestates_generation;
EXTERN u8* emu_debug_sprite_buffers[DEBUG_MAX_SPRITES];
EXTERN u8* emu_debug_framebuffer[5];
EXTERN u32 emu_collision_palette[16];
EXTERN int emu_debug_sprite_widths[DEBUG_MAX_SPRITES];
EXTERN int emu_debug_sprite_heights[DEBUG_MAX_SPRITES];
EXTERN int emu_debug_scb_count;
EXTERN GLYNX_Debug_SCB_Info emu_debug_scb_info[DEBUG_MAX_SPRITES];
EXTERN Debug_Command emu_debug_command;
EXTERN bool emu_debug_pc_changed;
EXTERN int emu_debug_step_frames_pending;
EXTERN u64 emu_frame_counter;
EXTERN u64 emu_video_frame_counter;
EXTERN bool emu_video_recording_frame_pending;

EXTERN bool emu_audio_sync;
EXTERN bool emu_audio_rate_control;
EXTERN float emu_audio_ratio;
EXTERN bool emu_debug_disable_breakpoints;
EXTERN bool emu_debug_irq_breakpoints[8];

EXTERN bool emu_init(bool host_audio = true);
EXTERN void emu_destroy(void);
EXTERN void emu_update(void);
EXTERN bool emu_load_rom(const char* file_path);
EXTERN void emu_load_rom_async(const char* file_path);
EXTERN bool emu_is_rom_loading(void);
EXTERN bool emu_finish_rom_loading(void);
EXTERN void emu_key_pressed(GLYNX_Keys key);
EXTERN void emu_key_released(GLYNX_Keys key);
EXTERN void emu_clear_frame_buffer(void);
EXTERN void emu_pause(void);
EXTERN void emu_resume(void);
EXTERN bool emu_is_paused(void);
EXTERN bool emu_is_debug_idle(void);
EXTERN bool emu_is_empty(void);
EXTERN bool emu_is_bios_loaded(void);
EXTERN GLYNX_Bios_State emu_load_bios(const char* file_path);
EXTERN void emu_save_persistent_data(void);
EXTERN void emu_reset(bool save_persistent_data = true);
EXTERN void emu_force_rotation(int rotation);
EXTERN void emu_force_console_type(int console_type);
EXTERN void emu_force_eeprom(int eeprom);
EXTERN void emu_force_cartridge_hardware(int cartridge_hardware);
EXTERN void emu_set_fast_sprite_rendering(bool enabled);
EXTERN void emu_set_sprite_bounding_box(int mode, int decay);
EXTERN void emu_set_debug_output(bool enabled);
EXTERN void emu_audio_mute(bool mute);
EXTERN void emu_audio_set_volume(int channel, float volume);
EXTERN void emu_audio_set_master_volume(float volume);
EXTERN void emu_audio_set_lowpass_cutoff(float fc);
EXTERN void emu_audio_reset(void);
EXTERN void emu_audio_restart(void);
EXTERN bool emu_is_audio_open(void);
EXTERN void emu_save_ram(const char* file_path);
EXTERN void emu_load_ram(const char* file_path);
EXTERN bool emu_save_state_slot(int index);
EXTERN bool emu_load_state_slot(int index);
EXTERN bool emu_save_state_file(const char* file_path);
EXTERN bool emu_load_state_file(const char* file_path);
EXTERN void update_savestates_data(void);
EXTERN void emu_get_runtime(GLYNX_Runtime_Info& runtime);
EXTERN bool emu_add_cheat(const char* cheat);
EXTERN void emu_clear_cheats(void);
EXTERN double emu_get_frame_rate(void);
EXTERN void emu_get_info(char* info, int buffer_size);
EXTERN GearlynxCore* emu_get_core(void);
EXTERN void emu_debug_step_over(void);
EXTERN void emu_debug_step_into(void);
EXTERN void emu_debug_step_out(void);
EXTERN void emu_debug_step_frame(void);
EXTERN void emu_debug_step_frames(int frames);
EXTERN void emu_debug_state_restored(void);
EXTERN void emu_debug_break(void);
EXTERN void emu_debug_continue(void);
EXTERN void emu_debug_enable(void);
EXTERN void emu_debug_cancel_step(void);
EXTERN void emu_debug_override_start(bool paused);
EXTERN void emu_debug_clear_start_override(void);
EXTERN bool emu_get_start_paused(void);
EXTERN void emu_set_disassembler_syntax(int syntax);
EXTERN bool emu_save_screenshot(const char* file_path);
EXTERN bool emu_save_sprite(const char* file_path, int index, bool checkerboard);
EXTERN void emu_debug_update(void);
EXTERN void emu_debug_refresh_sprites(void);
EXTERN int emu_get_sprite_png(int index, bool checkerboard, unsigned char** out_buffer);
EXTERN int emu_get_screenshot_png(unsigned char** out_buffer);
EXTERN int emu_get_framebuffer_png(int buffer_index, unsigned char** out_buffer);
EXTERN bool emu_start_vgm_recording(const char* file_path);
EXTERN void emu_stop_vgm_recording(void);
EXTERN bool emu_is_vgm_recording(void);
EXTERN bool emu_start_video_recording(const char* file_path);
EXTERN bool emu_stop_video_recording(void);
EXTERN bool emu_is_video_recording(void);
EXTERN void emu_mcp_set_transport(int mode, int tcp_port, const char* tcp_address);
EXTERN void emu_mcp_start(void);
EXTERN void emu_mcp_stop(void);
EXTERN bool emu_mcp_is_running(void);
EXTERN int emu_mcp_get_transport_mode(void);
EXTERN const char* emu_mcp_get_http_address(void);
EXTERN int emu_mcp_get_http_port(void);
EXTERN void emu_mcp_pump_commands(void);
EXTERN bool emu_comlynx_connect(int session);
EXTERN void emu_comlynx_stop(void);
EXTERN void emu_comlynx_pump(void);
EXTERN bool emu_comlynx_is_active(void);
EXTERN bool emu_comlynx_is_cable_connected(void);
EXTERN ComLynxStatus emu_comlynx_get_status(void);
EXTERN void emu_comlynx_reset_metrics(void);
EXTERN void emu_comlynx_set_normal_barrier_stall_us(u32 stall_us);
EXTERN void emu_debug_monitor_start(int port);
EXTERN bool emu_debug_monitor_is_running(void);
EXTERN int emu_debug_monitor_get_port(void);
EXTERN const char* emu_debug_monitor_get_address(void);
EXTERN void emu_debug_monitor_pump_commands(void);
EXTERN void emu_debug_monitor_notify_resumed(void);
EXTERN void emu_debug_monitor_notify_stopped(bool breakpoint_hit, u16 pc);
EXTERN void emu_debug_monitor_push_frame(void);
EXTERN void emu_render_current_frame(void);
EXTERN void emu_reset_rewind_timing(void);

#undef EMU_IMPORT
#undef EXTERN
#endif /* EMU_H */
