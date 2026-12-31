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
#define EMU_IMPORT
#include "emu.h"

#include <thread>
#include <atomic>
#include <string.h>
#include <math.h>
#include "gearlynx.h"
#include "mikey.h"
#include "lcd_screen.h"
#include "sound_queue.h"
#include "config.h"
#include "application.h"
#include "rewind.h"
#include "runahead.h"
#include "video_recorder.h"
#include "ogl_renderer.h"
#include "events.h"
#include "gui_debug_trace_logger.h"
#include "mcp/mcp_manager.h"
#include "comlynx/comlynx_manager.h"
#include "vscode/debug_monitor_server.h"
#include "vscode/framebuffer_server.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#if defined(_WIN32)
#define STBIW_WINDOWS_UTF8
#endif
#include "stb_image_write.h"

static GearlynxCore* core;
static s16* audio_buffer;
static bool host_audio_enabled;
static McpManager* mcp_manager;
static ComLynxManager* comlynx_manager;
static bool comlynx_cable_applied;
static u16 input_raw_directions = 0;
static u16 input_active_directions = 0;
static const int k_frame_buffer_size = 256 * 256 * 4;
static Uint64 rewind_last_counter = 0;
static double rewind_pop_accumulator = 0.0;
static bool video_recording_output = false;
static DebugMonitorServer* debug_monitor;
static FramebufferServer* fb_server;

enum Loading_State
{
    Loading_State_None = 0,
    Loading_State_Loading,
    Loading_State_Finished
};

static bool debug_start_override = false;
static bool debug_start_override_paused = false;

static std::atomic<int> loading_state(Loading_State_None);
static std::thread loading_thread;
static bool loading_thread_active = false;
static bool loading_result;
static char loading_file_path[4096];
static bool loading_softpatching;

static void save_ram(void);
static void load_ram(void);
static void reset_mcp_audio(void);
static void reset_buffers(void);
static void set_debug_start_state(void);
static const char* get_configurated_dir(int option, const char* path);
static void init_debug(void);
static void destroy_debug(void);
static void reset_debug(void);
static void update_scb_accumulation(void);
static bool is_scb_viewer_open(void);
static void update_debug_framebuffers(void);
static void update_debug_sprites(void);
static void update_debug_sprites_accumulated(void);
static void render_debug_sprites(int count, bool accumulated);
static bool is_sprite_pen_transparent(int type, u8 pen);
static u8* create_sprite_checkerboard(const u8* source, int width, int height);
static void get_video_recording_size(const GLYNX_Runtime_Info& runtime, int* width, int* height);
static void reset_rewind_timing(void);
static int get_rewind_pop_budget(void);
static bool is_direction_key(GLYNX_Keys key);
static u16 filter_direction_input(u16 state);
static void update_direction_input(GLYNX_Keys key, bool pressed);
static void comlynx_publish_callback(u64 start_cycle, u32 bit_cycles, u16 bits, void* user_data);
static bool comlynx_sample_callback(u64 cycle, void* user_data);
static void comlynx_break_callback(bool asserted, u64 cycle, void* user_data);
static void comlynx_sync_callback(u64 cycles, u32 promise_cycles, void* user_data);
static bool comlynx_turbo_sample_callback(u64 cycle, void* user_data);
static void comlynx_turbo_sync_callback(u64 cycles, void* user_data);

bool emu_init(bool host_audio)
{
    emu_collision_palette[0]  = 0xFF000000; // 0: Black
    emu_collision_palette[1]  = 0xFF800000; // 1: Blue
    emu_collision_palette[2]  = 0xFF008000; // 2: Green
    emu_collision_palette[3]  = 0xFF808000; // 3: Cyan
    emu_collision_palette[4]  = 0xFF000080; // 4: Red
    emu_collision_palette[5]  = 0xFF800080; // 5: Magenta
    emu_collision_palette[6]  = 0xFF0055AA; // 6: Brown
    emu_collision_palette[7]  = 0xFFAAAAAA; // 7: Light Gray
    emu_collision_palette[8]  = 0xFF555555; // 8: Dark Gray
    emu_collision_palette[9]  = 0xFFFF5555; // 9: Light Blue
    emu_collision_palette[10] = 0xFF55FF55; // 10: Light Green
    emu_collision_palette[11] = 0xFFFFFF55; // 11: Light Cyan
    emu_collision_palette[12] = 0xFF5555FF; // 12: Light Red
    emu_collision_palette[13] = 0xFFFF55FF; // 13: Light Magenta
    emu_collision_palette[14] = 0xFF55FFFF; // 14: Yellow
    emu_collision_palette[15] = 0xFFFFFFFF; // 15: White

    emu_frame_buffer = new u8[k_frame_buffer_size];
    audio_buffer = new s16[GLYNX_AUDIO_BUFFER_SIZE];

    init_debug();
    reset_buffers();

    core = new GearlynxCore();
    core->Init();

    comlynx_manager = new ComLynxManager();
    comlynx_manager->SetNormalBarrierStallUs((u32)config_emulator.comlynx_stall_us);
    comlynx_cable_applied = false;
    core->SetComLynxCallbacks(comlynx_publish_callback, comlynx_sample_callback,
        comlynx_break_callback, comlynx_sync_callback, comlynx_manager);
    core->SetComLynxTurboCallbacks(comlynx_turbo_sample_callback,
        comlynx_turbo_sync_callback, comlynx_manager);

    host_audio_enabled = host_audio;
    if (host_audio_enabled)
        sound_queue_init();

    for (int i = 0; i < 5; i++)
        InitPointer(emu_savestates_screenshots[i].data);

    emu_audio_sync = true;
    emu_audio_rate_control = false;
    emu_audio_ratio = 1.0f;
    emu_debug_disable_breakpoints = false;
    emu_debug_command = Debug_Command_None;
    emu_debug_pc_changed = false;
    emu_debug_step_frames_pending = 0;
    emu_frame_counter = 0;
    emu_video_frame_counter = 0;
    for (int i = 0; i < 8; i++)
        emu_debug_irq_breakpoints[i] = false;

    rewind_init();
    runahead_init();

    mcp_manager = new McpManager();
    mcp_manager->Init(core);

    debug_monitor = new DebugMonitorServer();
    debug_monitor->Init(core);

    return true;
}

void emu_destroy(void)
{
    if (loading_thread_active)
    {
        loading_thread.join();
        loading_thread_active = false;
    }
    loading_state.store(Loading_State_None);

    emu_stop_video_recording();
    save_ram();
    rewind_destroy();
    runahead_destroy();
    SafeDelete(fb_server);
    SafeDelete(debug_monitor);
    SafeDelete(mcp_manager);
    SafeDelete(comlynx_manager);
    SafeDeleteArray(audio_buffer);
    sound_queue_destroy();
    SafeDelete(core);
    SafeDeleteArray(emu_frame_buffer);
    destroy_debug();

    for (int i = 0; i < 5; i++)
        SafeDeleteArray(emu_savestates_screenshots[i].data);
}

bool emu_load_rom(const char* file_path)
{
    gui_debug_trace_logger_reset("media_change");
    emu_debug_command = Debug_Command_None;
    reset_buffers();
    reset_debug();
    emu_audio_reset();

    save_ram();

    if (!core->LoadROM(file_path, config_emulator.softpatching))
        return false;

    load_ram();

    if (config_debug.debug && (config_debug.dis_look_ahead_count > 0))
        core->GetM6502()->DisassembleAhead(config_debug.dis_look_ahead_count);

    update_savestates_data();

    rewind_reset();

    return true;
}

static void load_rom_thread_func(void)
{
    loading_result = core->LoadROM(loading_file_path, loading_softpatching);
    loading_state.store(Loading_State_Finished);
}

void emu_load_rom_async(const char* file_path)
{
    if (loading_state.load() != Loading_State_None)
        return;

    gui_debug_trace_logger_reset("media_change");

    emu_debug_command = Debug_Command_None;
    reset_buffers();
    reset_debug();
    emu_audio_reset();

    save_ram();

    strncpy(loading_file_path, file_path, sizeof(loading_file_path) - 1);
    loading_file_path[sizeof(loading_file_path) - 1] = '\0';
    loading_result = false;
    loading_softpatching = config_emulator.softpatching;
    loading_state.store(Loading_State_Loading);
    if (loading_thread_active)
        loading_thread.join();
    loading_thread = std::thread(load_rom_thread_func);
    loading_thread_active = true;
}

bool emu_is_rom_loading(void)
{
    return loading_state.load() == Loading_State_Loading;
}

bool emu_finish_rom_loading(void)
{
    if (loading_state.load() != Loading_State_Finished)
        return false;

    if (loading_thread_active)
    {
        loading_thread.join();
        loading_thread_active = false;
    }

    loading_state.store(Loading_State_None);

    if (!loading_result)
        return false;

    load_ram();

    if (config_debug.debug && (config_debug.dis_look_ahead_count > 0))
        core->GetM6502()->DisassembleAhead(config_debug.dis_look_ahead_count);

    update_savestates_data();

    rewind_reset();
    set_debug_start_state();

    return true;
}

void emu_update(void)
{

    if (loading_state.load() != Loading_State_None)
        return;

    emu_mcp_pump_commands();

    if (loading_state.load() != Loading_State_None)
        return;

    emu_debug_monitor_pump_commands();
    emu_comlynx_pump();

    if (emu_is_empty())
        return;

    int sampleCount = 0;
    bool frame_executed = false;
    bool frame_completed = false;

    if (!emu_comlynx_is_active() && rewind_is_active())
    {
        int to_pop = get_rewind_pop_budget();

        bool rewound = false;
        for (int i = 0; i < to_pop; i++)
        {
            if (!rewind_pop())
                break;

            emu_video_frame_counter++;
            rewound = true;
        }

        if (rewound)
            emu_render_current_frame();

        int silence_count = GLYNX_AUDIO_QUEUE_SIZE;
        memset(audio_buffer, 0, silence_count * sizeof(s16));
        sound_queue_write(audio_buffer, silence_count, false);
        return;
    }

    reset_rewind_timing();

    if (config_debug.debug)
    {
        bool breakpoint_hit = false;
        GearlynxCore::GLYNX_Debug_Run debug_run;
        debug_run.step_debugger = (emu_debug_command == Debug_Command_Step);
        debug_run.stop_on_breakpoint = !emu_debug_disable_breakpoints;
        debug_run.stop_on_run_to_breakpoint = true;

        debug_run.skip_interrupts_on_step = config_debug.step_skip_interrupts && (emu_debug_command == Debug_Command_Step);
        debug_run.stop_on_brk = config_debug.pause_on_brk && !emu_debug_disable_breakpoints;
        debug_run.brk_value = (u8)(config_debug.pause_on_brk_value & 0xFF);
        debug_run.brk_trigger_irq = config_debug.pause_on_brk_trigger_irq;

        debug_run.stop_on_irq = 0;
        for (int i = 0; i < 8; i++)
        {
            if (emu_debug_irq_breakpoints[i])
                debug_run.stop_on_irq = SET_BIT(debug_run.stop_on_irq, i);
        }

        bool active = (emu_debug_command != Debug_Command_None);
        bool executed = active && !core->IsPaused();

        if (executed)
        {
            Debug_Command debug_command = emu_debug_command;

            if (debug_command == Debug_Command_Step)
                core->GetM6502()->ClearRunToBreakpoint();

            rewind_commit_seek();
            emu_debug_monitor_notify_resumed();
            update_scb_accumulation();
            breakpoint_hit = core->RunToVBlank(emu_frame_buffer, audio_buffer, &sampleCount, &debug_run);
            frame_executed = true;

            if (!breakpoint_hit && (debug_command == Debug_Command_StepFrame || debug_command == Debug_Command_Continue))
                frame_completed = true;
        }

        if (executed && (breakpoint_hit || emu_debug_command == Debug_Command_StepFrame || emu_debug_command == Debug_Command_Step))
        {
            emu_debug_pc_changed = true;

            if (config_debug.dis_look_ahead_count > 0)
                core->GetM6502()->DisassembleAhead(config_debug.dis_look_ahead_count);

        }

        if (breakpoint_hit)
        {
            emu_debug_command = Debug_Command_None;
            emu_debug_step_frames_pending = 0;
        }

        if (executed && emu_debug_command == Debug_Command_StepFrame && emu_debug_step_frames_pending > 0)
        {
            emu_debug_step_frames_pending--;
            if (emu_debug_step_frames_pending > 0)
                emu_debug_command = Debug_Command_StepFrame;
            else
                emu_debug_command = Debug_Command_None;
        }
        else if (executed && emu_debug_command != Debug_Command_Continue)
            emu_debug_command = Debug_Command_None;

        if (executed && emu_debug_command == Debug_Command_None)
            core->GetM6502()->ClearRunToBreakpoint();

        if (emu_debug_command == Debug_Command_None && executed)
        {
            u16 pc = core->GetM6502()->GetState()->PC.GetValue();
            emu_debug_monitor_notify_stopped(breakpoint_hit, pc);
        }

        if (active)
            emu_debug_update();
    }
    else
    {
        if (!core->IsPaused())
        {
            rewind_commit_seek();
            update_scb_accumulation();

            int runahead = emu_comlynx_is_active() ? 0 : runahead_get_frames();
            if (runahead > 0)
                runahead_run(runahead, emu_frame_buffer, audio_buffer, &sampleCount);
            else
                core->RunToVBlank(emu_frame_buffer, audio_buffer, &sampleCount);

            frame_executed = true;
            frame_completed = true;
        }
    }

    if (frame_executed)
    {
        if (frame_completed)
        {
            emu_frame_counter++;
            emu_video_frame_counter++;
        }
        rewind_push();

        if (emu_mcp_is_running())
            mcp_manager->GetAudio().Push(audio_buffer, sampleCount, emu_frame_counter, frame_completed);

        if (video_recorder_is_recording())
        {
            video_recorder_add_audio(audio_buffer, sampleCount);
            if (frame_completed)
            {
                if (video_recording_output)
                    emu_video_recording_frame_pending = true;
                else
                {
                    GLYNX_Runtime_Info runtime;
                    emu_get_runtime(runtime);
                    video_recorder_add_video(emu_frame_buffer, runtime.screen_width, runtime.screen_height, 4);
                }
            }
        }
    }

    if ((sampleCount > 0) && !core->IsPaused())
    {
        bool sync_audio = emu_audio_sync &&
            (!emu_comlynx_is_active() || comlynx_manager->IsPacingPeer());
        sound_queue_write(audio_buffer, sampleCount, sync_audio, emu_audio_rate_control, emu_audio_ratio, !emu_audio_sync);
    }
    else if (core->IsPaused())
    {
        int silence_count = GLYNX_AUDIO_QUEUE_SIZE;
        memset(audio_buffer, 0, silence_count * sizeof(s16));
        sound_queue_write(audio_buffer, silence_count, false);
    }

    emu_debug_monitor_push_frame();
}

static void reset_rewind_timing(void)
{
    rewind_last_counter = 0;
    rewind_pop_accumulator = 0.0;
}

static int get_rewind_pop_budget(void)
{
    Uint64 now = SDL_GetPerformanceCounter();

    if (rewind_last_counter == 0)
    {
        rewind_last_counter = now;
        return 0;
    }

    double elapsed = (double)(now - rewind_last_counter) / (double)SDL_GetPerformanceFrequency();
    rewind_last_counter = now;

    if (elapsed < 0.0)
        elapsed = 0.0;
    else if (elapsed > 0.25)
        elapsed = 0.25;

    int frames_per_snapshot = rewind_get_frames_per_snapshot();
    if (frames_per_snapshot < 1)
        frames_per_snapshot = 1;

    double snapshots_per_second = (60.0 * (double)config_rewind.speed) / (double)frames_per_snapshot;
    rewind_pop_accumulator += elapsed * snapshots_per_second;

    int to_pop = (int)rewind_pop_accumulator;
    if (to_pop > 0)
        rewind_pop_accumulator -= (double)to_pop;

    return to_pop;
}

static bool is_direction_key(GLYNX_Keys key)
{
    return (key == GLYNX_KEY_UP) || (key == GLYNX_KEY_DOWN) ||
        (key == GLYNX_KEY_LEFT) || (key == GLYNX_KEY_RIGHT);
}

static u16 filter_direction_input(u16 state)
{
    if (config_input.allow_up_down)
        return state;

    u16 filtered = 0;

    if ((state & GLYNX_KEY_UP) &&
        (!(state & GLYNX_KEY_DOWN) || (input_active_directions & GLYNX_KEY_UP)))
        filtered |= GLYNX_KEY_UP;
    if ((state & GLYNX_KEY_DOWN) &&
        (!(state & GLYNX_KEY_UP) || (input_active_directions & GLYNX_KEY_DOWN)))
        filtered |= GLYNX_KEY_DOWN;
    if ((state & GLYNX_KEY_LEFT) &&
        (!(state & GLYNX_KEY_RIGHT) || (input_active_directions & GLYNX_KEY_LEFT)))
        filtered |= GLYNX_KEY_LEFT;
    if ((state & GLYNX_KEY_RIGHT) &&
        (!(state & GLYNX_KEY_LEFT) || (input_active_directions & GLYNX_KEY_RIGHT)))
        filtered |= GLYNX_KEY_RIGHT;

    return filtered;
}

static void update_direction_input(GLYNX_Keys key, bool pressed)
{
    if (pressed)
        input_raw_directions = (u16)(input_raw_directions | key);
    else
        input_raw_directions = (u16)(input_raw_directions & ~key);

    u16 filtered = filter_direction_input(input_raw_directions);

    static const GLYNX_Keys directions[] = {
        GLYNX_KEY_UP, GLYNX_KEY_DOWN, GLYNX_KEY_LEFT, GLYNX_KEY_RIGHT
    };

    for (int i = 0; i < 4; i++)
    {
        GLYNX_Keys direction = directions[i];
        bool was_pressed = (input_active_directions & direction) != 0;
        bool is_pressed = (filtered & direction) != 0;

        if (is_pressed && !was_pressed)
            core->KeyPressed(direction);
        else if (!is_pressed && was_pressed)
            core->KeyReleased(direction);
    }

    input_active_directions = filtered;
}

void emu_key_pressed(GLYNX_Keys key)
{
    if (is_direction_key(key))
        update_direction_input(key, true);
    else
        core->KeyPressed(key);
}

void emu_key_released(GLYNX_Keys key)
{
    if (is_direction_key(key))
        update_direction_input(key, false);
    else
        core->KeyReleased(key);
}

void emu_clear_frame_buffer(void)
{
    memset(emu_frame_buffer, 0, k_frame_buffer_size);
}

void emu_pause(void)
{
    core->Pause(true);
}

void emu_resume(void)
{
    core->Pause(false);
}

bool emu_is_paused(void)
{
    return core->IsPaused();
}

bool emu_is_debug_idle(void)
{
    return config_debug.debug && (emu_debug_command == Debug_Command_None);
}

bool emu_is_empty(void)
{
    return !IsValidPointer(core) || !core->GetMedia()->IsReady();
}

bool emu_is_bios_loaded(void)
{
    return core->GetMedia()->IsBiosLoaded();
}

GLYNX_Bios_State emu_load_bios(const char* file_path)
{
    return core->LoadBios(file_path);
}

void emu_save_persistent_data(void)
{
    save_ram();
}

void emu_reset(bool save_persistent_data)
{
    gui_debug_trace_logger_reset("reset");
    set_debug_start_state();
    emu_debug_step_frames_pending = 0;
    emu_debug_pc_changed = true;
    emu_frame_counter = 0;
    reset_buffers();
    reset_debug();
    reset_rewind_timing();
    emu_audio_reset();

    if (save_persistent_data)
        emu_save_persistent_data();
    core->ResetROM(false);
    load_ram();

    rewind_reset();
}

void emu_force_rotation(int rotation)
{
    core->GetMedia()->ForceRotation((GLYNX_Rotation)rotation);
    core->GetInput()->Reset();
    input_raw_directions = 0;
    input_active_directions = 0;
}

void emu_force_console_type(int console_type)
{
    core->GetMedia()->ForceConsoleType((GLYNX_Console_Type)console_type);
}

void emu_force_eeprom(int eeprom)
{
    GLYNX_EEPROM type = GLYNX_EEPROM_NONE;

    switch (eeprom)
    {
        case config_EEPROM_Auto:
            core->GetMedia()->AutoDetectEEPROM();
            return;
        case config_EEPROM_None:
            break;
        case config_EEPROM_93C46_16Bit:
            type = GLYNX_EEPROM_93C46;
            break;
        case config_EEPROM_93C46_8Bit:
            type = (GLYNX_EEPROM)(GLYNX_EEPROM_93C46 | GLYNX_EEPROM_8BIT);
            break;
        case config_EEPROM_93C56_16Bit:
            type = GLYNX_EEPROM_93C56;
            break;
        case config_EEPROM_93C56_8Bit:
            type = (GLYNX_EEPROM)(GLYNX_EEPROM_93C56 | GLYNX_EEPROM_8BIT);
            break;
        case config_EEPROM_93C66_16Bit:
            type = GLYNX_EEPROM_93C66;
            break;
        case config_EEPROM_93C66_8Bit:
            type = (GLYNX_EEPROM)(GLYNX_EEPROM_93C66 | GLYNX_EEPROM_8BIT);
            break;
        case config_EEPROM_93C76_16Bit:
            type = GLYNX_EEPROM_93C76;
            break;
        case config_EEPROM_93C76_8Bit:
            type = (GLYNX_EEPROM)(GLYNX_EEPROM_93C76 | GLYNX_EEPROM_8BIT);
            break;
        case config_EEPROM_93C86_16Bit:
            type = GLYNX_EEPROM_93C86;
            break;
        case config_EEPROM_93C86_8Bit:
            type = (GLYNX_EEPROM)(GLYNX_EEPROM_93C86 | GLYNX_EEPROM_8BIT);
            break;
        default:
            core->GetMedia()->AutoDetectEEPROM();
            return;
    }

    core->GetMedia()->ForceEEPROM(type);
}

void emu_force_cartridge_hardware(int cartridge_hardware)
{
    switch (cartridge_hardware)
    {
        case config_CartridgeHardware_Auto:
            core->GetMedia()->AutoDetectCartridgeHardware();
            break;
        case config_CartridgeHardware_Standard:
            core->GetMedia()->ForceCartridgeHardware(GLYNX_CARTRIDGE_HARDWARE_STANDARD);
            break;
        case config_CartridgeHardware_GameDrive:
            core->GetMedia()->ForceCartridgeHardware(GLYNX_CARTRIDGE_HARDWARE_GAME_DRIVE);
            break;
        case config_CartridgeHardware_ElCheapoSD:
            core->GetMedia()->ForceCartridgeHardware(GLYNX_CARTRIDGE_HARDWARE_EL_CHEAPO_SD);
            break;
        default:
            core->GetMedia()->AutoDetectCartridgeHardware();
            break;
    }
}

void emu_set_fast_sprite_rendering(bool enabled)
{
    core->GetSuzy()->SetFastSpriteRendering(enabled);
}

void emu_set_sprite_bounding_box(int mode, int decay)
{
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    int mode_index = CLAMP(mode, GLYNX_SPRITE_BOUNDING_BOX_DISABLED, GLYNX_SPRITE_BOUNDING_BOX_SPRCOLL_BIT_7);
    int decay_frames = CLAMP(decay, 0, 10);
    core->GetSuzy()->SetSpriteBoundingBox((GLYNX_Sprite_Bounding_Box_Mode)mode_index, decay_frames);
#else
    UNUSED(mode);
    UNUSED(decay);
#endif
}

void emu_set_debug_output(bool enabled)
{
    core->GetMikey()->SetDebugOutputEnabled(enabled);
}

void emu_audio_mute(bool mute)
{
    core->GetAudio()->Mute(mute);
}

void emu_audio_set_volume(int channel, float volume)
{
    core->GetAudio()->SetVolume(channel, volume);
}

void emu_audio_set_master_volume(float volume)
{
    core->GetAudio()->SetMasterVolume(volume);
}

void emu_audio_set_lowpass_cutoff(float fc)
{
    core->GetAudio()->SetLowpassCutoff(fc);
}

void emu_audio_reset(void)
{
    if (sound_queue_is_open())
        sound_queue_flush();
    else
        emu_audio_restart();
}

void emu_audio_restart(void)
{
    if (!host_audio_enabled)
        return;

    sound_queue_stop();
    sound_queue_start(GLYNX_AUDIO_SAMPLE_RATE, 2, GLYNX_AUDIO_QUEUE_SIZE, config_audio.buffer_count);
}

bool emu_is_audio_open(void)
{
    return sound_queue_is_open();
}

void emu_save_ram(const char* file_path)
{
    if (!emu_is_empty())
        core->SaveRam(file_path, true);
}

void emu_load_ram(const char* file_path)
{
    if (!emu_is_empty())
    {
        reset_mcp_audio();

        gui_debug_trace_logger_reset("media_change");
        emu_comlynx_stop();
        save_ram();
        core->ResetROM(false);
        core->LoadRam(file_path, true);
        rewind_reset();
    }
}

bool emu_save_state_slot(int index)
{
    if (emu_is_empty())
        return false;

    const char* dir = get_configurated_dir(config_emulator.savestates_dir_option, config_emulator.savestates_path.c_str());
    bool saved = core->SaveState(dir, index, true);
    if (index > 0)
        update_savestates_data();
    return saved;
}

bool emu_load_state_slot(int index)
{
    if (emu_is_empty())
        return false;

    const char* dir = get_configurated_dir(config_emulator.savestates_dir_option, config_emulator.savestates_path.c_str());
    GLYNX_SaveState_Header header = {};
    if (index == 0 && !core->GetSaveStateHeader(index, dir, &header))
        return false;

    emu_comlynx_stop();
    if (!core->LoadState(dir, index))
        return false;

    if (index == 0 && emu_is_paused() && header.screenshot_size > 0)
    {
        GLYNX_Runtime_Info runtime;
        core->GetRuntimeInfo(runtime);
        if (header.screenshot_width == runtime.screen_width && header.screenshot_height == runtime.screen_height &&
            header.screenshot_size == (u32)(runtime.screen_width * runtime.screen_height * 4))
        {
            GLYNX_SaveState_Screenshot screenshot = {};
            screenshot.data = emu_frame_buffer;
            screenshot.size = header.screenshot_size;
            core->GetSaveStateScreenshot(index, dir, &screenshot);
        }
    }

    emu_debug_state_restored();

    if (config_debug.debug)
        emu_debug_update();

    events_sync_input();
    rewind_reset();
    return true;
}

bool emu_save_state_file(const char* file_path)
{
    if (emu_is_empty())
        return false;

    return core->SaveState(file_path, -1, true);
}

bool emu_load_state_file(const char* file_path)
{
    if (emu_is_empty())
        return false;

    emu_comlynx_stop();

    if (!core->LoadState(file_path))
        return false;

    emu_debug_state_restored();

    if (config_debug.debug)
        emu_debug_update();

    events_sync_input();
    rewind_reset();
    return true;
}

void update_savestates_data(void)
{
    emu_savestates_generation++;

    for (int i = 0; i < 5; i++)
    {
        emu_savestates[i].rom_name[0] = 0;
        SafeDeleteArray(emu_savestates_screenshots[i].data);
        emu_savestates_screenshots[i].width = 0;
        emu_savestates_screenshots[i].height = 0;
        emu_savestates_screenshots[i].size = 0;
    }

    if (emu_is_empty())
        return;

    for (int i = 0; i < 5; i++)
    {
        const char* dir = get_configurated_dir(config_emulator.savestates_dir_option, config_emulator.savestates_path.c_str());

        if (!core->GetSaveStateHeader(i + 1, dir, &emu_savestates[i]))
            continue;

        if (emu_savestates[i].screenshot_size > 0)
        {
            emu_savestates_screenshots[i].data = new u8[emu_savestates[i].screenshot_size];
            emu_savestates_screenshots[i].size = emu_savestates[i].screenshot_size;
            bool loaded = core->GetSaveStateScreenshot(i + 1, dir, &emu_savestates_screenshots[i]);
            size_t expected_size = (size_t)emu_savestates_screenshots[i].width * emu_savestates_screenshots[i].height * 4;

            if (!loaded || (emu_savestates_screenshots[i].size != expected_size))
                SafeDeleteArray(emu_savestates_screenshots[i].data);
        }
    }
}


bool emu_add_cheat(const char* cheat)
{
    if (emu_is_rom_loading())
        return false;

    return core->SetCheat(cheat);
}

void emu_clear_cheats(void)
{
    if (emu_is_rom_loading())
        return;

    core->ClearCheats();
}

void emu_get_runtime(GLYNX_Runtime_Info& runtime)
{
    core->GetRuntimeInfo(runtime);
}

double emu_get_frame_rate(void)
{
    if (!IsValidPointer(core))
        return 60.0;

    GLYNX_Runtime_Info runtime;
    emu_get_runtime(runtime);

    return runtime.frame_time > 0.0f ? 1000.0 / runtime.frame_time : 60.0;
}

void emu_get_info(char* info, int buffer_size)
{
    if (!emu_is_empty())
    {
        Media* media = core->GetMedia();
        GLYNX_Runtime_Info runtime;
        core->GetRuntimeInfo(runtime);

        const char* filename = media->GetFileName();
        u32 crc = media->GetCRC();
        int rom_size = media->GetROMSize();
        const char* is_in_database = media->IsInGameDatabase() ? "YES" : "NO";
        const char* format = media->GetFormatName();
        const char* header_name = media->GetHeaderName();
        const char* header_manufacturer = media->GetHeaderManufacturer();
        u16 bank0_page_size = media->GetHeaderBank0PageSize();
        u16 bank1_page_size = media->GetHeaderBank1PageSize();
        GLYNX_Rotation rotation = media->GetRotation();
        bool audin = media->GetAudin();
        GLYNX_EEPROM eeprom = media->GetEEPROM();

        const char* rotation_str = "None";
        switch (rotation)
        {
            case GLYNX_ROTATION_LEFT:
                rotation_str = "Left";
                break;
            case GLYNX_ROTATION_RIGHT:
                rotation_str = "Right";
                break;
            case GLYNX_ROTATION_180:
                rotation_str = "180";
                break;
            default:
                rotation_str = "None";
                break;
        }

        const char* eeprom_str = "None";
        int eeprom_base = eeprom & 0x0F;
        switch (eeprom_base)
        {
            case GLYNX_EEPROM_93C46:
                eeprom_str = "93C46";
                break;
            case GLYNX_EEPROM_93C56:
                eeprom_str = "93C56";
                break;
            case GLYNX_EEPROM_93C66:
                eeprom_str = "93C66";
                break;
            case GLYNX_EEPROM_93C76:
                eeprom_str = "93C76";
                break;
            case GLYNX_EEPROM_93C86:
                eeprom_str = "93C86";
                break;
            default:
                eeprom_str = "None";
                break;
        }

        snprintf(info, buffer_size,
            "File Name: %s\n"
            "CRC: %08X\n"
            "Internal DB: %s\n"
            "Format: %s\n"
            "ROM Size: %d bytes (%d KB)\n"
            "Screen: %dx%d\n"
            "Header Name: %s\n"
            "Header Manufacturer: %s\n"
            "Bank0 Page Size: %d\n"
            "Bank1 Page Size: %d\n"
            "Rotation: %s\n"
            "AUDIN: %s\n"
            "EEPROM: %s%s",
            filename, crc, is_in_database, format, rom_size, rom_size / 1024,
            runtime.screen_width, runtime.screen_height,
            header_name[0] ? header_name : "(none)",
            header_manufacturer[0] ? header_manufacturer : "(none)",
            bank0_page_size, bank1_page_size,
            rotation_str,
            audin ? "Yes" : "No",
            eeprom_str,
            (eeprom & GLYNX_EEPROM_8BIT) ? " (8-bit)" : "");
    }
    else
    {
        snprintf(info, buffer_size, "There is no ROM loaded!");
    }
}

GearlynxCore* emu_get_core(void)
{
    return core;
}

void emu_debug_state_restored(void)
{
    reset_mcp_audio();

    emu_get_core()->GetM6502()->ResetDebuggerExecutionState();
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    emu_get_core()->GetSuzy()->SetSCBAccumulationEnabled(false);
#endif
    emu_debug_command = Debug_Command_None;
    emu_debug_step_frames_pending = 0;
    emu_debug_pc_changed = true;
    emu_debug_scb_count = 0;
}

void emu_debug_step_over(void)
{
    emu_debug_step_frames_pending = 0;
    M6502* processor = emu_get_core()->GetM6502();
    M6502::M6502_State* proc_state = processor->GetState();
    Memory* memory = emu_get_core()->GetMemory();
    u16 pc = proc_state->PC.GetValue();
    GLYNX_Disassembler_Record* record = memory->GetDisassemblerRecord(pc);

    if (IsValidPointer(record) && record->subroutine)
    {
        u16 return_address = pc + record->size;
        processor->AddRunToBreakpoint(return_address);
        emu_debug_command = Debug_Command_Continue;
    }
    else
        emu_debug_command = Debug_Command_Step;

    core->Pause(false);
}

void emu_debug_step_into(void)
{
    emu_debug_step_frames_pending = 0;
    core->Pause(false);
    emu_debug_command = Debug_Command_Step;
}

void emu_debug_step_out(void)
{
    emu_debug_step_frames_pending = 0;
    M6502* processor = emu_get_core()->GetM6502();
    std::stack<M6502::GLYNX_CallStackEntry>* call_stack = processor->GetDisassemblerCallStack();

    if (call_stack->size() > 0)
    {
        M6502::GLYNX_CallStackEntry entry = call_stack->top();
        u16 return_address = entry.back;
        processor->AddRunToBreakpoint(return_address);
        emu_debug_command = Debug_Command_Continue;
    }
    else
        emu_debug_command = Debug_Command_Step;

    core->Pause(false);
}

void emu_debug_step_frame(void)
{
    emu_debug_step_frames(1);
}

void emu_debug_step_frames(int frames)
{
    if (frames < 1)
        frames = 1;

    core->Pause(false);
    core->GetM6502()->ClearRunToBreakpoint();
    emu_debug_step_frames_pending += frames;
    emu_debug_command = Debug_Command_StepFrame;
}

void emu_debug_break(void)
{
    core->Pause(false);
    core->GetM6502()->ClearRunToBreakpoint();
    emu_debug_step_frames_pending = 0;
    if (emu_debug_command == Debug_Command_Continue || emu_debug_command == Debug_Command_StepFrame)
    {
        emu_debug_command = Debug_Command_Step;
    }
}

void emu_debug_continue(void)
{
    core->Pause(false);
    emu_debug_step_frames_pending = 0;
    emu_debug_command = Debug_Command_Continue;
}

void emu_debug_enable(void)
{
    if (config_debug.debug)
        return;

    config_debug.debug = true;
    emu_debug_step_frames_pending = 0;
    emu_set_sprite_bounding_box(config_debug.sprite_bounding_box_mode, config_debug.sprite_bounding_box_decay);
    emu_set_debug_output(config_debug.debug_output_enabled);

    if (emu_is_paused())
    {
        core->Pause(false);
        emu_debug_command = Debug_Command_None;
    }
    else
        emu_debug_command = Debug_Command_Continue;
}

void emu_debug_cancel_step(void)
{
    core->GetM6502()->ClearRunToBreakpoint();
    emu_debug_step_frames_pending = 0;

    if (emu_debug_command != Debug_Command_Continue)
        emu_debug_command = Debug_Command_None;
}

void emu_debug_override_start(bool paused)
{
    debug_start_override = true;
    debug_start_override_paused = paused;
}

void emu_debug_clear_start_override(void)
{
    debug_start_override = false;
}

bool emu_get_start_paused(void)
{
    return debug_start_override ? debug_start_override_paused : config_emulator.start_paused;
}

static void set_debug_start_state(void)
{
    bool paused = emu_debug_monitor_is_running() || emu_get_start_paused();

    emu_debug_command = (config_debug.debug && !paused) ? Debug_Command_Continue : Debug_Command_None;
    emu_debug_step_frames_pending = 0;
}

void emu_set_disassembler_syntax(int syntax)
{
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    if (IsValidPointer(core))
        core->GetM6502()->SetDisassemblerSyntax((GLYNX_Disassembler_Syntax)syntax);
#else
    UNUSED(syntax);
#endif
}

bool emu_save_screenshot(const char* file_path)
{
    if (!core->GetMedia()->IsReady())
        return false;

    GLYNX_Runtime_Info runtime;
    emu_get_runtime(runtime);

    if (!stbi_write_png(file_path, runtime.screen_width, runtime.screen_height, 4, emu_frame_buffer,
        runtime.screen_width * 4))
        return false;

    Log("Screenshot saved to %s", file_path);
    return true;
}

bool emu_save_sprite(const char* file_path, int index, bool checkerboard)
{
    if (index < 0 || index >= DEBUG_MAX_SPRITES)
        return false;

    int width = emu_debug_sprite_widths[index];
    int height = emu_debug_sprite_heights[index];
    u8* buffer = emu_debug_sprite_buffers[index];

    if (!buffer || width <= 0 || height <= 0)
        return false;

    int stride = 512 * 4;
    u8* checker_buffer = NULL;

    if (checkerboard)
    {
        checker_buffer = create_sprite_checkerboard(buffer, width, height);
        buffer = checker_buffer;
        stride = width * 4;
    }

    bool saved = stbi_write_png(file_path, width, height, 4, buffer, stride) != 0;
    SafeDeleteArray(checker_buffer);

    if (!saved)
        return false;

    Log("Sprite saved to %s", file_path);
    return true;
}

int emu_get_screenshot_png(unsigned char** out_buffer)
{
    if (!core->GetMedia()->IsReady())
        return 0;

    GLYNX_Runtime_Info runtime;
    emu_get_runtime(runtime);

    int stride = runtime.screen_width * 4;
    int len = 0;

    *out_buffer = stbi_write_png_to_mem(emu_frame_buffer, stride, 
                                         runtime.screen_width, runtime.screen_height, 
                                         4, &len);

    return len;
}

int emu_get_framebuffer_png(int buffer_index, unsigned char** out_buffer)
{
    if (!core->GetMedia()->IsReady())
        return 0;

    if (buffer_index < 0 || buffer_index > 1)
        return 0;

    update_debug_framebuffers();

    int stride = GLYNX_SCREEN_WIDTH * 4;
    int len = 0;

    *out_buffer = stbi_write_png_to_mem(emu_debug_framebuffer[buffer_index], stride,
                                         GLYNX_SCREEN_WIDTH, GLYNX_SCREEN_HEIGHT,
                                         4, &len);

    return len;
}

int emu_get_sprite_png(int index, bool checkerboard, unsigned char** out_buffer)
{
    if (index < 0 || index >= DEBUG_MAX_SPRITES)
        return 0;

    int width = emu_debug_sprite_widths[index];
    int height = emu_debug_sprite_heights[index];
    u8* buffer = emu_debug_sprite_buffers[index];

    if (!buffer || width <= 0 || height <= 0)
        return 0;

    int stride = 512 * 4;
    int len = 0;
    u8* checker_buffer = NULL;

    if (checkerboard)
    {
        checker_buffer = create_sprite_checkerboard(buffer, width, height);
        buffer = checker_buffer;
        stride = width * 4;
    }

    *out_buffer = stbi_write_png_to_mem(buffer, stride,
                                         width, height,
                                         4, &len);

    SafeDeleteArray(checker_buffer);

    return len;
}

static void save_ram(void)
{
    const char* dir = get_configurated_dir(config_emulator.savefiles_dir_option, config_emulator.savefiles_path.c_str());
    core->SaveRam(dir);
}

static void load_ram(void)
{
    const char* dir = get_configurated_dir(config_emulator.savefiles_dir_option, config_emulator.savefiles_path.c_str());
    core->LoadRam(dir);
}

static void reset_mcp_audio(void)
{
    if (emu_mcp_is_running())
        mcp_manager->GetAudio().Reset();
}

static void reset_buffers(void)
{
    reset_mcp_audio();

    emu_clear_frame_buffer();

    for (int i = 0; i < GLYNX_AUDIO_BUFFER_SIZE; i++)
        audio_buffer[i] = 0;
}

static const char* get_configurated_dir(int location, const char* path)
{
    switch ((Directory_Location)location)
    {
        default:
        case Directory_Location_Default:
            return config_root_path;
        case Directory_Location_ROM:
            return NULL;
        case Directory_Location_Custom:
            return path;
    }
}

static void init_debug(void)
{
    emu_debug_scb_count = 0;

    for (int i = 0; i < 5; i++)
    {
        emu_debug_framebuffer[i] = new u8[256 * 256 * 4];
        memset(emu_debug_framebuffer[i], 0, 256 * 256 * 4);
    }

    for (int i = 0; i < DEBUG_MAX_SPRITES; i++)
    {
        emu_debug_sprite_buffers[i] = new u8[512 * 512 * 4];
        memset(emu_debug_sprite_buffers[i], 0, 512 * 512 * 4);
        emu_debug_sprite_widths[i] = 0;
        emu_debug_sprite_heights[i] = 0;
    }
}

static void destroy_debug(void) 
{
    for (int i = 0; i < 5; i++)
        SafeDeleteArray(emu_debug_framebuffer[i]);

    for (int i = 0; i < DEBUG_MAX_SPRITES; i++)
        SafeDeleteArray(emu_debug_sprite_buffers[i]);
}

static void reset_debug(void)
{
    emu_debug_scb_count = 0;

    for (int i = 0; i < 5; i++)
        memset(emu_debug_framebuffer[i], 0, 256 * 256 * 4);

    for (int i = 0; i < DEBUG_MAX_SPRITES; i++)
    {
        memset(emu_debug_sprite_buffers[i], 0, 512 * 512 * 4);
        emu_debug_sprite_widths[i] = 0;
        emu_debug_sprite_heights[i] = 0;
    }
}

void emu_debug_refresh_sprites(void)
{
    bool accumulated = !is_scb_viewer_open() || config_debug.scb_viewer_mode != 0;

    if (accumulated)
        update_debug_sprites_accumulated();
    else
        update_debug_sprites();

    render_debug_sprites(emu_debug_scb_count, accumulated);
}

void emu_debug_update(void)
{
    if (config_debug.show_frame_buffers || config_debug.show_scb_viewer)
        update_debug_framebuffers();

    if (config_debug.show_scb_viewer && (emu_is_paused() || emu_is_debug_idle()))
        emu_debug_refresh_sprites();
}

static void update_scb_accumulation(void)
{
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    bool viewer = is_scb_viewer_open() && config_debug.scb_viewer_mode == 1;
    core->GetSuzy()->SetSCBAccumulationEnabled(viewer || emu_mcp_is_running());
#endif
}

static bool is_scb_viewer_open(void)
{
    return IsValidPointer(application_sdl_window) && config_debug.debug && config_debug.show_scb_viewer;
}

static void update_debug_framebuffers(void)
{
    u16 vidbas = core->GetSuzy()->GetState()->VIDBAS.value;
    u16 dispadr = core->GetMikey()->GetState()->DISPADR.value & 0xFFFC;
    bool dispadr_flip = IS_SET_BIT(core->GetMikey()->GetState()->DISPCTL, 1);
    if (dispadr_flip)
        dispadr |= 0x0003;
    u16 collbas = core->GetSuzy()->GetState()->COLLBAS.value;
    u16 custom_addr = (u16)config_debug.frame_buffer_custom_address;
    u8* ram = core->GetMemory()->GetRAM();
    u32* palette = core->GetMikey()->GetLcdScreen()->GetRGBA8888Palette();
    if (!palette)
        return;

    int count = GLYNX_SCREEN_WIDTH * GLYNX_SCREEN_HEIGHT;

    u32* frame_buffer_vidbas = (u32*)emu_debug_framebuffer[0];
    u32* frame_buffer_dispadr = (u32*)emu_debug_framebuffer[1];
    u32* frame_buffer_collbas = (u32*)emu_debug_framebuffer[2];
    u32* frame_buffer_custom = (u32*)emu_debug_framebuffer[3];
    u32* frame_buffer_coll_overlay = (u32*)emu_debug_framebuffer[4];

    for (int i = 0; i < count; i++)
    {
        u16 src_vidbas = (u16)(vidbas + (i >> 1));
        u16 src_dispadr = dispadr_flip ? (u16)(dispadr - (i >> 1)) : (u16)(dispadr + (i >> 1));
        u16 src_collbas = (u16)(collbas + (i >> 1));
        u16 src_custom = (u16)(custom_addr + (i >> 1));

        int color_idx_vidbas = i & 1 ? (ram[src_vidbas] & 0x0F) : (ram[src_vidbas] >> 4);
        int nibble_dispadr = (i & 1) ^ (dispadr_flip ? 1 : 0);
        int color_idx_dispadr = nibble_dispadr ? (ram[src_dispadr] & 0x0F) : (ram[src_dispadr] >> 4);
        int color_idx_collbas = i & 1 ? (ram[src_collbas] & 0x0F) : (ram[src_collbas] >> 4);
        int color_idx_custom = i & 1 ? (ram[src_custom] & 0x0F) : (ram[src_custom] >> 4);

        u16 green_vidbas = core->GetMikey()->GetState()->colors[color_idx_vidbas].green;
        u16 bluered_vidbas = core->GetMikey()->GetState()->colors[color_idx_vidbas].bluered;
        u16 green_dispadr = core->GetMikey()->GetState()->colors[color_idx_dispadr].green;
        u16 bluered_dispadr = core->GetMikey()->GetState()->colors[color_idx_dispadr].bluered;
        u16 green_custom = core->GetMikey()->GetState()->colors[color_idx_custom].green;
        u16 bluered_custom = core->GetMikey()->GetState()->colors[color_idx_custom].bluered;

        u16 palette_idx_vidbas = ((green_vidbas & 0x0F) << 8 | (bluered_vidbas & 0xFF)) & 0x0FFF;
        u16 palette_idx_dispadr = ((green_dispadr & 0x0F) << 8 | (bluered_dispadr & 0xFF)) & 0x0FFF;
        u16 palette_idx_custom = ((green_custom & 0x0F) << 8 | (bluered_custom & 0xFF)) & 0x0FFF;

        u32 final_color_vidbas = palette[palette_idx_vidbas];
        u32 final_color_dispadr = palette[palette_idx_dispadr];
        u32 final_color_collbas = emu_collision_palette[color_idx_collbas];
        u32 final_color_custom = palette[palette_idx_custom];

        u32 final_color_coll_overlay = (color_idx_collbas == 0) ? 0x00000000 : emu_collision_palette[color_idx_collbas];

        frame_buffer_vidbas[i] = final_color_vidbas;
        frame_buffer_dispadr[i] = final_color_dispadr;
        frame_buffer_collbas[i] = final_color_collbas;
        frame_buffer_coll_overlay[i] = final_color_coll_overlay;
        frame_buffer_custom[i] = final_color_custom;
    }
}

static void update_debug_sprites(void)
{
    u8* ram = core->GetMemory()->GetRAM();
    Suzy::Suzy_State* suzy_state = core->GetSuzy()->GetState();

    u16 scb_addr;
    if (config_debug.scb_viewer_auto)
    {
        if ((suzy_state->SCBNEXT.value & 0xFF00) != 0)
            scb_addr = suzy_state->SCBNEXT.value;
        else
            scb_addr = suzy_state->SCBADR.value;
    }
    else
    {
        scb_addr = (u16)config_debug.scb_viewer_address;
    }

    u8 pen_map[16];
    memcpy(pen_map, suzy_state->pen_map, 16);
    u16 running_sprhsiz = suzy_state->SPRHSIZ.value;
    u16 running_sprvsiz = suzy_state->SPRVSIZ.value;

    int count = 0;

    while ((scb_addr & 0xFF00) != 0 && count < DEBUG_MAX_SPRITES)
    {
        u16 tmpadr = scb_addr;

        u8 sprctl0 = ram[tmpadr++];
        u8 sprctl1 = ram[tmpadr++];
        u8 sprcoll = ram[tmpadr++];
        u16 scb_next = (u16)(ram[tmpadr] | (ram[(u16)(tmpadr + 1)] << 8));
        tmpadr += 2;

        GLYNX_Debug_SCB_Info& info = emu_debug_scb_info[count];
        info.scb_address = scb_addr;
        info.scb_next = scb_next;
        info.sprctl0 = sprctl0;
        info.sprctl1 = sprctl1;
        info.sprcoll = sprcoll;

        if (IS_SET_BIT(sprctl1, 2))
        {
            info.skipped = true;
            info.bpp = 0;
            info.h_flip = false;
            info.v_flip = false;
            info.type = 0;
            info.literal_only = false;
            info.reload_depth = 0;
            info.reload_palette = false;
            info.hpos = 0;
            info.vpos = 0;
            info.sprdline = 0;
            info.sprhsiz = 0;
            info.sprvsiz = 0;
            info.stretch = 0;
            info.tilt = 0;
            memset(info.pen_map, 0, 16);
            info.hoff = (s16)suzy_state->HOFF.value;
            info.voff = (s16)suzy_state->VOFF.value;

            count++;
            scb_addr = scb_next;
            continue;
        }

        int bpp = ((sprctl0 >> 6) & 0x03) + 1;
        int reload_depth = (sprctl1 >> 4) & 0x03;
        bool reload_palette = IS_NOT_SET_BIT(sprctl1, 3);

        u16 sprdline = (u16)(ram[tmpadr] | (ram[(u16)(tmpadr + 1)] << 8));
        tmpadr += 2;
        s16 hpos = (s16)(u16)(ram[tmpadr] | (ram[(u16)(tmpadr + 1)] << 8));
        tmpadr += 2;
        s16 vpos = (s16)(u16)(ram[tmpadr] | (ram[(u16)(tmpadr + 1)] << 8));
        tmpadr += 2;

        u16 stretch_val = 0;
        u16 tilt_val = 0;

        if (reload_depth >= 1)
        {
            running_sprhsiz = (u16)(ram[tmpadr] | (ram[(u16)(tmpadr + 1)] << 8));
            tmpadr += 2;
            running_sprvsiz = (u16)(ram[tmpadr] | (ram[(u16)(tmpadr + 1)] << 8));
            tmpadr += 2;
        }
        if (reload_depth >= 2)
        {
            stretch_val = (u16)(ram[tmpadr] | (ram[(u16)(tmpadr + 1)] << 8));
            tmpadr += 2;
        }
        if (reload_depth >= 3)
        {
            tilt_val = (u16)(ram[tmpadr] | (ram[(u16)(tmpadr + 1)] << 8));
            tmpadr += 2;
        }

        if (reload_palette)
        {
            const int bytes_to_read = (tmpadr & 0x00FF) == 0xFA ? 6 : 8;
            for (int i = 0; i < bytes_to_read; i++)
            {
                u8 byte = ram[tmpadr++];
                pen_map[(i << 1) + 0] = (byte >> 4) & 0x0F;
                pen_map[(i << 1) + 1] = (byte & 0x0F);
            }
        }

        info.skipped = false;
        info.bpp = bpp;
        info.h_flip = IS_SET_BIT(sprctl0, 5);
        info.v_flip = IS_SET_BIT(sprctl0, 4);
        info.type = (sprctl0 & 0x07);
        info.literal_only = IS_SET_BIT(sprctl1, 7);
        info.reload_depth = reload_depth;
        info.reload_palette = reload_palette;
        info.hpos = hpos;
        info.vpos = vpos;
        info.sprdline = sprdline;
        info.sprhsiz = running_sprhsiz;
        info.sprvsiz = running_sprvsiz;
        info.stretch = stretch_val;
        info.tilt = tilt_val;
        memcpy(info.pen_map, pen_map, 16);
        info.hoff = (s16)suzy_state->HOFF.value;
        info.voff = (s16)suzy_state->VOFF.value;
        info.hsizoff = suzy_state->HSIZOFF.value;
        info.vsizoff = suzy_state->VSIZOFF.value;
        info.vertical_stretch = suzy_state->sprsys_vstrech;

        count++;
        scb_addr = scb_next;
    }

    emu_debug_scb_count = count;
}

static void update_debug_sprites_accumulated(void)
{
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    std::vector<Suzy::GLYNX_SCB_Info>* frame_list = core->GetSuzy()->GetFrameSCBList();

    int count = MIN((int)frame_list->size(), DEBUG_MAX_SPRITES);

    for (int s = 0; s < count; s++)
    {
        Suzy::GLYNX_SCB_Info& src = (*frame_list)[s];
        GLYNX_Debug_SCB_Info& info = emu_debug_scb_info[s];

        info.scb_address = src.scb_address;
        info.scb_next = src.scb_next;
        info.sprctl0 = src.sprctl0;
        info.sprctl1 = src.sprctl1;
        info.sprcoll = src.sprcoll;
        info.skipped = src.skipped;

        if (src.skipped)
        {
            info.bpp = 0;
            info.h_flip = false;
            info.v_flip = false;
            info.type = 0;
            info.literal_only = false;
            info.reload_depth = 0;
            info.reload_palette = false;
            info.hpos = 0;
            info.vpos = 0;
            info.sprdline = 0;
            info.sprhsiz = 0;
            info.sprvsiz = 0;
            info.stretch = 0;
            info.tilt = 0;
            memset(info.pen_map, 0, 16);
            info.hoff = src.hoff;
            info.voff = src.voff;
            continue;
        }

        info.bpp = ((src.sprctl0 >> 6) & 0x03) + 1;
        info.h_flip = IS_SET_BIT(src.sprctl0, 5);
        info.v_flip = IS_SET_BIT(src.sprctl0, 4);
        info.type = (src.sprctl0 & 0x07);
        info.literal_only = IS_SET_BIT(src.sprctl1, 7);
        info.reload_depth = (src.sprctl1 >> 4) & 0x03;
        info.reload_palette = IS_NOT_SET_BIT(src.sprctl1, 3);
        info.hpos = src.hpos;
        info.vpos = src.vpos;
        info.sprdline = src.sprdline;
        info.sprhsiz = src.sprhsiz;
        info.sprvsiz = src.sprvsiz;
        info.stretch = src.stretch;
        info.tilt = src.tilt;
        memcpy(info.pen_map, src.pen_map, 16);
        info.hoff = src.hoff;
        info.voff = src.voff;
        info.hsizoff = src.hsizoff;
        info.vsizoff = src.vsizoff;
        info.vertical_stretch = src.vertical_stretch;
    }

    emu_debug_scb_count = count;
#endif
}

struct SpriteShiftReg
{
    u8* ram;
    u16 address;
    u8 current;
    s32 bit;
};

struct SpriteQuadPos
{
    bool left;
    bool up;
};

static const int k_sprite_buf_w = 512;
static const int k_sprite_buf_h = 512;
static const u32 k_sprite_sreg_eof = 0xFFFFFFFFu;
static const u8 k_sprite_max_line_size = 200;

static const int k_sprite_quad_seq[4][4] = {
    { 0, 2, 3, 1 },
    { 1, 0, 2, 3 },
    { 2, 3, 1, 0 },
    { 3, 1, 0, 2 }
};

static void shift_reg_reset(SpriteShiftReg* sr, u16 addr)
{
    sr->address = addr;
    sr->current = sr->ram[addr];
    sr->bit = 7;
}

static u32 shift_reg_get_bits(SpriteShiftReg* sr, int n, u16 stop_addr)
{
    if (sr->address == stop_addr)
        return k_sprite_sreg_eof;

    int bits_in_current = sr->bit + 1;
    u16 bytes_remaining = (u16)((stop_addr - 1) - sr->address);
    int remaining = bits_in_current + (int)bytes_remaining * 8;

    if (n >= remaining)
        return k_sprite_sreg_eof;

    u32 value = 0;
    int need = n;

    while (need > 0)
    {
        if (sr->bit < 0)
        {
            sr->address++;
            sr->current = sr->ram[sr->address];
            sr->bit = 7;
        }

        value = (value << 1) | ((sr->current >> sr->bit) & 1);
        sr->bit--;
        need--;
    }

    return value;
}

static SpriteQuadPos get_sprite_quad_pos(int qi, int sq, int fl)
{
    int fq = k_sprite_quad_seq[sq][qi] ^ fl;
    SpriteQuadPos result;
    result.left = (fq & 1) != 0;
    result.up = (fq & 2) != 0;
    return result;
}

static bool is_sprite_pen_transparent(int type, u8 pen)
{
    switch (type & 0x07)
    {
        case 0: // BACKGROUND
        case 1: // BACKGROUND NON-COLLIDING
            return false;
        case 2: // BOUNDARY-SHADOW
        case 3: // BOUNDARY
            return (pen == 0x00) || (pen == 0x0F);
        default:
            return pen == 0x00;
    }
}

static u8* create_sprite_checkerboard(const u8* source, int width, int height)
{
    u8* output = new u8[width * height * 4];
    int cell_size = EMU_DEBUG_CHECKER_SIZE(width, height);

    for (int y = 0; y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            const u8* pixel = source + (((y * k_sprite_buf_w) + x) << 2);
            u8* destination = output + (((y * width) + x) << 2);

            if (pixel[3] != 0)
            {
                memcpy(destination, pixel, 4);
                continue;
            }

            bool dark = (((x / cell_size) + (y / cell_size)) & 1) != 0;
            memset(destination, dark ? EMU_DEBUG_CHECKER_DARK : EMU_DEBUG_CHECKER_LIGHT, 3);
            destination[3] = 255;
        }
    }

    return output;
}

static u8* load_captured_sprite(int index)
{
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    static u8 captured_ram[0x10000];

    const Suzy::GLYNX_SCB_Info& src = (*core->GetSuzy()->GetFrameSCBList())[index];

    if (!src.data_captured)
        return NULL;

    const u8* data = core->GetSuzy()->GetFrameSCBData()->data() + src.data_offset;
    u32 first = MIN(src.data_size, 0x10000 - (u32)src.sprdline);

    memcpy(captured_ram + src.sprdline, data, first);
    memcpy(captured_ram, data + first, src.data_size - first);

    return captured_ram;
#else
    UNUSED(index);
    return NULL;
#endif
}

static void render_debug_sprites(int count, bool accumulated)
{
    u32* palette = core->GetMikey()->GetLcdScreen()->GetRGBA8888Palette();
    if (!palette)
        return;

    Mikey::Mikey_State* mikey_state = core->GetMikey()->GetState();

    for (int s = 0; s < count; s++)
    {
        GLYNX_Debug_SCB_Info& info = emu_debug_scb_info[s];
        u32* buf = (u32*)emu_debug_sprite_buffers[s];
        memset(buf, 0, k_sprite_buf_w * k_sprite_buf_h * 4);
        emu_debug_sprite_widths[s] = 0;
        emu_debug_sprite_heights[s] = 0;
        info.bbox_x = 0;
        info.bbox_y = 0;
        info.bbox_w = 0;
        info.bbox_h = 0;

        if (info.skipped)
        {
            info.status = Debug_SCB_Status_Skipped;
            continue;
        }

        u8* ram = accumulated ? load_captured_sprite(s) : core->GetMemory()->GetRAM();

        if (!IsValidPointer(ram))
        {
            info.status = Debug_SCB_Status_NotCaptured;
            continue;
        }

        info.status = Debug_SCB_Status_NoPixels;

        int bpp = info.bpp;
        bool literal_only = info.literal_only;
        u16 sprdline = info.sprdline;
        u16 cur_sprhsiz = info.sprhsiz;
        u16 cur_sprvsiz = info.sprvsiz;
        u16 stretch_val = info.stretch;
        u16 tilt_val = info.tilt;
        u16 hsizoff = info.hsizoff;
        u16 vsizoff = info.vsizoff;
        bool vertical_stretch = info.vertical_stretch;
        int flip = (info.h_flip ? 1 : 0) | (info.v_flip ? 2 : 0);
        bool start_up = IS_SET_BIT(info.sprctl1, 1);
        bool start_left = IS_SET_BIT(info.sprctl1, 0);
        int start_quad = (start_left ? 1 : 0) | (start_up ? 2 : 0);

        if (ram[sprdline] > k_sprite_max_line_size)
        {
            info.status = Debug_SCB_Status_Invalid;
            continue;
        }

        // First pass: compute bounding box
        s32 min_x = 0x7FFF, max_x = -0x7FFF;
        s32 min_y = 0x7FFF, max_y = -0x7FFF;
        bool bbox_valid = false;
        bool bbox_done = false;

        SpriteShiftReg sr;
        sr.ram = ram;
        sr.address = 0;
        sr.current = 0;
        sr.bit = -1;
        u16 cur_sprdline_bb = sprdline;
        u16 cur_sprhsiz_bb = cur_sprhsiz;
        u16 cur_sprvsiz_bb = cur_sprvsiz;

        int quadrant = 0;
        SpriteQuadPos pos = get_sprite_quad_pos(quadrant, start_quad, flip);
        SpriteQuadPos size_pos = get_sprite_quad_pos(quadrant, start_quad, 0);
        SpriteQuadPos start_pos = pos;
        s32 dx = pos.left ? -1 : +1;
        s32 dy = pos.up ? -1 : +1;
        s32 cur_y = 0;
        u16 vsizacum = size_pos.up ? 0 : vsizoff;
        u16 tiltacum = 0;
        s32 base_hpos_bb = 0;
        int safety = 0;

        while (safety++ < k_suzy_scb_max_lines && !bbox_done)
        {
            u8 sprdoff = ram[cur_sprdline_bb];
            if (sprdoff > k_sprite_max_line_size)
                break;

            u16 next_ptr = (u16)(cur_sprdline_bb + (u16)sprdoff);
            u16 data_begin = (u16)(cur_sprdline_bb + 1);
            u16 data_end = next_ptr;

            if (sprdoff <= 1)
            {
                if (sprdoff == 0)
                    break;

                quadrant = (quadrant + 1) & 3;
                pos = get_sprite_quad_pos(quadrant, start_quad, flip);
                size_pos = get_sprite_quad_pos(quadrant, start_quad, 0);
                dx = pos.left ? -1 : +1;
                dy = pos.up ? -1 : +1;
                cur_y = 0;
                vsizacum = size_pos.up ? 0 : vsizoff;
                if (pos.up != start_pos.up)
                    cur_y += dy;
                cur_sprdline_bb = next_ptr;
                continue;
            }

            vsizacum = vsizacum + cur_sprvsiz_bb;
            s16 pixel_height = MIN((s16)(vsizacum >> 8), (s16)k_sprite_buf_h);
            vsizacum &= 0x00FF;

            for (int row = 0; row < pixel_height && !bbox_done; row++)
            {
                s32 start_x = base_hpos_bb;
                if (pos.left != start_pos.left)
                    start_x += dx;

                shift_reg_reset(&sr, data_begin);
                u32 h_accum = size_pos.left ? 0 : hsizoff;
                s32 x = start_x;

                if (literal_only)
                {
                    while (sr.address != data_end)
                    {
                        u32 pi = shift_reg_get_bits(&sr, bpp, data_end);
                        if (pi == k_sprite_sreg_eof)
                            break;

                        h_accum += (u32)cur_sprhsiz_bb;
                        s32 pc = (s32)(h_accum >> 8);
                        h_accum &= 0xFF;

                        for (s32 p = 0; p < pc; p++)
                        {
                            min_x = MIN(x, min_x);
                            max_x = MAX(x, max_x);
                            x += dx;
                        }
                    }
                }
                else
                {
                    while (sr.address != data_end)
                    {
                        u32 header = shift_reg_get_bits(&sr, 5, data_end);
                        if (header == 0 || header == k_sprite_sreg_eof)
                            break;

                        u32 is_lit = header >> 4;
                        u32 cnt = (header & 0x0F) + 1;

                        if (is_lit)
                        {
                            while (cnt--)
                            {
                                u32 pi = shift_reg_get_bits(&sr, bpp, data_end);

                                if (pi == k_sprite_sreg_eof)
                                    break;

                                h_accum += (u32)cur_sprhsiz_bb;
                                s32 pc = (s32)(h_accum >> 8);
                                h_accum &= 0xFF;

                                for (s32 p = 0; p < pc; p++)
                                {
                                    min_x = MIN(x, min_x);
                                    max_x = MAX(x, max_x);
                                    x += dx;
                                }
                            }
                        }
                        else
                        {
                            u32 pi = shift_reg_get_bits(&sr, bpp, data_end);
                            if (pi == k_sprite_sreg_eof)
                                break;

                            while (cnt--)
                            {
                                h_accum += (u32)cur_sprhsiz_bb;
                                s32 pc = (s32)(h_accum >> 8);
                                h_accum &= 0xFF;

                                for (s32 p = 0; p < pc; p++)
                                {
                                    min_x = MIN(x, min_x);
                                    max_x = MAX(x, max_x);
                                    x += dx;
                                }
                            }
                        }
                    }
                }

                if (!bbox_done && x != start_x)
                {
                    min_y = MIN(cur_y, min_y);
                    max_y = MAX(cur_y, max_y);
                    bbox_valid = true;

                    if ((max_x - min_x) >= k_sprite_buf_w && (max_y - min_y) >= k_sprite_buf_h)
                    {
                        bbox_done = true;
                        break;
                    }
                }

                if (!bbox_done)
                {
                    cur_y += dy;
                    tiltacum = (u16)(tiltacum + tilt_val);
                    base_hpos_bb += (s16)tiltacum >> 8;
                    tiltacum &= 0x00FF;
                    cur_sprhsiz_bb += stretch_val;
                }
            }

            if (!bbox_done)
            {
                if (vertical_stretch)
                    cur_sprvsiz_bb += (s16)stretch_val * (s16)pixel_height;

                cur_sprdline_bb = next_ptr;
            }
        }

        if (!bbox_valid || min_x > max_x || min_y > max_y)
            continue;

        int spr_w = MIN((int)(max_x - min_x + 1), k_sprite_buf_w);
        int spr_h = MIN((int)(max_y - min_y + 1), k_sprite_buf_h);

        if (spr_w <= 0 || spr_h <= 0)
            continue;

        emu_debug_sprite_widths[s] = spr_w;
        emu_debug_sprite_heights[s] = spr_h;
        info.bbox_x = min_x;
        info.bbox_y = min_y;
        info.bbox_w = (int)(max_x - min_x + 1);
        info.bbox_h = (int)(max_y - min_y + 1);

        s32 screen_x = (s16)(u16)(info.hpos - info.hoff);
        s32 screen_y = (s16)(u16)(info.vpos - info.voff);
        bool on_screen = (screen_x + max_x >= 0) && (screen_x + min_x < GLYNX_SCREEN_WIDTH) &&
                         (screen_y + max_y >= 0) && (screen_y + min_y < GLYNX_SCREEN_HEIGHT);

        info.status = on_screen ? Debug_SCB_Status_Drawn : Debug_SCB_Status_Offscreen;

        s32 ox = -min_x;
        s32 oy = -min_y;

        // Clamp offsets so pixels land within the buffer
        if (ox + max_x >= k_sprite_buf_w)
            ox = k_sprite_buf_w - 1 - max_x;
        if (oy + max_y >= k_sprite_buf_h)
            oy = k_sprite_buf_h - 1 - max_y;
        if (ox < -min_x)
            ox = MAX(ox, 0);
        if (oy < -min_y)
            oy = MAX(oy, 0);

        // Second pass: render pixels
        sr.ram = ram;
        sr.address = 0;
        sr.current = 0;
        sr.bit = -1;
        u16 cur_sprdline_r = sprdline;
        u16 cur_sprhsiz_r = cur_sprhsiz;
        u16 cur_sprvsiz_r = cur_sprvsiz;

        quadrant = 0;
        pos = get_sprite_quad_pos(quadrant, start_quad, flip);
        size_pos = get_sprite_quad_pos(quadrant, start_quad, 0);
        start_pos = pos;
        dx = pos.left ? -1 : +1;
        dy = pos.up ? -1 : +1;
        cur_y = 0;
        vsizacum = size_pos.up ? 0 : vsizoff;
        tiltacum = 0;
        s32 base_hpos_r = 0;
        safety = 0;

        while (safety++ < k_suzy_scb_max_lines)
        {
            u8 sprdoff = ram[cur_sprdline_r];
            if (sprdoff > k_sprite_max_line_size)
                break;
            u16 next_ptr = (u16)(cur_sprdline_r + (u16)sprdoff);
            u16 data_begin = (u16)(cur_sprdline_r + 1);
            u16 data_end = next_ptr;

            if (sprdoff <= 1)
            {
                if (sprdoff == 0)
                    break;

                quadrant = (quadrant + 1) & 3;
                pos = get_sprite_quad_pos(quadrant, start_quad, flip);
                size_pos = get_sprite_quad_pos(quadrant, start_quad, 0);
                dx = pos.left ? -1 : +1;
                dy = pos.up ? -1 : +1;
                cur_y = 0;
                vsizacum = size_pos.up ? 0 : vsizoff;
                if (pos.up != start_pos.up)
                    cur_y += dy;
                cur_sprdline_r = next_ptr;
                continue;
            }

            vsizacum = vsizacum + cur_sprvsiz_r;
            s16 pixel_height = MIN((s16)(vsizacum >> 8), (s16)k_sprite_buf_h);
            vsizacum &= 0x00FF;

            for (int row = 0; row < pixel_height; row++)
            {
                s32 start_x = base_hpos_r;
                if (pos.left != start_pos.left)
                    start_x += dx;

                shift_reg_reset(&sr, data_begin);
                u32 h_accum = size_pos.left ? 0 : hsizoff;
                s32 x = start_x;

                if (literal_only)
                {
                    while (sr.address != data_end)
                    {
                        u32 pi = shift_reg_get_bits(&sr, bpp, data_end);
                        if (pi == k_sprite_sreg_eof)
                            break;

                        u8 pen = info.pen_map[pi & 0x0F];
                        bool transparent = is_sprite_pen_transparent(info.type, pen);
                        h_accum += (u32)cur_sprhsiz_r;
                        s32 pc = (s32)(h_accum >> 8);
                        h_accum &= 0xFF;

                        for (s32 p = 0; p < pc; p++)
                        {
                            s32 px = x + ox;
                            s32 py = cur_y + oy;

                            if (!transparent && (u32)px < (u32)k_sprite_buf_w && (u32)py < (u32)k_sprite_buf_h)
                            {
                                u16 gr = mikey_state->colors[pen].green;
                                u16 br = mikey_state->colors[pen].bluered;
                                u16 pidx = ((gr & 0x0F) << 8 | (br & 0xFF)) & 0x0FFF;
                                buf[py * k_sprite_buf_w + px] = palette[pidx] | 0xFF000000u;
                            }
                            x += dx;
                        }
                    }
                }
                else
                {
                    while (sr.address != data_end)
                    {
                        u32 header = shift_reg_get_bits(&sr, 5, data_end);
                        if (header == 0 || header == k_sprite_sreg_eof)
                            break;

                        u32 is_lit = header >> 4;
                        u32 cnt = (header & 0x0F) + 1;

                        if (is_lit)
                        {
                            while (cnt--)
                            {
                                u32 pi = shift_reg_get_bits(&sr, bpp, data_end);
                                if (pi == k_sprite_sreg_eof)
                                    break;

                                u8 pen = info.pen_map[pi & 0x0F];
                                bool transparent = is_sprite_pen_transparent(info.type, pen);
                                h_accum += (u32)cur_sprhsiz_r;
                                s32 pc = (s32)(h_accum >> 8);
                                h_accum &= 0xFF;

                                for (s32 p = 0; p < pc; p++)
                                {
                                    s32 px = x + ox;
                                    s32 py = cur_y + oy;

                                    if (!transparent && (u32)px < (u32)k_sprite_buf_w && (u32)py < (u32)k_sprite_buf_h)
                                    {
                                        u16 gr = mikey_state->colors[pen].green;
                                        u16 br = mikey_state->colors[pen].bluered;
                                        u16 pidx = ((gr & 0x0F) << 8 | (br & 0xFF)) & 0x0FFF;
                                        buf[py * k_sprite_buf_w + px] = palette[pidx] | 0xFF000000u;
                                    }
                                    x += dx;
                                }
                            }
                        }
                        else
                        {
                            u32 pi = shift_reg_get_bits(&sr, bpp, data_end);
                            if (pi == k_sprite_sreg_eof)
                                break;

                            u8 pen = info.pen_map[pi & 0x0F];
                            bool transparent = is_sprite_pen_transparent(info.type, pen);

                            while (cnt--)
                            {
                                h_accum += (u32)cur_sprhsiz_r;
                                s32 pc = (s32)(h_accum >> 8);
                                h_accum &= 0xFF;

                                for (s32 p = 0; p < pc; p++)
                                {
                                    s32 px = x + ox;
                                    s32 py = cur_y + oy;

                                    if (!transparent && (u32)px < (u32)k_sprite_buf_w && (u32)py < (u32)k_sprite_buf_h)
                                    {
                                        u16 gr = mikey_state->colors[pen].green;
                                        u16 br = mikey_state->colors[pen].bluered;
                                        u16 pidx = ((gr & 0x0F) << 8 | (br & 0xFF)) & 0x0FFF;
                                        buf[py * k_sprite_buf_w + px] = palette[pidx] | 0xFF000000u;
                                    }
                                    x += dx;
                                }
                            }
                        }
                    }
                }

                cur_y += dy;
                tiltacum = (u16)(tiltacum + tilt_val);
                base_hpos_r += (s16)tiltacum >> 8;
                tiltacum &= 0x00FF;
                cur_sprhsiz_r += stretch_val;
            }

            if (vertical_stretch)
                cur_sprvsiz_r += (s16)stretch_val * (s16)pixel_height;

            cur_sprdline_r = next_ptr;
        }
    }

    // Clear remaining slots
    for (int idx = count; idx < DEBUG_MAX_SPRITES; idx++)
    {
        if (emu_debug_sprite_widths[idx] == 0)
            continue;

        memset(emu_debug_sprite_buffers[idx], 0, k_sprite_buf_w * k_sprite_buf_h * 4);
        emu_debug_sprite_widths[idx] = 0;
        emu_debug_sprite_heights[idx] = 0;
    }
}

bool emu_start_vgm_recording(const char* file_path)
{
    if (!core->GetMedia()->IsReady())
        return false;

    if (core->GetAudio()->IsVgmRecording())
    {
        emu_stop_vgm_recording();
    }

    // Atari Lynx Mikey chip clock rate is 16 MHz
    const int clock_rate = 16000000;
    Media* media = core->GetMedia();
    VgmMetadata metadata;
    metadata.game_name = media->IsInGameDatabase() ? media->GetGameDatabaseName() : media->GetFileName();
    metadata.system_name = "Atari Lynx";
    metadata.comment = "Created with " GLYNX_TITLE " " GLYNX_VERSION;

    if (!core->GetAudio()->StartVgmRecording(file_path, clock_rate, metadata))
        return false;

    Log("VGM recording started: %s", file_path);
    return true;
}

void emu_stop_vgm_recording(void)
{
    if (core->GetAudio()->IsVgmRecording())
    {
        core->GetAudio()->StopVgmRecording();
        Log("VGM recording stopped");
    }
}

bool emu_is_vgm_recording(void)
{
    return core->GetAudio()->IsVgmRecording();
}

bool emu_start_video_recording(const char* file_path)
{
    if (!core->GetMedia()->IsReady())
        return false;

    if (video_recorder_is_recording() && !emu_stop_video_recording())
        return false;

    GLYNX_Runtime_Info runtime;
    emu_get_runtime(runtime);

    int width = 0;
    int height = 0;
    video_recording_output = ogl_renderer_get_output_size(&width, &height) && (width > 1) && (height > 1);
    emu_video_recording_frame_pending = false;

    if (video_recording_output)
    {
        width &= ~1;
        height &= ~1;
    }
    else
        get_video_recording_size(runtime, &width, &height);

    if (!video_recorder_start(file_path, width, height, emu_get_frame_rate(), GLYNX_AUDIO_SAMPLE_RATE, (Video_Recorder_Quality)config_video.recording_quality))
        return false;

    Log("Video recording started: %s (%dx%d%s)", file_path, width, height, video_recording_output ? ", shader output" : "");
    return true;
}

bool emu_stop_video_recording(void)
{
    if (!video_recorder_is_recording())
        return false;

    ogl_renderer_flush_recording();
    if (!video_recorder_stop())
        return false;

    Log("Video recording stopped");
    return true;
}

bool emu_is_video_recording(void)
{
    return video_recorder_is_recording();
}

static void get_video_recording_size(const GLYNX_Runtime_Info& runtime, int* width, int* height)
{
    int selected_ratio = config_debug.debug ? 0 : config_video.ratio;
    float ratio = 0.0f;

    if (config_video.recording_ratio > 0)
        selected_ratio = config_video.recording_ratio - 1;

    switch (selected_ratio)
    {
        case 1:
            ratio = 4.0f / 3.0f;
            break;
        case 2:
            ratio = 16.0f / 9.0f;
            break;
        case 3:
            ratio = 16.0f / 10.0f;
            break;
        default:
            ratio = (float)runtime.screen_width / (float)runtime.screen_height;
    }

    *height = runtime.screen_height * config_video.recording_scale;
    *width = (int)roundf((float)*height * ratio);
    *width += *width & 1;
    *height += *height & 1;
}

void emu_mcp_set_transport(int mode, int tcp_port, const char* tcp_address)
{
    if (mcp_manager)
    mcp_manager->SetTransportMode((McpTransportMode)mode, tcp_port, tcp_address);
}

void emu_mcp_start(void)
{
    if (mcp_manager)
        mcp_manager->Start();
}

void emu_mcp_stop(void)
{
    if (mcp_manager)
        mcp_manager->Stop();
}

bool emu_mcp_is_running(void)
{
    return mcp_manager && mcp_manager->IsRunning();
}

int emu_mcp_get_transport_mode(void)
{
    return mcp_manager ? mcp_manager->GetTransportMode() : -1;
}

const char* emu_mcp_get_http_address(void)
{
    return mcp_manager ? mcp_manager->GetTcpAddress() : "";
}

int emu_mcp_get_http_port(void)
{
    return mcp_manager ? mcp_manager->GetTcpPort() : 0;
}

void emu_mcp_pump_commands(void)
{
    if (mcp_manager && mcp_manager->IsRunning())
        mcp_manager->PumpCommands(core);
}

bool emu_comlynx_connect(int session)
{
    if (!comlynx_manager)
        return false;

    config_emulator.ffwd = false;
    config_audio.sync = true;

    rewind_reset();

    bool started = comlynx_manager->Connect((u8)session, core->GetComLynxCycle());

    emu_comlynx_pump();

    return started;
}

void emu_comlynx_stop(void)
{
    if (comlynx_manager)
        comlynx_manager->Stop();

    if (core && comlynx_cable_applied)
    {
        core->SetComLynxCableConnected(false);
        comlynx_cable_applied = false;
    }
}

void emu_comlynx_pump(void)
{
    if (!comlynx_manager || !core)
        return;

    bool cable_connected = comlynx_manager->IsCableConnected();

    if (cable_connected != comlynx_cable_applied)
    {
        core->SetComLynxCableConnected(cable_connected);
        comlynx_cable_applied = cable_connected;
    }
}

bool emu_comlynx_is_active(void)
{
    return comlynx_manager && comlynx_manager->IsActive();
}

bool emu_comlynx_is_cable_connected(void)
{
    return comlynx_manager && comlynx_manager->IsCableConnected();
}

ComLynxStatus emu_comlynx_get_status(void)
{
    if (comlynx_manager)
        return comlynx_manager->GetStatus();

    ComLynxStatus status = {};
    status.mode = ComLynxModeDisabled;

    return status;
}

void emu_comlynx_reset_metrics(void)
{
    if (comlynx_manager)
        comlynx_manager->ResetMetrics();
}

void emu_comlynx_set_normal_barrier_stall_us(u32 stall_us)
{
    if (comlynx_manager)
        comlynx_manager->SetNormalBarrierStallUs(stall_us);
}

static void comlynx_publish_callback(u64 start_cycle, u32 bit_cycles, u16 bits, void* user_data)
{
    ComLynxManager* manager = (ComLynxManager*)user_data;

    if (manager)
        manager->PublishFrame(start_cycle, bit_cycles, bits);
}

static bool comlynx_sample_callback(u64 cycle, void* user_data)
{
    ComLynxManager* manager = (ComLynxManager*)user_data;
    return manager ? manager->SampleLine(cycle) : true;
}

static void comlynx_break_callback(bool asserted, u64 cycle, void* user_data)
{
    ComLynxManager* manager = (ComLynxManager*)user_data;

    if (manager)
        manager->SetBreak(asserted, cycle);
}

static void comlynx_sync_callback(u64 cycles, u32 promise_cycles, void* user_data)
{
    ComLynxManager* manager = (ComLynxManager*)user_data;

    if (manager)
        manager->Synchronize(cycles, promise_cycles);
}

static bool comlynx_turbo_sample_callback(u64 cycle, void* user_data)
{
    ComLynxManager* manager = (ComLynxManager*)user_data;
    return manager ? manager->SampleLineTurbo(cycle) : true;
}

static void comlynx_turbo_sync_callback(u64 cycles, void* user_data)
{
    ComLynxManager* manager = (ComLynxManager*)user_data;

    if (manager)
        manager->SynchronizeTurbo(cycles);
}

void emu_debug_monitor_start(int port)
{
    if (debug_monitor)
    {
        if (debug_monitor->IsRunning())
            debug_monitor->Stop();

        SafeDelete(debug_monitor);
        debug_monitor = new DebugMonitorServer(port);
        debug_monitor->Init(core);
        if (!debug_monitor->Start())
        {
            SafeDelete(debug_monitor);
            return;
        }

        // Start framebuffer stream server on port+1
        SafeDelete(fb_server);
        fb_server = new FramebufferServer(port + 1);
        if (!fb_server->Start())
        {
            Error("[DebugMonitor] Failed to start framebuffer stream on port %d", port + 1);
            SafeDelete(fb_server);
        }
    }
}

bool emu_debug_monitor_is_running(void)
{
    return debug_monitor && debug_monitor->IsRunning();
}

int emu_debug_monitor_get_port(void)
{
    return debug_monitor ? debug_monitor->GetPort() : 0;
}

const char* emu_debug_monitor_get_address(void)
{
    return debug_monitor ? debug_monitor->GetAddress() : "";
}

void emu_debug_monitor_pump_commands(void)
{
    if (debug_monitor && debug_monitor->IsRunning())
        debug_monitor->PumpCommands();
}

void emu_debug_monitor_notify_resumed(void)
{
    if (debug_monitor && debug_monitor->IsRunning())
        debug_monitor->NotifyResumed();
}

void emu_debug_monitor_notify_stopped(bool breakpoint_hit, u16 pc)
{
    if (debug_monitor && debug_monitor->IsRunning())
        debug_monitor->NotifyStopped(breakpoint_hit ? DM_STOP_BREAKPOINT : DM_STOP_STEP, pc);
}

void emu_debug_monitor_push_frame(void)
{
    if (fb_server && fb_server->IsRunning())
    {
        GLYNX_Runtime_Info runtime;
        emu_get_runtime(runtime);
        fb_server->PushFrame(emu_frame_buffer, runtime.screen_width, runtime.screen_height, runtime.screen_width);
    }
}

void emu_render_current_frame(void)
{
    LcdScreen* lcd_screen = core->GetMikey()->GetLcdScreen();

    if (!core->GetMedia()->IsBiosLoaded())
    {
        lcd_screen->RenderNoBiosScreen(emu_frame_buffer);
        return;
    }

    if (!core->GetMikey()->IsPoweredOn())
    {
        lcd_screen->RenderNoPowerScreen(emu_frame_buffer);
        return;
    }

    lcd_screen->SetBuffer(emu_frame_buffer);
    lcd_screen->EndFrame(core->GetMedia()->GetRotation());

    if (config_debug.debug)
        emu_debug_update();
}

void emu_reset_rewind_timing(void)
{
    reset_rewind_timing();
}
