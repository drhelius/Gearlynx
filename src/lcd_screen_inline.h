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

#ifndef LCD_SCREEN_INLINE_H
#define LCD_SCREEN_INLINE_H

#include "lcd_screen.h"
#include "mikey.h"
#include "memory.h"
#include "bus.h"

INLINE void LcdScreen::Update(u32 cycles)
{
    m_state.current_cycle += cycles;

    if (m_state.in_vblank)
        return;

    if (m_state.dma_burst_count >= k_dma_bursts_per_line && m_state.pixel_count >= GLYNX_SCREEN_WIDTH)
        return;

    while (m_state.pixel_count < GLYNX_SCREEN_WIDTH && m_state.pixel_next_at <= m_state.current_cycle)
    {
        DrawPixel();
        m_state.pixel_next_at += k_pixel_spacing_cycles;
    }

    while (m_state.dma_burst_count < k_dma_bursts_per_line && m_state.dma_next_at <= m_state.current_cycle)
    {
        DoDMA(m_state.current_cycle - m_state.dma_next_at);
        m_state.dma_burst_count++;
        m_state.dma_next_at += k_dma_spacing_cycles;
    }
}

INLINE void LcdScreen::ResetLine(u32 cycles)
{
    m_state.current_cycle = cycles;
}

INLINE void LcdScreen::ResetVisibleLine(u8 line)
{
    m_state.current_line = line;
    m_state.dma_next_at = m_state.rendering_offset + k_dma_request_cycles;
    m_state.dma_burst_count = 0;
    m_state.dma_buffer_half = 16;
    m_state.pixel_next_at = m_state.rendering_offset + k_palette_lookup_cycles;
    m_state.pixel_count = (line < GLYNX_SCREEN_HEIGHT) ? 0 : GLYNX_SCREEN_WIDTH;
    m_state.pixel_buffer_read_pos = 0;
    m_state.line_dst_offset = m_state.current_line * GLYNX_SCREEN_WIDTH;
}

INLINE void LcdScreen::ClearLine(u8 line)
{
    u32 offset = line * GLYNX_SCREEN_WIDTH;
    memset(&m_screen_buffer[offset], 0, GLYNX_SCREEN_WIDTH * sizeof(u16));
}

INLINE void LcdScreen::FinishLine()
{
    if (m_state.in_vblank)
        return;

    while (m_state.pixel_count < GLYNX_SCREEN_WIDTH)
    {
        DrawPixel();
    }
}

INLINE void LcdScreen::FirstDMA(u32 elapsed)
{
    Mikey::Mikey_State* mikey_state = m_mikey->GetState();

    m_state.dma_current_src_addr = mikey_state->dispadr_latch;

    // FLIP bit
    if (IS_SET_BIT(mikey_state->DISPCTL, 1))
        m_state.dma_current_src_addr |= 0x0003;

    m_state.dma_buffer_half = 0;

    DoDMA(elapsed);
}

INLINE void LcdScreen::ConfigureLineTiming()
{
    Mikey::Mikey_State* mikey_state = m_mikey->GetState();
    u8 t0_backup = mikey_state->timers[0].backup;
    u32 t0_period = mikey_state->timers[0].internal_period_cycles;

    m_state.line_cycles = (t0_backup + 1) * t0_period;
    m_state.rendering_offset = MAX(0, (int)m_state.line_cycles - (int)k_active_start_cycles);
}

INLINE void LcdScreen::UpdatePalette(int index, u16 color)
{
    assert(index < 16 && index >= 0);
    m_state.current_palette[index] = color;
}

INLINE void LcdScreen::SetBuffer(u8* frame_buffer)
{
    m_frame_buffer = frame_buffer;
}

INLINE u8* LcdScreen::GetBuffer()
{
    return m_frame_buffer;
}

INLINE u32* LcdScreen::GetRGBA8888Palette()
{
    return m_rgba8888_palette;
}

INLINE GLYNX_Pixel_Format LcdScreen::GetPixelFormat()
{
    return m_pixel_format;
}

INLINE void LcdScreen::SetVBlank(bool vblank)
{
    m_state.in_vblank = vblank;
}

INLINE void LcdScreen::SetBlankLine(u8 line)
{
    m_state.current_line = line;
}

INLINE bool LcdScreen::IsRefreshActive(u32 elapsed)
{
    u32 cycle = m_state.current_cycle - elapsed;

    if (!m_state.in_vblank)
        return false;

    if (m_state.current_line == 0)
        return cycle >= m_state.rendering_offset;

    return m_state.current_line == 1 || cycle < m_state.rendering_offset;
}

INLINE LcdScreen::LcdScreen_State* LcdScreen::GetState()
{
    return &m_state;
}

INLINE void LcdScreen::DoDMA(u32 elapsed)
{
    u8* dst = &m_state.dma_buffer[m_state.dma_buffer_half];
    u8 dispctl = m_mikey->GetState()->DISPCTL;
    bool enabled = IS_SET_BIT(dispctl, 0);
    bool flip = IS_SET_BIT(dispctl, 1);

    if (likely(enabled))
    {
        u8 src_byte;

        if (unlikely(flip))
        {
            for (int i = 0; i < 8; i++)
            {
                src_byte = m_ram[(m_state.dma_current_src_addr - i) & 0xFFFF];
                dst[i * 2] = src_byte & 0x0F;
                dst[i * 2 + 1] = src_byte >> 4;
            }
        }
        else
        {
            for (int i = 0; i < 8; i++)
            {
                src_byte = m_ram[(m_state.dma_current_src_addr + i) & 0xFFFF];
                dst[i * 2] = src_byte >> 4;
                dst[i * 2 + 1] = src_byte & 0x0F;
            }
        }

        m_mikey->StealBusCycles(elapsed, k_dma_burst_cycles);
    }
    else
    {
        memset(dst, 0, 16);
    }

    if (unlikely(flip))
        m_state.dma_current_src_addr -= 8;
    else
        m_state.dma_current_src_addr += 8;

    m_state.dma_buffer_half ^= 16;
}

INLINE void LcdScreen::DrawPixel()
{
    u8 pen = m_state.dma_buffer[m_state.pixel_buffer_read_pos];
    m_state.pixel_buffer_read_pos = (m_state.pixel_buffer_read_pos + 1) & 0x1F;

    u16 color = m_state.current_palette[pen];
    m_screen_buffer[m_state.line_dst_offset + m_state.pixel_count] = color;
    m_state.pixel_count++;
}

#endif /* LCD_SCREEN_INLINE_H */
