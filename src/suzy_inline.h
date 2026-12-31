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

#ifndef SUZY_INLINE_H
#define SUZY_INLINE_H

#include "suzy.h"
#include "media.h"
#include "m6502.h"
#include "input.h"
#include "bus.h"
#include "trace_logger.h"

INLINE void Suzy::Clock(u32 cycles)
{
    if (m_state.fsm_phase == SUZY_PHASE_LEGACY_DELAY)
        StepLegacyDelay(cycles);

    UpdateMath(cycles);
}

INLINE void Suzy::AdvancePipelineClock(u32 cycles, bool halted)
{
    bool running = halted && IS_SET_BIT(m_state.SUZYBUSEN, 0);

    if (running || m_state.pipe_clock - m_state.pipe_run_clock < k_suzy_max_pause_ticks)
        m_state.pipe_clock += cycles;
    else
        m_state.pipe_clock ^= cycles & 1;
}

INLINE void Suzy::RunPipeline(u32 cycles, u32 idle_cycles)
{
    if (!IsPipelineRunning() || IS_NOT_SET_BIT(m_state.SUZYBUSEN, 0))
        return;

    u32 resume = m_state.pipe_clock - cycles;

    if (m_state.pipe_run_clock != resume)
    {
        resume = (resume + k_suzy_bus_resume_ticks) & ~1u;

        if ((s32)(resume - m_state.pipe_bus_time) > 0)
            m_state.pipe_bus_time = resume;
    }

    m_state.pipe_run_clock = m_state.pipe_clock;
    m_state.pipe_clock -= idle_cycles;
    StepBlitter();
    m_state.pipe_clock += idle_cycles;
}

INLINE void Suzy::ReleaseBus()
{
    if (!IsPipelineRunning() && m_state.pipe_request_count == 0)
        return;

    u32 time = IsPipelineRunning() ? m_state.pipe_bus_time : m_state.pipe_request_time[0];

    for (int i = 0; i < m_state.pipe_request_count; i++)
    {
        if ((s32)(m_state.pipe_request_time[i] - time) > 0)
            time = m_state.pipe_request_time[i];

        time += m_state.pipe_request_ticks[i];
    }

    m_state.pipe_request_count = 0;

    s32 busy = (s32)(time - m_state.pipe_clock);

    if (busy > 0)
        m_bus->InjectCycles((u32)busy);
}

INLINE u32 Suzy::ApplyLegacyBusStall(u32* cycles, u32 stolen_cycles)
{
    if (stolen_cycles > 0)
        TraceSpriteBusEvent(stolen_cycles, TRACE_SUZY_SPRITE_BUS_DISPLAY_DMA);

    m_state.lcd_dma_pending_ticks += stolen_cycles;

    if (m_state.lcd_dma_pending_ticks == 0)
        return *cycles;

    u32 grant_ticks = MIN(m_state.lcd_dma_pending_ticks, k_suzy_lcd_dma_burst_ticks);
    u32 overlap_ticks = m_state.fsm_phase == SUZY_PHASE_LEGACY_DELAY ?
        (grant_ticks * k_suzy_lcd_dma_overlappable_ticks) / k_suzy_lcd_dma_burst_ticks : 0;

    m_state.lcd_dma_pending_ticks -= grant_ticks;
    *cycles += grant_ticks;
    return *cycles - grant_ticks + overlap_ticks;
}

INLINE void Suzy::TraceMathOperationEvent(u32 op_a, u32 op_b, u32 result, u16 remainder,
    bool divide, bool sign, bool accumulate, bool div_by_zero, u32 elapsed_cycles)
{
    if (IsValidPointer(m_trace_logger) &&
        (m_trace_logger->IsEventEnabled(TRACE_SUZY_MATH, TRACE_SUZY_MATH_OPERATION) ||
         m_trace_logger->IsEventEnabled(TRACE_SUZY_MATH, TRACE_SUZY_MATH_COMPLETION)))
        LogMathOperationEvent(op_a, op_b, result, remainder, divide, sign, accumulate,
            div_by_zero, elapsed_cycles);
}

INLINE void Suzy::TraceMathCompletionEvent()
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEventEnabled(TRACE_SUZY_MATH, TRACE_SUZY_MATH_COMPLETION))
        LogMathCompletionEvent();
}

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
INLINE void Suzy::ResetTraceMathEventPairing()
{
    m_trace_math_valid = false;
}
#endif

INLINE void Suzy::TraceSpriteEvent(u8 event, u8 reason)
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEventEnabled(TRACE_SUZY_SPRITE, event))
        LogSpriteEvent(event, reason);
}

INLINE void Suzy::TraceSpriteBusEvent(u32 cycles, u8 reason)
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEventEnabled(TRACE_SUZY_SPRITE, TRACE_SUZY_SPRITE_BUS))
        LogSpriteBusEvent(cycles, reason);
}

INLINE void Suzy::TraceInputEvent(u8 value, bool joystick)
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEventEnabled(TRACE_SUZY_INPUT, TRACE_SUZY_INPUT_READ))
        LogInputEvent(value, joystick);
}

INLINE void Suzy::TraceCartridgeEvent(u8 event, u8 value, bool write, u8 bank)
{
    if (IsValidPointer(m_trace_logger) && m_trace_logger->IsEventEnabled(TRACE_CARTRIDGE, event))
        LogCartridgeEvent(event, value, write, bank);
}

template<bool debug>
INLINE u8 Suzy::Read(u16 address)
{
    if (!debug)
    {
        m_bus->InjectCycles(k_bus_cycles_suzy_read);
        if (address <= SUZY_SPRINIT && (m_state.sprsys_spritesbusy || m_state.sprsys_mathbusy))
            m_state.sprsys_unsafe = true;
    }

    u16 effective_addr = address;

    // Mirror math registers (FC40-FC6F) to sprite registers (FC00-FC2F)
    if (address >= 0xFC40 && address <= 0xFC6F)
    {
        effective_addr = address - 0x40;
    }

    // Open bus for unused ranges
    else if ((address >= 0xFC30 && address <= 0xFC3F) || (address >= 0xFC70 && address <= 0xFC7F))
    {
        return 0xFF;
    }

    switch(effective_addr)
    {
    case SUZY_TMPADRL:     // 0xFC00
        return m_state.TMPADR.low;
    case SUZY_TMPADRH:     // 0xFC01
        return m_state.TMPADR.high;
    case SUZY_TILTACUML:   // 0xFC02
        return m_state.TILTACUM.low;
    case SUZY_TILTACUMH:   // 0xFC03
        return m_state.TILTACUM.high;
    case SUZY_HOFFL:       // 0xFC04
        return m_state.HOFF.low;
    case SUZY_HOFFH:       // 0xFC05
        return m_state.HOFF.high;
    case SUZY_VOFFL:       // 0xFC06
        return m_state.VOFF.low;
    case SUZY_VOFFH:       // 0xFC07
        return m_state.VOFF.high;
    case SUZY_VIDBASL:     // 0xFC08
        return m_state.VIDBAS.low;   
    case SUZY_VIDBASH:     // 0xFC09
        return m_state.VIDBAS.high;
    case SUZY_COLLBASL:    // 0xFC0A
        return m_state.COLLBAS.low;
    case SUZY_COLLBASH:    // 0xFC0B
        return m_state.COLLBAS.high;
    case SUZY_VIDADRL:     // 0xFC0C
        return m_state.VIDADR.low;
    case SUZY_VIDADRH:     // 0xFC0D
        return m_state.VIDADR.high;
    case SUZY_COLLADRL:    // 0xFC0E
        return m_state.COLLADR.low;
    case SUZY_COLLADRH:    // 0xFC0F
        return m_state.COLLADR.high;
    case SUZY_SCBNEXTL:    // 0xFC10
        return m_state.SCBNEXT.low;
    case SUZY_SCBNEXTH:    // 0xFC11
        return m_state.SCBNEXT.high;
    case SUZY_SPRDLINEL:   // 0xFC12
        return m_state.SPRDLINE.low;
    case SUZY_SPRDLINEH:   // 0xFC13
        return m_state.SPRDLINE.high;
    case SUZY_HPOSSTRTL:   // 0xFC14
        return m_state.HPOSSTRT.low;
    case SUZY_HPOSSTRTH:   // 0xFC15
        return m_state.HPOSSTRT.high;
    case SUZY_VPOSSTRTL:   // 0xFC16
        return m_state.VPOSSTRT.low;
    case SUZY_VPOSSTRTH:   // 0xFC17
        return m_state.VPOSSTRT.high;
    case SUZY_SPRHSIZL:    // 0xFC18
        return m_state.SPRHSIZ.low;
    case SUZY_SPRHSIZH:    // 0xFC19
        return m_state.SPRHSIZ.high;
    case SUZY_SPRVSIZL:    // 0xFC1A
        return m_state.SPRVSIZ.low;
    case SUZY_SPRVSIZH:    // 0xFC1B
        return m_state.SPRVSIZ.high;
    case SUZY_STRETCHL:    // 0xFC1C
        return m_state.STRETCH.low;
    case SUZY_STRETCHH:    // 0xFC1D
        return m_state.STRETCH.high;
    case SUZY_TILTL:       // 0xFC1E
        return m_state.TILT.low;
    case SUZY_TILTH:       // 0xFC1F
        return m_state.TILT.high;
    case SUZY_SPRDOFFL:    // 0xFC20
        return m_state.SPRDOFF.low;
    case SUZY_SPRDOFFH:    // 0xFC21
        return m_state.SPRDOFF.high;
    case SUZY_SPRVPOSL:    // 0xFC22
        return m_state.SPRVPOS.low;
    case SUZY_SPRVPOSH:    // 0xFC23
        return m_state.SPRVPOS.high;
    case SUZY_COLLOFFL:    // 0xFC24
        return m_state.COLLOFF.low;
    case SUZY_COLLOFFH:    // 0xFC25
        return m_state.COLLOFF.high;
    case SUZY_VSIZACUML:   // 0xFC26
        return m_state.VSIZACUM.low;
    case SUZY_VSIZACUMH:   // 0xFC27
        return m_state.VSIZACUM.high;
    case SUZY_HSIZOFFL:    // 0xFC28
        return m_state.HSIZOFF.low;
    case SUZY_HSIZOFFH:    // 0xFC29
        return m_state.HSIZOFF.high;
    case SUZY_VSIZOFFL:    // 0xFC2A
        return m_state.VSIZOFF.low;
    case SUZY_VSIZOFFH:    // 0xFC2B
        return m_state.VSIZOFF.high;
    case SUZY_SCBADRL:     // 0xFC2C
        return m_state.SCBADR.low;
    case SUZY_SCBADRH:     // 0xFC2D
        return m_state.SCBADR.high;
    case SUZY_PROCADRL:    // 0xFC2E
        return m_state.PROCADR.low;
    case SUZY_PROCADRH:    // 0xFC2F
        return m_state.PROCADR.high;
    case SUZY_SPRCTL0:     // 0xFC80
        DebugSuzy("Reading write-only SPRCTL0: FF");
        return 0xFF;
    case SUZY_SPRCTL1:     // 0xFC81
        DebugSuzy("Reading write-only SPRCTL1: FF");
        return 0xFF;
    case SUZY_SPRCOLL:     // 0xFC82
        DebugSuzy("Reading write-only SPRCOLL: FF");
        return 0xFF;
    case SUZY_SPRINIT:     // 0xFC83
        DebugSuzy("Reading write-only SPRINIT: FF");
        return 0xFF;
    case SUZY_SUZYHREV:    // 0xFC88
        return 0x01;
    case SUZY_SUZYSREV:    // 0xFC89
        return 0xFF;
    case SUZY_SUZYBUSEN:   // 0xFC90
        DebugSuzy("Reading write-only SUZYBUSEN: FF");
        return 0xFF;
    case SUZY_SPRGO:       // 0xFC91
        DebugSuzy("Reading write-only SPRGO: FF");
        return 0xFF;
    case SUZY_SPRSYS:      // 0xFC92
    {
        u8 ret = 0x00;
        ret |= (m_state.sprsys_spritesbusy ? 0x01 : 0x00);
        ret |= (m_state.sprsys_stopsprites ? 0x02 : 0x00);
        ret |= (m_state.sprsys_unsafe ? 0x04 : 0x00);
        ret |= (m_state.sprsys_lefthand ? 0x08 : 0x00);
        ret |= (m_state.sprsys_vstrech ? 0x10 : 0x00);
        ret |= (m_state.sprsys_lastcarrybit ? 0x20 : 0x00);
        ret |= (m_state.sprsys_mathbit ? 0x40 : 0x00);
        ret |= (m_state.sprsys_mathbusy ? 0x80 : 0x00);
        return ret;
    }
    case SUZY_JOYSTICK:    // 0xFCB0
    {
        u8 joy = m_input->ReadJoystick();
        DebugSuzy("Reading JOYSTICK: %02X", joy);
        if (!debug)
            TraceInputEvent(joy, true);
        return joy;
    }
    case SUZY_SWITCHES:    // 0xFCB1
    {
        u8 sw = m_input->ReadSwitches();
        DebugSuzy("Reading SWITCHES: %02X", sw);
        if (!debug)
            TraceInputEvent(sw, false);
        return sw;
    }
    case SUZY_RCART0:      // 0xFCB2
    {
        //DebugSuzy("Reading RCART0");
        if (!debug)
        {
            m_bus->InjectCycles(k_bus_cycles_cart_read);
            bool audin = m_media->GetAudin() && m_media->GetAudinValue();
            u8 bank = audin ? Media::CART_BANK_0_A : Media::CART_BANK_0;
            u8 value = audin ? m_media->ReadBank0A() : m_media->ReadBank0();
            TraceCartridgeEvent(TRACE_CARTRIDGE_ACCESS, value, false, bank);
            return value;
        }
        else
        {
            if (m_media->GetAudin() && m_media->GetAudinValue())
                return m_media->PeekBank0A();
            else
                return m_media->PeekBank0();
        }
    }
    case SUZY_RCART1:      // 0xFCB3
    {
        DebugSuzy("Reading RCART1");
        if (!debug)
        {
            m_bus->InjectCycles(k_bus_cycles_cart_read);
            bool audin = m_media->GetAudin() && m_media->GetAudinValue();
            u8 bank = audin ? Media::CART_BANK_1_A : Media::CART_BANK_1;
            u8 value = audin ? m_media->ReadBank1A() : m_media->ReadBank1();
            TraceCartridgeEvent(TRACE_CARTRIDGE_ACCESS, value, false, bank);
            return value;
        }
        else
        {
            if (m_media->GetAudin() && m_media->GetAudinValue())
                return m_media->PeekBank1A();
            else
                return m_media->PeekBank1();
        }
    }
    case SUZY_LEDS:        // 0xFCC0
        DebugSuzy("Reading LEDS (unused)");
        return 0xFF;
    case SUZY_PPORTSTAT:   // 0xFCC2
        DebugSuzy("Reading PPORTSTAT (unused)");
        return 0xFF;
    case SUZY_PPORTDATA:   // 0xFCC3
        DebugSuzy("Reading PPORTDATA (unused)");
        return 0xFF;
    case SUZY_HOWIE:       // 0xFCC4
        DebugSuzy("Reading HOWIE (unused)");
        return 0xFF;
    default:
        DebugSuzy("Register READ called with unknown address: %04X", address);
        return 0xFF;
    }

    return 0xFF;
}

template<bool debug>
INLINE void Suzy::Write(u16 address, u8 value)
{
    if (!debug)
    {
        m_bus->InjectCycles(k_bus_cycles_suzy_write);
        if (address <= SUZY_SPRINIT && (m_state.sprsys_spritesbusy || m_state.sprsys_mathbusy))
            m_state.sprsys_unsafe = true;
    }

    if ((address >= 0xFC30 && address <= 0xFC3F) || (address >= 0xFC70 && address <= 0xFC7F))
    {
        return;
    }

    // Math registers (FC40-FC6F)
    if (address >= 0xFC40 && address <= 0xFC6F)
    {
        switch(address)
        {
        case SUZY_MATHD:       // 0xFC52
            REG_MATHD = value;
            REG_MATHC = 0;
            return;
        case SUZY_MATHC:       // 0xFC53
            REG_MATHC = value;
            if (m_state.sprsys_sign)
            {
                u16 cd = m_state.SPRDLINE.value;
                m_state.math_sign_C = MathIsNegative(cd);
                if (m_state.math_sign_C && cd != 0)
                    cd = (u16)(-((s16)cd));
                m_state.SPRDLINE.value = cd;
            }
            return;
        case SUZY_MATHB:       // 0xFC54
            REG_MATHB = value;
            REG_MATHA = 0;
            return;
        case SUZY_MATHA:       // 0xFC55
            REG_MATHA = value;
            if (m_state.sprsys_sign)
            {
                u16 ab = m_state.HPOSSTRT.value;
                m_state.math_sign_A = MathIsNegative(ab);
                if (m_state.math_sign_A && ab != 0)
                    ab = (u16)(-((s16)ab));
                m_state.HPOSSTRT.value = ab;
            }
            MathRunMultiply();
            return;
        case SUZY_MATHP:       // 0xFC56
            REG_MATHP = value;
            REG_MATHN = 0;
            return;
        case SUZY_MATHN:       // 0xFC57
            REG_MATHN = value;
            return;
        case SUZY_MATHH:       // 0xFC60
            REG_MATHH = value;
            REG_MATHG = 0;
            return;
        case SUZY_MATHG:       // 0xFC61
            REG_MATHG = value;
            return;
        case SUZY_MATHF:       // 0xFC62
            REG_MATHF = value;
            REG_MATHE = 0;
            return;
        case SUZY_MATHE:       // 0xFC63
            REG_MATHE = value;
            MathRunDivide();
            return;
        case SUZY_MATHM:       // 0xFC6C
            REG_MATHM = value;
            REG_MATHL = 0;
            m_state.sprsys_mathbit = false;
            return;
        case SUZY_MATHL:       // 0xFC6D
            REG_MATHL = value;
            return;
        case SUZY_MATHK:       // 0xFC6E
            REG_MATHK = value;
            REG_MATHJ = 0;
            return;
        case SUZY_MATHJ:       // 0xFC6F
            REG_MATHJ = value;
            return;
        default:
            // Other addresses that aren't math registers
            address -= 0x40;
            break;
        }
    }

    switch(address)
    {
    case SUZY_TMPADRL:     // 0xFC00
        m_state.TMPADR.value = value;
        break;
    case SUZY_TMPADRH:     // 0xFC01
        m_state.TMPADR.high = value;
        break;
    case SUZY_TILTACUML:   // 0xFC02
        m_state.TILTACUM.value = value;
        break;
    case SUZY_TILTACUMH:   // 0xFC03
        m_state.TILTACUM.high = value;
        break;
    case SUZY_HOFFL:       // 0xFC04
        m_state.HOFF.value = value;
        break;
    case SUZY_HOFFH:       // 0xFC05
        m_state.HOFF.high = value;
        break;
    case SUZY_VOFFL:       // 0xFC06
        m_state.VOFF.value = value;
        break;
    case SUZY_VOFFH:       // 0xFC07
        m_state.VOFF.high = value;
        break;
    case SUZY_VIDBASL:     // 0xFC08
        DebugSuzy("Setting VIDBAS low to %02X (was %04X)", value, m_state.VIDBAS.value);
        m_state.VIDBAS.value = value;
        DebugSuzy("VIDBAS = %04X", m_state.VIDBAS.value);
        break;
    case SUZY_VIDBASH:     // 0xFC09
        DebugSuzy("Setting VIDBAS high to %02X (was %04X)", value, m_state.VIDBAS.value);
        m_state.VIDBAS.high = value;
        DebugSuzy("VIDBAS = %04X", m_state.VIDBAS.value);
        break;
    case SUZY_COLLBASL:    // 0xFC0A
        m_state.COLLBAS.value = value;
        break;
    case SUZY_COLLBASH:    // 0xFC0B
        m_state.COLLBAS.high = value;
        break;
    case SUZY_VIDADRL:     // 0xFC0C
        DebugSuzy("Setting VIDADR low to %02X (was %04X)", value, m_state.VIDADR.value);
        m_state.VIDADR.value = value;
        DebugSuzy("VIDADR = %04X", m_state.VIDADR.value);
        break;
    case SUZY_VIDADRH:     // 0xFC0D
        DebugSuzy("Setting VIDADR high to %02X (was %04X)", value, m_state.VIDADR.value);
        m_state.VIDADR.high = value;
        DebugSuzy("VIDADR = %04X", m_state.VIDADR.value);
        break;
    case SUZY_COLLADRL:    // 0xFC0E
        m_state.COLLADR.value = value;
        break;
    case SUZY_COLLADRH:    // 0xFC0F
        m_state.COLLADR.high = value;
        break;
    case SUZY_SCBNEXTL:    // 0xFC10
        m_state.SCBNEXT.value = value;
        break;
    case SUZY_SCBNEXTH:    // 0xFC11
        m_state.SCBNEXT.high = value;
        break;
    case SUZY_SPRDLINEL:   // 0xFC12
        m_state.SPRDLINE.value = value;
        break;
    case SUZY_SPRDLINEH:   // 0xFC13
        m_state.SPRDLINE.high = value;
        break;
    case SUZY_HPOSSTRTL:   // 0xFC14
        m_state.HPOSSTRT.value = value;
        break;
    case SUZY_HPOSSTRTH:   // 0xFC15
        m_state.HPOSSTRT.high = value;
        break;
    case SUZY_VPOSSTRTL:   // 0xFC16
        m_state.VPOSSTRT.value = value;
        break;
    case SUZY_VPOSSTRTH:   // 0xFC17
        m_state.VPOSSTRT.high = value;
        break;
    case SUZY_SPRHSIZL:    // 0xFC18
        DebugSuzy("Setting SPRHSIZ low to %02X (was %04X)", value, m_state.SPRHSIZ.value);
        m_state.SPRHSIZ.value = value;
        break;
    case SUZY_SPRHSIZH:    // 0xFC19
        DebugSuzy("Setting SPRHSIZ high to %02X (was %04X)", value, m_state.SPRHSIZ.value);
        m_state.SPRHSIZ.high = value;
        break;
    case SUZY_SPRVSIZL:    // 0xFC1A
        DebugSuzy("Setting SPRVSIZ low to %02X (was %04X)", value, m_state.SPRVSIZ.value);
        m_state.SPRVSIZ.value = value;
        break;
    case SUZY_SPRVSIZH:    // 0xFC1B
        DebugSuzy("Setting SPRVSIZ high to %02X (was %04X)", value, m_state.SPRVSIZ.value);
        m_state.SPRVSIZ.high = value;
        break;
    case SUZY_STRETCHL:    // 0xFC1C
        m_state.STRETCH.value = value;
        break;
    case SUZY_STRETCHH:    // 0xFC1D
        m_state.STRETCH.high = value;
        break;
    case SUZY_TILTL:       // 0xFC1E
        m_state.TILT.value = value;
        break;
    case SUZY_TILTH:       // 0xFC1F
        m_state.TILT.high = value;
        break;
    case SUZY_SPRDOFFL:    // 0xFC20
        m_state.SPRDOFF.value = value;
        break;
    case SUZY_SPRDOFFH:    // 0xFC21
        m_state.SPRDOFF.high = value;
        break;
    case SUZY_SPRVPOSL:    // 0xFC22
        m_state.SPRVPOS.value = value;
        break;
    case SUZY_SPRVPOSH:    // 0xFC23
        m_state.SPRVPOS.high = value;
        break;
    case SUZY_COLLOFFL:    // 0xFC24
        m_state.COLLOFF.value = value;
        break;
    case SUZY_COLLOFFH:    // 0xFC25
        m_state.COLLOFF.high = value;
        break;
    case SUZY_VSIZACUML:   // 0xFC26
        m_state.VSIZACUM.value = value;
        break;
    case SUZY_VSIZACUMH:   // 0xFC27
        m_state.VSIZACUM.high = value;
        break;
    case SUZY_HSIZOFFL:    // 0xFC28
        m_state.HSIZOFF.value = value;
        break;
    case SUZY_HSIZOFFH:    // 0xFC29
        m_state.HSIZOFF.high = value;
        break;
    case SUZY_VSIZOFFL:    // 0xFC2A
        m_state.VSIZOFF.value = value;
        break;
    case SUZY_VSIZOFFH:    // 0xFC2B
        m_state.VSIZOFF.high = value;
        break;
    case SUZY_SCBADRL:     // 0xFC2C
        m_state.SCBADR.value = value;
        break;
    case SUZY_SCBADRH:     // 0xFC2D
        m_state.SCBADR.high = value;
        break;
    case SUZY_PROCADRL:    // 0xFC2E
        m_state.PROCADR.value = value;
        break;
    case SUZY_PROCADRH:    // 0xFC2F
        m_state.PROCADR.high = value;
        break;
    case SUZY_SPRCTL0:     // 0xFC80
        DebugSuzy("Setting SPRCTL0 to %02X (was %02X)", value, m_state.SPRCTL0);
        m_state.SPRCTL0 = value;
        break;
    case SUZY_SPRCTL1:     // 0xFC81
        DebugSuzy("Setting SPRCTL1 to %02X (was %02X)", value, m_state.SPRCTL1);
        m_state.SPRCTL1 = value;
        break;
    case SUZY_SPRCOLL:     // 0xFC82
        DebugSuzy("Setting SPRCOLL to %02X (was %02X)", value, m_state.SPRCOLL);
        m_state.SPRCOLL = value;
        break;
    case SUZY_SPRINIT:     // 0xFC83
        DebugSuzy("Setting SPRINIT to %02X (was %02X)", value, m_state.SPRINIT);
        m_state.SPRINIT = value;
        break;
    case SUZY_SUZYHREV:    // 0xFC88
        DebugSuzy("Writing to read-only SUZYHREV: %02X", value);
        break;
    case SUZY_SUZYSREV:    // 0xFC89
        DebugSuzy("Writing to read-only SUZYSREV: %02X", value);
        break;
    case SUZY_SUZYBUSEN:   // 0xFC90
        DebugSuzy("Setting SUZYBUSEN to %02X (was %02X)", value, m_state.SUZYBUSEN);
        m_state.SUZYBUSEN = value;
        break;
    case SUZY_SPRGO:       // 0xFC91
        DebugSuzy("Setting SPRGO to %02X (was %02X)", value, m_state.SPRGO);
        m_state.SPRGO = value;
        m_state.sprsys_stopsprites = false;
        if (IS_SET_BIT(value, 0))
            SpritesGo();
        else if (m_state.sprsys_spritesbusy)
            FinishBlitter();
        break;
    case SUZY_SPRSYS:      // 0xFC92
        DebugSuzy("Setting SPRSYS to %02X", value);
        m_state.sprsys_stopsprites = IS_SET_BIT(value, 1);
        m_state.sprsys_unsafe = IS_SET_BIT(value, 2) ? false : m_state.sprsys_unsafe;
        m_state.sprsys_lefthand = IS_SET_BIT(value, 3);
        m_state.sprsys_vstrech = IS_SET_BIT(value, 4);
        m_state.sprsys_dontcollide = IS_SET_BIT(value, 5);
        m_state.sprsys_accumulate = IS_SET_BIT(value, 6);
        m_state.sprsys_sign = IS_SET_BIT(value, 7);
        break;
    case SUZY_JOYSTICK:    // 0xFCB0
        DebugSuzy("Writing to read-only JOYSTICK: %02X", value);
        break;
    case SUZY_SWITCHES:    // 0xFCB1
        DebugSuzy("Writing to read-only SWITCHES: %02X", value);
        break;
    case SUZY_RCART0:      // 0xFCB2
    {
        DebugSuzy("Writing to RCART0: %02X", value);
        bool audin = m_media->GetAudin() && m_media->GetAudinValue();
        u8 bank = audin ? Media::CART_BANK_0_A : Media::CART_BANK_0;
        if (audin)
            m_media->WriteBank0A(value);
        else
            m_media->WriteBank0(value);
        if (!debug)
        {
            TraceCartridgeEvent(TRACE_CARTRIDGE_ACCESS, value, true, bank);
            TraceCartridgeEvent(TRACE_CARTRIDGE_STORAGE, value, true, bank);
        }
        break;
    }
    case SUZY_RCART1:      // 0xFCB3
    {
        DebugSuzy("Writing to RCART1: %02X", value);
        bool audin = m_media->GetAudin() && m_media->GetAudinValue();
        u8 bank = audin ? Media::CART_BANK_1_A : Media::CART_BANK_1;
        if (audin)
            m_media->WriteBank1A(value);
        else
            m_media->WriteBank1(value);
        if (!debug)
        {
            TraceCartridgeEvent(TRACE_CARTRIDGE_ACCESS, value, true, bank);
            TraceCartridgeEvent(TRACE_CARTRIDGE_STORAGE, value, true, bank);
        }
        break;
    }
    case SUZY_LEDS:        // 0xFCC0
        DebugSuzy("Writing to LEDS (unused): %02X", value);
        break;
    case SUZY_PPORTSTAT:   // 0xFCC2
        DebugSuzy("Writing to PPORTSTAT (unused): %02X", value);
        break;
    case SUZY_PPORTDATA:   // 0xFCC3
        DebugSuzy("Writing to PPORTDATA (unused): %02X", value);
        break;
    case SUZY_HOWIE:       // 0xFCC4
        DebugSuzy("Writing to HOWIE (unused): %02X", value);
        break;
    default:
        DebugSuzy("Register WRITE called with unknown address: %04X, value: %02X", address, value);
        break;
    }
}

INLINE Suzy::Suzy_State* Suzy::GetState()
{
    return &m_state;
}

INLINE bool Suzy::IsBlitterBusy()
{
    return m_state.sprsys_spritesbusy;
};

INLINE bool Suzy::IsBusEnabled()
{
    return IS_SET_BIT(m_state.SUZYBUSEN, 0);
}

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
INLINE std::vector<Suzy::GLYNX_SCB_Info>* Suzy::GetFrameSCBList()
{
    return &m_frame_scb_list_display;
}

INLINE void Suzy::SwapFrameSCBList()
{
    if (m_scb_accumulation_enabled)
    {
        m_frame_scb_list_display.swap(m_frame_scb_list);
        m_frame_scb_list.clear();
    }
}

INLINE void Suzy::SetSCBAccumulationEnabled(bool enabled)
{
    m_scb_accumulation_enabled = enabled;
    if (!enabled)
    {
        m_frame_scb_list.clear();
        m_frame_scb_list_display.clear();
    }
}
#endif

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
INLINE void Suzy::BeginSpriteBoundingBoxFrame()
{
    m_sprite_bounding_box_list.clear();

    if (m_sprite_bounding_box_mode == GLYNX_SPRITE_BOUNDING_BOX_DISABLED)
        m_sprite_bounding_box_list_display.clear();
}

INLINE void Suzy::EndSpriteBoundingBoxFrame()
{
    if (m_sprite_bounding_box_mode == GLYNX_SPRITE_BOUNDING_BOX_DISABLED)
    {
        m_sprite_bounding_box_list.clear();
        m_sprite_bounding_box_list_display.clear();
        return;
    }

    size_t write_index = 0;

    for (size_t i = 0; i < m_sprite_bounding_box_list_display.size(); i++)
    {
        GLYNX_Sprite_Bounding_Box box = m_sprite_bounding_box_list_display[i];

        if (box.frames_left == 0)
            continue;

        box.frames_left--;
        m_sprite_bounding_box_list_display[write_index++] = box;
    }

    m_sprite_bounding_box_list_display.resize(write_index);

    for (size_t i = 0; i < m_sprite_bounding_box_list.size(); i++)
    {
        GLYNX_Sprite_Bounding_Box box = m_sprite_bounding_box_list[i];
        box.frames_left = (u8)m_sprite_bounding_box_decay;
        m_sprite_bounding_box_list_display.push_back(box);
    }

    m_sprite_bounding_box_list.clear();
}

INLINE std::vector<Suzy::GLYNX_Sprite_Bounding_Box>* Suzy::GetSpriteBoundingBoxList()
{
    return &m_sprite_bounding_box_list_display;
}
#endif

INLINE void Suzy::AddSpriteCycles(u32 cycles)
{
    m_state.sprite_cycles += cycles;
    m_sprite_total_cycles += cycles;
}

INLINE void Suzy::ResetPipeline()
{
    m_state.pipe_time = (m_state.pipe_clock + 1) & ~1u;
    m_state.pipe_bus_time = m_state.pipe_time;
    m_state.pipe_run_clock = m_state.pipe_clock - 1;
    m_state.pipe_request_count = 0;
    m_state.spr_quadrant = 0;
    m_state.quad_row = 0;
    m_state.quad_pixel_height = 0;
    m_state.row_emit_count = 0;
}

INLINE void Suzy::SpritesGo()
{
    DebugSuzy("SpritesGo called: SPRCTL0=%02X, SPRCTL1=%02X, SPRCOLL=%02X, SPRINIT=%02X",
              m_state.SPRCTL0, m_state.SPRCTL1, m_state.SPRCOLL, m_state.SPRINIT);

    m_state.sprite_cycles = 0;
    m_sprite_total_cycles = 0;
    m_state.sprsys_spritesbusy = true;
    m_state.fsm_phase = SUZY_PHASE_IDLE;

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    TraceSpriteEvent(TRACE_SUZY_SPRITE_ENGINE_START);
#endif

    if (m_fast_sprite_rendering)
    {
        while ((m_state.SCBNEXT.value & 0xFF00) != 0)
        {
            DrawSprite();
        }

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
        TraceSpriteEvent(TRACE_SUZY_SPRITE_SKIP, TRACE_SUZY_SPRITE_SKIP_INVALID_TERMINAL);
#endif

        DebugSuzy("SpritesGo finished: total cycles = %d", m_sprite_total_cycles);

        if (m_state.sprite_cycles == 0)
        {
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
            TraceSpriteEvent(TRACE_SUZY_SPRITE_ENGINE_END);
            m_trace_sprite_active = false;
#endif
            m_state.sprsys_spritesbusy = false;
            m_state.SPRGO = UNSET_BIT(m_state.SPRGO, 0);
            SignalBlitterDone();
        }
        else
            m_state.fsm_phase = SUZY_PHASE_LEGACY_DELAY;

        return;
    }

    m_state.fsm_phase = SUZY_PHASE_SCB_FETCH;
    ResetPipeline();
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    m_trace_engine_time = m_state.pipe_time;
#endif

    if ((m_state.SCBNEXT.value & 0xFF00) == 0)
    {
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
        TraceSpriteEvent(TRACE_SUZY_SPRITE_SKIP, TRACE_SUZY_SPRITE_SKIP_INVALID_TERMINAL);
#endif
        FinishBlitter();
    }
}

INLINE void Suzy::FinishBlitter()
{
    DebugSuzy("SpritesGo finished: total cycles = %d", m_sprite_total_cycles);

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    TraceSpriteEvent(TRACE_SUZY_SPRITE_ENGINE_END);
    m_trace_sprite_active = false;
#endif

    m_state.sprite_cycles = 0;
    m_state.sprsys_spritesbusy = false;
    m_state.SPRGO = UNSET_BIT(m_state.SPRGO, 0);
    m_state.fsm_phase = SUZY_PHASE_IDLE;
    SignalBlitterDone();
}

INLINE bool Suzy::IsPipelineRunning()
{
    return m_state.fsm_phase >= SUZY_PHASE_SCB_FETCH;
}

INLINE u32 Suzy::GetHaltedCycles(u32 cycles)
{
    if (m_state.fsm_phase != SUZY_PHASE_FINISH)
        return cycles;

    s32 remaining = (s32)(m_state.pipe_time - m_state.pipe_clock);
    return (u32)CLAMP(remaining, 1, (s32)cycles);
}

INLINE void Suzy::RequestBus(u32 elapsed, u32 ticks)
{
    if (m_state.pipe_request_count >= 4)
        return;

    TraceSpriteBusEvent(ticks, TRACE_SUZY_SPRITE_BUS_DISPLAY_DMA);

    m_state.pipe_request_time[m_state.pipe_request_count] = m_state.pipe_clock - elapsed;
    m_state.pipe_request_ticks[m_state.pipe_request_count] = (u8)ticks;
    m_state.pipe_request_count++;
}

INLINE bool Suzy::AcquireBus(u32 time, u32* start)
{
    if ((s32)(time - m_state.pipe_clock) > 0)
        return false;

    if ((s32)(m_state.pipe_bus_time - time) > 0)
        time = m_state.pipe_bus_time;

    while (m_state.pipe_request_count > 0)
    {
        u32 request = m_state.pipe_request_time[0];
        u32 grant = request + k_suzy_bus_sample_ticks;

        if ((s32)(m_state.pipe_bus_time - grant) > 0)
            grant = m_state.pipe_bus_time;

        grant += (grant ^ time) & 1;

        s32 lead = (s32)(time - grant);

        if (lead < 0 || (lead == 0 && (s32)(time - request) < (s32)k_suzy_bus_contention_ticks))
            break;

        m_state.pipe_bus_time = grant + m_state.pipe_request_ticks[0] + k_suzy_bus_handback_ticks;
        m_state.pipe_bus_source = false;
        m_state.pipe_request_count--;

        for (int i = 0; i < m_state.pipe_request_count; i++)
        {
            m_state.pipe_request_time[i] = m_state.pipe_request_time[i + 1];
            m_state.pipe_request_ticks[i] = m_state.pipe_request_ticks[i + 1];
        }

        if ((s32)(m_state.pipe_bus_time - time) > 0)
            time = m_state.pipe_bus_time;
    }

    if ((s32)(time - m_state.pipe_clock) > 0)
        return false;

    *start = time;
    return true;
}

INLINE bool Suzy::FetchPipelineBytes(u32 time, u16 address, u32 bytes, u32* start)
{
    if (!AcquireBus(time, start))
        return false;

    m_state.pipe_bus_time = *start + 2 + (bytes << 1);

    if ((address & 0xFF) + bytes > 0x100)
        m_state.pipe_bus_time += 2;

    return true;
}

INLINE void Suzy::ScheduleSourceBurst()
{
    if (m_state.pipe_source_pending || m_state.pipe_source_issued >= m_state.pipe_source_bytes)
        return;

    u32 burst = m_state.pipe_source_issued >> 2;

    if (burst < 2)
        m_state.pipe_source_time = m_state.pipe_bus_time;
    else if (m_state.pipe_refill_count > burst - 2)
        m_state.pipe_source_time = m_state.pipe_refill_time[burst & 3];
    else
        return;

    m_state.pipe_source_pending = true;
}

INLINE void Suzy::ConsumeSource(u32 time, u32 bits)
{
    bool literal = IS_SET_BIT(m_state.SPRCTL1, 7);
    bool nibbles = literal && (m_state.SPRCTL0 & 0xC0) == 0xC0;
    u32 first = nibbles ? k_suzy_nibble_refill_bits : literal ? k_suzy_literal_refill_bits : k_suzy_packed_refill_bits;

    while (bits >= first + ((u32)m_state.pipe_refill_count << 5))
    {
        m_state.pipe_refill_time[(m_state.pipe_refill_count + 2) & 3] = time;
        m_state.pipe_refill_count++;
        ScheduleSourceBurst();
    }
}

INLINE bool Suzy::RunPipelineBurst(u32 limit)
{
    bool source = m_state.pipe_source_pending;
    bool video = m_state.pipe_burst_count > 0;

    if (!source && !video)
        return false;

    u32 time = source ? m_state.pipe_source_time : m_state.pipe_burst_time[0];

    if (source && video && (s32)(m_state.pipe_burst_time[0] - time) < 0)
        time = m_state.pipe_burst_time[0];

    if ((s32)(time - limit) >= 0)
        return false;

    u32 start;

    if (!AcquireBus(time, &start) || (s32)(start - limit) >= 0)
        return false;

    if (source && (s32)(m_state.pipe_source_time - start) <= 0)
    {
        u32 bytes = MIN(4u, (u32)(m_state.pipe_source_bytes - m_state.pipe_source_issued));
        u32 address = (m_state.TMPADR.low + m_state.pipe_source_issued) & 0xFF;
        u32 arrival = start + 4;

        for (u32 i = 0; i < bytes; i++)
        {
            if (i > 0 && ((address + i) & 0xFF) == 0)
                arrival += 2;

            m_state.pipe_source_arrival[(m_state.pipe_source_issued + i) & 15] = arrival;
            arrival += 2;
        }

        m_state.pipe_bus_time = arrival - 2;
        m_state.pipe_bus_source = true;
        m_state.pipe_source_issued += (u16)bytes;
        m_state.pipe_source_pending = false;
        ScheduleSourceBurst();
        return true;
    }

    bool collision = m_state.pipe_burst_video[0] == 0;
    u8 accesses = collision ? m_state.pipe_burst_collision[0] : m_state.pipe_burst_video[0];
    u32 bytes = m_state.pipe_burst_bytes[0];
    u32 total = 0;

    for (u32 i = 0; i < bytes; i++)
        total += (accesses >> (i << 1)) & 3;

    m_state.pipe_bus_time = start + 2 + (total << 1) + ((m_state.pipe_burst_split[0] & (collision ? 2 : 1)) ? 2 : 0);
    m_state.pipe_bus_source = false;

    if (!collision)
    {
        u32 release = start + 6;

        for (u32 i = 0; i < bytes; i++)
        {
            u32 end = MIN(i + 2, bytes);
            u32 count = 0;

            for (u32 j = 0; j < end; j++)
                count += (accesses >> (j << 1)) & 3;

            if (end < bytes && ((accesses >> (end << 1)) & 3) == 2)
                count++;

            m_state.pipe_fifo_release[(m_state.pipe_fifo_released + i) & 15] = release + (count << 1);
        }

        m_state.pipe_fifo_released += (u16)bytes;
        m_state.pipe_burst_video[0] = 0;

        if (m_state.pipe_burst_collision[0] != 0)
        {
            m_state.pipe_burst_time[0] = m_state.pipe_bus_time;
            return true;
        }
    }

    m_state.pipe_burst_count--;

    for (int i = 0; i < m_state.pipe_burst_count; i++)
    {
        m_state.pipe_burst_time[i] = m_state.pipe_burst_time[i + 1];
        m_state.pipe_burst_video[i] = m_state.pipe_burst_video[i + 1];
        m_state.pipe_burst_collision[i] = m_state.pipe_burst_collision[i + 1];
        m_state.pipe_burst_bytes[i] = m_state.pipe_burst_bytes[i + 1];
        m_state.pipe_burst_split[i] = m_state.pipe_burst_split[i + 1];
    }

    return true;
}

INLINE bool Suzy::WaitSource(u32 bits)
{
    u32 bytes = MIN((m_state.pipe_source_bits + bits + 7) >> 3, (u32)m_state.pipe_source_bytes);

    while (m_state.pipe_source_issued < bytes)
    {
        if (!RunPipelineBurst(m_state.pipe_clock + 1))
            return false;
    }

    u32 arrival = m_state.pipe_source_arrival[(bytes - 1) & 15];

    if ((s32)(arrival - m_state.pipe_time) > 0)
        m_state.pipe_time = arrival;

    return true;
}

INLINE void Suzy::QueuePipelineGroup(u32 time)
{
    if (m_state.pipe_group_bytes == 0)
        return;

    s32 offset = (s16)m_state.SPRVPOS.value * (GLYNX_SCREEN_WIDTH / 2) + ((m_state.row_x - m_state.row_dx) >> 1);
    s32 span = m_state.row_dx * (m_state.pipe_group_bytes - 1);
    u32 video = m_state.VIDBAS.value + offset;
    u32 collision = m_state.COLLBAS.value + offset;
    u8 split = ((video ^ (video - span)) & 0x100) ? 1 : 0;
    split |= ((collision ^ (collision - span)) & 0x100) ? 2 : 0;

    int slot = m_state.pipe_burst_count++;
    m_state.pipe_burst_time[slot] = time;
    m_state.pipe_burst_video[slot] = m_state.pipe_group_video;
    m_state.pipe_burst_collision[slot] = m_state.pipe_group_collision;
    m_state.pipe_burst_bytes[slot] = m_state.pipe_group_bytes;
    m_state.pipe_burst_split[slot] = split;
    m_state.pipe_group_bytes = 0;
    m_state.pipe_group_video = 0;
    m_state.pipe_group_collision = 0;
}

INLINE void Suzy::PrefetchSource()
{
    if (m_state.row_emit_count > 0 || m_state.fsm_phase != SUZY_PHASE_ROW_PAINT)
        return;

    u32 bits = (((m_state.SPRCTL0 >> 6) & 0x03) + 1) << 1;

    if (IS_NOT_SET_BIT(m_state.SPRCTL1, 7))
    {
        if (m_state.pack_state == SUZY_PACK_HEADER)
            bits = 5;
        else if (m_state.pack_state != SUZY_PACK_LITERAL || m_state.pack_count < 2)
            return;
    }

    bits += m_state.pipe_source_bits;

    if (((bits + 7) >> 3) <= m_state.pipe_source_issued)
        ConsumeSource(m_state.pipe_time + 2, bits);
}

INLINE bool Suzy::PushPipelineByte()
{
    if (m_state.pipe_fifo_pushed >= k_suzy_pixel_fifo_bytes)
    {
        u16 oldest = (u16)(m_state.pipe_fifo_pushed - k_suzy_pixel_fifo_bytes);

        if (m_state.pipe_fifo_released <= oldest ||
            (s32)(m_state.pipe_fifo_release[oldest & 15] - m_state.pipe_time) > 0)
            PrefetchSource();

        while (m_state.pipe_fifo_released <= oldest)
        {
            if (!RunPipelineBurst(m_state.pipe_clock + 1))
                return false;
        }

        u32 release = m_state.pipe_fifo_release[oldest & 15];

        if ((s32)(release - m_state.pipe_time) > 0)
            m_state.pipe_time = release;
    }

    bool special = (m_state.SPRCTL0 & 0x07) == 6;
    u32 video = m_state.pipe_byte_opaque == 0 || (m_state.pipe_byte_opaque == 2 && !special) ? 1 : 2;
    u32 collision = 0;

    if (m_state.pipe_byte_collision != 0)
    {
        if ((m_state.SPRCTL0 & 0x07) == 0)
            collision = m_state.pipe_byte_collision == 2 ? 1 : 2;
        else
            collision = 2;
    }
    else if (m_state.pipe_byte_collision_read)
        collision = 1;

    u32 shift = (u32)m_state.pipe_group_bytes << 1;
    m_state.pipe_group_video |= (u8)(video << shift);
    m_state.pipe_group_collision |= (u8)(collision << shift);
    m_state.pipe_group_bytes++;
    m_state.pipe_fifo_pushed++;
    m_state.pipe_byte_ready = false;
    m_state.pipe_byte_pixels = 0;
    m_state.pipe_byte_opaque = 0;
    m_state.pipe_byte_collision = 0;
    m_state.pipe_byte_collision_read = false;
    return true;
}

INLINE void Suzy::AddPipelinePixel(s32 x, bool transparent, u32 collision)
{
    m_state.pipe_byte_pixels++;
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    m_trace_output_pixels++;
#endif

    if (!transparent)
        m_state.pipe_byte_opaque++;

    if (collision == 2)
        m_state.pipe_byte_collision++;
    else if (collision == 1)
        m_state.pipe_byte_collision_read = true;

    m_state.pipe_byte_ready = m_state.row_dx < 0 ? (x & 1) == 0 : (x & 1) != 0;
}

INLINE bool Suzy::StepSpritePixel()
{
    s32 dx = m_state.row_dx;
    m_state.row_emit_count--;
    m_state.pipe_time += 2;

    int type = m_state.SPRCTL0 & 0x07;
    bool collide = !m_state.sprsys_dontcollide && IS_NOT_SET_BIT(m_state.SPRCOLL, 5);

    if ((u32)m_state.row_x < (u32)GLYNX_SCREEN_WIDTH)
        DrawPixel(m_state.row_x, (s16)m_state.SPRVPOS.value, m_state.row_pen, type, collide,
            m_state.SPRCOLL & 0x0F, true, 0);
    else
        AddPipelinePixel(m_state.row_x, true, collide && type != 1 && type != 5 ? 1 : 0);

    m_state.row_x = (s16)(m_state.row_x + dx);

    if (m_state.pipe_byte_ready && m_state.row_emit_count == 0)
    {
        int bpp = ((m_state.SPRCTL0 >> 6) & 0x03) + 1;
        bool literal = IS_SET_BIT(m_state.SPRCTL1, 7) ||
            (m_state.pack_state == SUZY_PACK_LITERAL && m_state.pack_count > 0);

        if (literal && ((m_state.pipe_source_bits + bpp + 7) >> 3) <= m_state.pipe_source_issued)
            ConsumeSource(m_state.pipe_time, m_state.pipe_source_bits + bpp);
    }

    return true;
}

INLINE void Suzy::FinishSpriteRowSource(u32 time)
{
    m_state.pipe_source_pending = false;
    m_state.pipe_source_issued = m_state.pipe_source_bytes;
    m_state.pipe_flush_time = time;
    m_state.PROCADR.value = m_state.SPRDLINE.value;
    m_state.fsm_phase = SUZY_PHASE_ROW_FLUSH;
}

INLINE void Suzy::FinishSpriteRowData(u32 left)
{
    u32 ticks = left & ~1u;

    if (IS_SET_BIT(m_state.SPRCTL1, 7) && m_state.pipe_byte_pixels > 0 && ticks >= 2)
        ticks -= 2;

    FinishSpriteRowSource(m_state.pipe_time + ticks);
}

INLINE void Suzy::ScalePen()
{
    u32 h_accum = (u32)m_state.row_h_accum + (u32)m_state.SPRHSIZ.value;
    m_state.row_emit_count = (s16)(h_accum >> 8);
    m_state.row_h_accum = (u16)(h_accum & 0xFF);
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    m_trace_source_pixels++;
#endif

    if (m_state.row_emit_count == 0)
        m_state.pipe_time += 2;
}

INLINE bool Suzy::StepSpriteRow()
{
    if (m_state.pipe_byte_ready)
    {
        if (!PushPipelineByte())
            return false;

        if (m_state.pipe_group_bytes == 4)
            QueuePipelineGroup(m_state.pipe_time + 2);
    }

    while (RunPipelineBurst(m_state.pipe_time)) { }

    if ((m_state.row_dx > 0 && m_state.row_x >= GLYNX_SCREEN_WIDTH) || (m_state.row_dx < 0 && m_state.row_x < 0))
    {
        while (RunPipelineBurst(m_state.pipe_time + 1)) { }

        u32 abort_time = m_state.pipe_time + k_suzy_source_abort_ticks;

        if (m_state.pipe_bus_source && (s32)(m_state.pipe_bus_time - abort_time) > 0)
            m_state.pipe_bus_time = abort_time;

        FinishSpriteRowSource(m_state.pipe_time);
        return true;
    }

    if (m_state.row_emit_count > 0)
        return StepSpritePixel();

    u16 data_end = m_state.SPRDLINE.value;
    int bpp = ((m_state.SPRCTL0 >> 6) & 0x03) + 1;
    u32 left = ((u32)m_state.pipe_source_bytes << 3) - m_state.pipe_source_bits;

    if (IS_SET_BIT(m_state.SPRCTL1, 7))
    {
        if ((u32)bpp >= left)
        {
            FinishSpriteRowData(left);
            return true;
        }

        if (!WaitSource(bpp))
            return false;

        u32 pen = ShiftRegisterGetBits(bpp, data_end);
        m_state.pipe_source_bits += bpp;
        ConsumeSource(m_state.pipe_time, m_state.pipe_source_bits);
        m_state.row_pen = m_state.pen_map[pen & 0x0F];
        ScalePen();
        return true;
    }

    switch (m_state.pack_state)
    {
        case SUZY_PACK_HEADER:
        {
            if (left <= 5)
            {
                FinishSpriteRowData(left);
                return true;
            }

            if (!WaitSource(5))
                return false;

            u32 header = ShiftRegisterGetBits(5, data_end);
            m_state.pipe_source_bits += 5;
            ConsumeSource(m_state.pipe_time + 2, m_state.pipe_source_bits);
            m_state.pipe_time += k_suzy_packet_header_ticks;

            if (header == 0)
            {
                FinishSpriteRowSource(m_state.pipe_time);
                return true;
            }

            m_state.pack_is_literal = (u8)(header >> 4);
            m_state.pack_count = (u8)((header & 0x0F) + 1);
            m_state.pack_state = m_state.pack_is_literal ? SUZY_PACK_LITERAL : SUZY_PACK_RLE_PEN;
            return true;
        }

        case SUZY_PACK_LITERAL:
        case SUZY_PACK_RLE_PEN:
        {
            if ((u32)bpp >= left)
            {
                FinishSpriteRowData(left);
                return true;
            }

            if (!WaitSource(bpp))
                return false;

            u32 pen = ShiftRegisterGetBits(bpp, data_end);
            m_state.pipe_source_bits += bpp;
            m_state.pack_pen = m_state.pen_map[pen & 0x0F];
            ConsumeSource(m_state.pipe_time, m_state.pipe_source_bits);

            if (m_state.pack_state == SUZY_PACK_RLE_PEN || m_state.pack_count == 1)
                ConsumeSource(m_state.pipe_time + 2, m_state.pipe_source_bits + k_suzy_header_preshift_bits);

            if (m_state.pack_state == SUZY_PACK_RLE_PEN)
                m_state.pack_state = SUZY_PACK_RLE;

            break;
        }

        default:
            break;
    }

    m_state.row_pen = m_state.pack_pen;
    m_state.pack_count--;

    if (m_state.pack_count == 0)
        m_state.pack_state = SUZY_PACK_HEADER;

    ScalePen();
    return true;
}

INLINE bool Suzy::FlushSpriteRow()
{
    if (m_state.pipe_byte_pixels > 0)
    {
        if (!PushPipelineByte())
            return false;

        if ((s32)(m_state.pipe_time - m_state.pipe_flush_time) > 0)
            m_state.pipe_flush_time = m_state.pipe_time;

        m_state.pipe_flush_time += 2;
        QueuePipelineGroup(m_state.pipe_flush_time + 4);
    }
    else if (m_state.pipe_fifo_pushed == 0)
        m_state.pipe_flush_time += k_suzy_empty_row_ticks;
    else
        QueuePipelineGroup(m_state.pipe_flush_time + 4);

    while (m_state.pipe_burst_count > 0)
    {
        if (!RunPipelineBurst(m_state.pipe_clock + 1))
            return false;
    }

    m_state.pipe_time = m_state.pipe_flush_time + 4;

    if ((s32)(m_state.pipe_bus_time - m_state.pipe_time) > 0)
        m_state.pipe_time = m_state.pipe_bus_time;

    AdvanceSpriteRow(k_suzy_row_turnaround_ticks);
    return true;
}

INLINE void Suzy::BeginSpriteRowSource(u32 start)
{
    m_state.pipe_source_bytes = (u16)(m_state.SPRDLINE.value - m_state.TMPADR.value);
    m_state.pipe_source_issued = 0;
    m_state.pipe_source_bits = 0;
    m_state.pipe_source_pending = false;
    m_state.pipe_refill_count = 0;
    m_state.pipe_burst_count = 0;
    m_state.pipe_group_bytes = 0;
    m_state.pipe_group_video = 0;
    m_state.pipe_group_collision = 0;
    m_state.pipe_byte_ready = false;
    m_state.pipe_byte_pixels = 0;
    m_state.pipe_byte_opaque = 0;
    m_state.pipe_byte_collision = 0;
    m_state.pipe_byte_collision_read = false;
    m_state.pipe_fifo_pushed = 0;
    m_state.pipe_fifo_released = 0;

    bool wide_literal = IS_SET_BIT(m_state.SPRCTL1, 7) && (m_state.SPRCTL0 & 0xC0) != 0;
    m_state.pipe_source_pending = true;
    m_state.pipe_source_time = start;
    m_state.pipe_time = start + k_suzy_unpacker_start_ticks + (wide_literal ? 2 : 0);
    m_state.pipe_bus_time = start;
    m_state.pipe_bus_source = false;
}

INLINE void Suzy::BeginSpriteRow(u32 start)
{
    s32 y = (s16)m_state.SPRVPOS.value;
    bool away_y = (y < 0 && m_state.row_dy < 0) || (y >= GLYNX_SCREEN_HEIGHT && m_state.row_dy > 0);

    m_state.pipe_time = start;
    m_state.fsm_phase = SUZY_PHASE_ROW_BEGIN;
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    m_trace_row_time = start;
    m_trace_source_pixels = 0;
    m_trace_output_pixels = 0;
#endif

    if (m_state.quad_pixel_height > 0 && !away_y)
        return;

    m_state.pipe_time = start + k_suzy_vertical_skip_ticks;

    while (m_state.quad_row < m_state.quad_pixel_height)
        MoveSpriteRow();

    m_state.fsm_phase = SUZY_PHASE_QUAD_END;
}

INLINE void Suzy::MoveSpriteRow()
{
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    TraceSpriteEvent(TRACE_SUZY_SPRITE_ROW);
    m_trace_row_time = m_state.pipe_time;
#endif

    m_state.SPRVPOS.value = (u16)((s16)m_state.SPRVPOS.value + m_state.row_dy);
    m_state.TILTACUM.value = (u16)(m_state.TILTACUM.value + m_state.TILT.value);
    s32 tilt_carry = (s16)m_state.TILTACUM.value >> 8;
    m_state.HPOSSTRT.value = (u16)((s16)m_state.HPOSSTRT.value + tilt_carry);
    m_state.TILTACUM.value &= 0x00FF;
    m_state.SPRHSIZ.value += m_state.STRETCH.value;
    m_state.quad_row++;
}

INLINE void Suzy::AdvanceSpriteRow(u32 ticks)
{
    int reload_depth = (m_state.SPRCTL1 >> 4) & 0x03;

    m_state.pipe_time += ticks;

    if (reload_depth >= 2)
        m_state.pipe_time += k_suzy_stretch_row_ticks;

    if (reload_depth >= 3)
        m_state.pipe_time += k_suzy_tilt_row_ticks;

    MoveSpriteRow();

    if (m_state.quad_row < m_state.quad_pixel_height)
        m_state.fsm_phase = SUZY_PHASE_ROW_FETCH;
    else
    {
        m_state.pipe_time += k_suzy_next_line_ticks;
        m_state.fsm_phase = SUZY_PHASE_QUAD_END;
    }
}

INLINE void Suzy::StepLegacyDelay(u32 cycles)
{
    if (m_state.sprite_cycles > cycles)
        m_state.sprite_cycles -= cycles;
    else
        FinishBlitter();
}

INLINE void Suzy::StepBlitter()
{
    while (m_state.fsm_phase != SUZY_PHASE_IDLE && (s32)(m_state.pipe_time - m_state.pipe_clock) <= 0)
    {
        if (!StepBlitterPhase())
            return;
    }
}

INLINE bool Suzy::StepBlitterPhase()
{
    u32 start;

    switch (m_state.fsm_phase)
    {
        case SUZY_PHASE_SCB_FETCH:
        {
            if ((m_state.SCBNEXT.value & 0xFF00) == 0)
            {
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
                TraceSpriteEvent(TRACE_SUZY_SPRITE_SKIP, TRACE_SUZY_SPRITE_SKIP_INVALID_TERMINAL);
#endif
                m_state.fsm_phase = SUZY_PHASE_FINISH;
                break;
            }

            if (!FetchPipelineBytes(m_state.pipe_time, m_state.SCBNEXT.value, 3, &start))
                return false;

            DebugSuzy("Drawing sprite at SCB %04X", m_state.SCBNEXT.value);

            m_state.SCBADR.value = m_state.SCBNEXT.value;
            m_state.TMPADR.value = m_state.SCBADR.value;

            m_state.SPRCTL0 = RamRead(m_state.TMPADR.value++);
            m_state.SPRCTL1 = RamRead(m_state.TMPADR.value++);
            m_state.SPRCOLL = RamRead(m_state.TMPADR.value++);
            m_state.SCBNEXT.value = RamReadWord(m_state.TMPADR.value);
            m_state.fred = 0;
            m_state.everon = false;
            m_state.pipe_time = m_state.pipe_bus_time;
            m_state.fsm_phase = SUZY_PHASE_SCB_RELOAD;
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
            BeginSpriteBoundingBox();
#endif
            break;
        }

        case SUZY_PHASE_SCB_RELOAD:
        {
            if (IS_SET_BIT(m_state.SPRCTL1, 2))
            {
                if (!FetchPipelineBytes(m_state.pipe_time, m_state.TMPADR.value, 2, &start))
                    return false;

                m_state.TMPADR.value += 2;
                m_state.pipe_time = m_state.pipe_bus_time + k_suzy_skip_scb_ticks;
                DebugSuzy("Skipping sprite at SCB %04X due to SPRCTL1 bit 2 set", m_state.SCBADR.value);

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
                TraceSpriteEvent(TRACE_SUZY_SPRITE_SKIP, TRACE_SUZY_SPRITE_SKIP_DISABLED);

                if (m_scb_accumulation_enabled)
                {
                    GLYNX_SCB_Info si = {};
                    si.scb_address = m_state.SCBADR.value;
                    si.scb_next = m_state.SCBNEXT.value;
                    si.sprctl0 = m_state.SPRCTL0;
                    si.sprctl1 = m_state.SPRCTL1;
                    si.sprcoll = m_state.SPRCOLL;
                    si.skipped = true;
                    si.hoff = (s16)m_state.HOFF.value;
                    si.voff = (s16)m_state.VOFF.value;
                    m_frame_scb_list.push_back(si);
                }
#endif
                m_state.fsm_phase = SUZY_PHASE_SCB_NEXT;
                break;
            }

            int reload_depth = (m_state.SPRCTL1 >> 4) & 0x03;
            u32 bytes = reload_depth == 0 ? 8 : 10 + (reload_depth << 1);

            if (!FetchPipelineBytes(m_state.pipe_time, m_state.TMPADR.value, bytes, &start))
                return false;

            m_state.TMPADR.value += 2;
            m_state.SPRDLINE.value = RamReadWord(m_state.TMPADR.value);
            m_state.PROCADR.value = m_state.SPRDLINE.value;
            m_state.TMPADR.value += 2;
            m_state.HPOSSTRT.value = RamReadWord(m_state.TMPADR.value);
            m_state.TMPADR.value += 2;
            m_state.VPOSSTRT.value = RamReadWord(m_state.TMPADR.value);
            m_state.TMPADR.value += 2;
            m_state.STRETCH.value = 0;
            m_state.TILT.value = 0;

            if (reload_depth >= 1)
            {
                m_state.SPRHSIZ.value = RamReadWord(m_state.TMPADR.value);
                m_state.TMPADR.value += 2;
                m_state.SPRVSIZ.value = RamReadWord(m_state.TMPADR.value);
                m_state.TMPADR.value += 2;
            }

            if (reload_depth >= 2)
            {
                m_state.STRETCH.value = RamReadWord(m_state.TMPADR.value);
                m_state.TMPADR.value += 2;
            }

            if (reload_depth >= 3)
            {
                m_state.TILT.value = RamReadWord(m_state.TMPADR.value);
                m_state.TMPADR.value += 2;
            }

            m_state.pipe_time = m_state.pipe_bus_time;
            m_state.fsm_phase = SUZY_PHASE_PALETTE;
            break;
        }

        case SUZY_PHASE_PALETTE:
        {
            if (IS_NOT_SET_BIT(m_state.SPRCTL1, 3))
            {
                if (!FetchPipelineBytes(m_state.pipe_time + k_suzy_palette_setup_ticks, m_state.TMPADR.value, 8, &start))
                    return false;

                // A palette starting at xxFA leaves pens C-F unchanged (hardware bug)
                const int bytes_to_read = m_state.TMPADR.low == 0xFA ? 6 : 8;

                for (int i = 0; i < bytes_to_read; ++i)
                {
                    u8 byte = RamRead(m_state.TMPADR.value++);
                    m_state.pen_map[(i << 1) + 0] = (byte >> 4) & 0x0F;
                    m_state.pen_map[(i << 1) + 1] = (byte & 0x0F);
                }

                m_state.pipe_time = m_state.pipe_bus_time + k_suzy_first_line_ticks;
            }
            else
                m_state.pipe_time += k_suzy_first_line_no_palette_ticks;

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
            if (m_scb_accumulation_enabled)
            {
                GLYNX_SCB_Info si = {};
                si.scb_address = m_state.SCBADR.value;
                si.scb_next = m_state.SCBNEXT.value;
                si.sprctl0 = m_state.SPRCTL0;
                si.sprctl1 = m_state.SPRCTL1;
                si.sprcoll = m_state.SPRCOLL;
                si.hpos = (s16)m_state.HPOSSTRT.value;
                si.vpos = (s16)m_state.VPOSSTRT.value;
                si.sprdline = m_state.SPRDLINE.value;
                si.sprhsiz = m_state.SPRHSIZ.value;
                si.sprvsiz = m_state.SPRVSIZ.value;
                si.stretch = m_state.STRETCH.value;
                si.tilt = m_state.TILT.value;
                si.skipped = false;
                si.hoff = (s16)m_state.HOFF.value;
                si.voff = (s16)m_state.VOFF.value;
                memcpy(si.pen_map, m_state.pen_map, 16);
                m_frame_scb_list.push_back(si);
            }

            TraceSpriteEvent(TRACE_SUZY_SPRITE_SCB);
#endif

            m_state.HPOSSTRT.value = (u16)((s16)m_state.HPOSSTRT.value - (s16)m_state.HOFF.value);
            m_state.VPOSSTRT.value = (u16)((s16)m_state.VPOSSTRT.value - (s16)m_state.VOFF.value);
            m_state.TILTACUM.value = 0;
            m_state.spr_quadrant = 0;
            BeginQuadrant();
            m_state.fsm_phase = SUZY_PHASE_LINE_FETCH;
            break;
        }

        case SUZY_PHASE_LINE_FETCH:
        {
            u16 line_address = m_state.SPRDLINE.value;

            if (!FetchPipelineBytes(m_state.pipe_time, line_address, 1, &start))
                return false;

            u8 sprdoff = RamRead(line_address);
            m_state.SPRDOFF.value = sprdoff;
            m_state.TMPADR.value = (u16)(line_address + 1);
            m_state.SPRDLINE.value = (u16)(line_address + (u16)sprdoff);
            m_state.PROCADR.value = (sprdoff > 1) ? m_state.TMPADR.value : m_state.SPRDLINE.value;
            m_state.quad_row = 0;
            m_state.quad_pixel_height = 0;

            if (sprdoff == 0)
            {
                m_state.pipe_time = start;
                m_state.fsm_phase = SUZY_PHASE_QUAD_END;
                break;
            }

            if (sprdoff == 1)
            {
                m_state.pipe_time = start + k_suzy_next_quadrant_ticks;
                m_state.fsm_phase = SUZY_PHASE_QUAD_END;
                break;
            }

            m_state.VSIZACUM.value = m_state.VSIZACUM.value + m_state.SPRVSIZ.value;
            m_state.quad_pixel_height = (s16)(m_state.VSIZACUM.value >> 8);
            m_state.VSIZACUM.value &= 0x00FF;

            BeginSpriteRow(start);
            break;
        }

        case SUZY_PHASE_ROW_FETCH:
        {
            u16 line_address = (u16)(m_state.TMPADR.value - 1);

            if (!FetchPipelineBytes(m_state.pipe_time, line_address, 1, &start))
                return false;

            BeginSpriteRow(start);
            break;
        }

        case SUZY_PHASE_ROW_BEGIN:
        {
            s32 x = (s16)m_state.HPOSSTRT.value + m_state.row_offset;
            s32 y = (s16)m_state.SPRVPOS.value;

            if (y < 0 || y >= GLYNX_SCREEN_HEIGHT)
            {
                m_state.PROCADR.value = m_state.SPRDLINE.value;
                AdvanceSpriteRow(k_suzy_vertical_clip_ticks);
                break;
            }

            if ((x < 0 && m_state.row_dx < 0) || (x >= GLYNX_SCREEN_WIDTH && m_state.row_dx > 0))
            {
                m_state.PROCADR.value = m_state.SPRDLINE.value;
                AdvanceSpriteRow(k_suzy_horizontal_clip_ticks);
                break;
            }

            if (!AcquireBus(m_state.pipe_time + k_suzy_source_setup_ticks, &start))
                return false;

            m_state.row_x = (s16)x;
            m_state.row_h_accum = m_state.row_size_left ? 0 : m_state.HSIZOFF.value;
            m_state.row_emit_count = 0;
            m_state.row_pen = 0;
            m_state.pack_state = SUZY_PACK_HEADER;
            m_state.pack_count = 0;
            m_state.pack_pen = 0;
            m_state.pack_is_literal = 0;
            BeginSpriteRowSource(start);
            ShiftRegisterReset(m_state.TMPADR.value);
            m_state.fsm_phase = SUZY_PHASE_ROW_PAINT;
            break;
        }

        case SUZY_PHASE_ROW_PAINT:
            return StepSpriteRow();

        case SUZY_PHASE_ROW_FLUSH:
            return FlushSpriteRow();

        case SUZY_PHASE_QUAD_END:
        {
            if (m_state.sprsys_vstrech)
            {
                s16 add = (s16)m_state.STRETCH.value * (s16)m_state.quad_pixel_height;
                m_state.SPRVSIZ.value += add;
            }

            if (m_state.SPRDOFF.low == 0)
            {
                m_state.fsm_phase = SUZY_PHASE_SPR_END;
                break;
            }

            if (m_state.SPRDOFF.low == 1)
            {
                m_state.spr_quadrant = (m_state.spr_quadrant + 1) & 3;
                BeginQuadrant();
            }

            m_state.fsm_phase = SUZY_PHASE_LINE_FETCH;
            break;
        }

        case SUZY_PHASE_SPR_END:
        {
            u16 colpos = m_state.SCBADR.value + m_state.COLLOFF.value;
            bool collide = !m_state.sprsys_dontcollide && IS_NOT_SET_BIT(m_state.SPRCOLL, 5);
            int type = (m_state.SPRCTL0 & 0x07);

            if (collide && type >= 2 && type != 5)
                RamWrite(colpos, m_state.fred);

            if (IS_SET_BIT(m_state.SPRGO, 2))
            {
                u8 depository = RamRead(colpos);
                depository = m_state.everon ? UNSET_BIT(depository, 7) : SET_BIT(depository, 7);
                RamWrite(colpos, depository);
            }

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
            if ((collide && type >= 2 && type != 5) || IS_SET_BIT(m_state.SPRGO, 2))
                TraceSpriteEvent(TRACE_SUZY_SPRITE_COLLISION);

            AddSpriteBoundingBox();
#endif

            m_state.pipe_time += k_suzy_next_scb_ticks + 4;
            m_state.fsm_phase = SUZY_PHASE_SCB_NEXT;
            break;
        }

        case SUZY_PHASE_SCB_NEXT:
        {
            if (m_state.sprsys_stopsprites || ((m_state.SCBNEXT.value & 0xFF00) == 0))
            {
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
                u8 reason = m_state.sprsys_stopsprites ? TRACE_SUZY_SPRITE_SKIP_STOPPED : TRACE_SUZY_SPRITE_SKIP_INVALID_TERMINAL;
                TraceSpriteEvent(TRACE_SUZY_SPRITE_SKIP, reason);
#endif
                m_state.pipe_time += k_suzy_finish_ticks;
                m_state.fsm_phase = SUZY_PHASE_FINISH;
            }
            else
                m_state.fsm_phase = SUZY_PHASE_SCB_FETCH;

            break;
        }

        default:
        {
            if (!AcquireBus(m_state.pipe_time, &start))
                return false;

            if (start == m_state.pipe_time)
                FinishBlitter();
            else
                m_state.pipe_time = start;

            break;
        }
    }

    return true;
}

INLINE void Suzy::BeginQuadrant()
{
    int flip = (m_state.SPRCTL0 >> 5) & 1;
    flip |= (m_state.SPRCTL0 >> 3) & 2;
    int start_quad = m_state.SPRCTL1 & 3;
    QuadPos pos = m_quad_lut[m_state.spr_quadrant][start_quad][flip];
    QuadPos size_pos = m_quad_lut[m_state.spr_quadrant][start_quad][0];
    QuadPos start_pos = m_quad_lut[0][start_quad][flip];

    m_state.row_dx = pos.left ? -1 : 1;
    m_state.row_dy = pos.up ? -1 : 1;
    m_state.row_offset = pos.left != start_pos.left ? m_state.row_dx : 0;
    m_state.row_size_left = size_pos.left;
    m_state.SPRVPOS.value = m_state.VPOSSTRT.value;
    m_state.VSIZACUM.value = size_pos.up ? 0 : m_state.VSIZOFF.value;

    if (pos.up != start_pos.up)
        m_state.SPRVPOS.value = (u16)((s16)m_state.SPRVPOS.value + m_state.row_dy);
}

INLINE void Suzy::AddPackedPixelTicks(bool charge_timing)
{
    if (!charge_timing)
        return;

    m_state.pack_pixel_pair = (m_state.pack_pixel_pair + 1) & 3;

    if ((m_state.pack_pixel_pair & 1) == 0)
        AddSpriteCycles(k_suzy_packed_pair_ticks);

    if (m_state.pack_pixel_pair == 0)
        AddSpriteCycles(k_suzy_packed_quad_ticks);
}

INLINE void Suzy::DrawSprite()
{
    DebugSuzy("Drawing sprite at SCB %04X", m_state.SCBNEXT.value);

    m_state.SCBADR.value = m_state.SCBNEXT.value;
    m_state.TMPADR.value = m_state.SCBADR.value;

    m_state.SPRCTL0 = RamRead(m_state.TMPADR.value++);
    m_state.SPRCTL1 = RamRead(m_state.TMPADR.value++);
    m_state.SPRCOLL = RamRead(m_state.TMPADR.value++);
    m_state.SCBNEXT.value = RamReadWord(m_state.TMPADR.value);
    m_state.TMPADR.value += 2;
    AddSpriteCycles(5 * k_suzy_ram_read_ticks);  // 5 bytes from SCB header
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    BeginSpriteBoundingBox();
#endif

    if (IS_SET_BIT(m_state.SPRCTL1, 2))
    {
        DebugSuzy("Skipping sprite at SCB %04X due to SPRCTL1 bit 2 set", m_state.SCBADR.value);

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
        TraceSpriteEvent(TRACE_SUZY_SPRITE_SKIP, TRACE_SUZY_SPRITE_SKIP_DISABLED);
#endif
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
        if (m_scb_accumulation_enabled)
        {
            GLYNX_SCB_Info si = {};
            si.scb_address = m_state.SCBADR.value;
            si.scb_next = m_state.SCBNEXT.value;
            si.sprctl0 = m_state.SPRCTL0;
            si.sprctl1 = m_state.SPRCTL1;
            si.sprcoll = m_state.SPRCOLL;
            si.skipped = true;
            si.hoff = (s16)m_state.HOFF.value;
            si.voff = (s16)m_state.VOFF.value;
            m_frame_scb_list.push_back(si);
        }
#endif
        return;
    }

    int bpp = ((m_state.SPRCTL0 >> 6) & 0x03) + 1;
    bool h_flip = IS_SET_BIT(m_state.SPRCTL0, 5);
    bool v_flip = IS_SET_BIT(m_state.SPRCTL0, 4);
    int flip = (h_flip ? 1 : 0) | (v_flip ? 2 : 0);
    int type = (m_state.SPRCTL0 & 0x07);

    DebugSuzy("  SPRCTL0: BPP=%d, HFLIP=%d, VFLIP=%d, TYPE=%d", bpp, h_flip ? 1 : 0, v_flip ? 1 : 0, type);

    bool literal_only = IS_SET_BIT(m_state.SPRCTL1, 7);
    int reload_depth = (m_state.SPRCTL1 >> 4) & 0x03;
    bool reload_palette = IS_NOT_SET_BIT(m_state.SPRCTL1, 3);
    bool start_up = IS_SET_BIT(m_state.SPRCTL1, 1);
    bool start_left = IS_SET_BIT(m_state.SPRCTL1, 0);
    int start_quad = (start_left ? 1 : 0) | (start_up ? 2 : 0);

    DebugSuzy("  SPRCTL1: LITERAL=%d, RDEPTH=%d, RPALETTE=%d, STARTUP=%d, STARTLEFT=%d",
              literal_only ? 1 : 0, reload_depth, reload_palette ? 1 : 0, start_up ? 1 : 0, start_left ? 1 : 0);

    m_state.fred = 0;
    bool collide = !m_state.sprsys_dontcollide && IS_NOT_SET_BIT(m_state.SPRCOLL, 5);
    u8 collision_id = (m_state.SPRCOLL & 0x0F);

    DebugSuzy("  SPRCOLL: COLLIDE=%s, COLLISIONID=%d", collide ? "YES" : "NO", collision_id);

    bool vertical_stretch = m_state.sprsys_vstrech;

    m_state.SPRDLINE.value = RamReadWord(m_state.TMPADR.value);
    m_state.PROCADR.value = m_state.SPRDLINE.value;
    m_state.TMPADR.value += 2;
    m_state.HPOSSTRT.value = RamReadWord(m_state.TMPADR.value);
    m_state.TMPADR.value += 2;
    m_state.VPOSSTRT.value = RamReadWord(m_state.TMPADR.value);
    m_state.TMPADR.value += 2;
    AddSpriteCycles(6 * k_suzy_ram_read_ticks);  // 6 bytes for position data

    m_state.STRETCH.value = 0;
    m_state.TILT.value = 0;

    if (reload_depth == 1)
    {
        m_state.SPRHSIZ.value = RamReadWord(m_state.TMPADR.value);
        m_state.TMPADR.value += 2;
        m_state.SPRVSIZ.value = RamReadWord(m_state.TMPADR.value);
        m_state.TMPADR.value += 2;
        AddSpriteCycles(4 * k_suzy_ram_read_ticks);  // 4 bytes for size
    }
    else if (reload_depth == 2)
    {
        m_state.SPRHSIZ.value = RamReadWord(m_state.TMPADR.value);
        m_state.TMPADR.value += 2;
        m_state.SPRVSIZ.value = RamReadWord(m_state.TMPADR.value);
        m_state.TMPADR.value += 2;
        m_state.STRETCH.value = RamReadWord(m_state.TMPADR.value);
        m_state.TMPADR.value += 2;
        AddSpriteCycles(6 * k_suzy_ram_read_ticks);  // 6 bytes for size+stretch
    }
    else if (reload_depth == 3)
    {
        m_state.SPRHSIZ.value = RamReadWord(m_state.TMPADR.value);
        m_state.TMPADR.value += 2;
        m_state.SPRVSIZ.value = RamReadWord(m_state.TMPADR.value);
        m_state.TMPADR.value += 2;
        m_state.STRETCH.value = RamReadWord(m_state.TMPADR.value);
        m_state.TMPADR.value += 2;
        m_state.TILT.value = RamReadWord(m_state.TMPADR.value);
        m_state.TMPADR.value += 2;
        AddSpriteCycles(8 * k_suzy_ram_read_ticks);  // 8 bytes for size+stretch+tilt
    }

    if (reload_palette)
    {
        // A palette starting at xxFA leaves pens C-F unchanged (hardware bug)
        const int bytes_to_read = m_state.TMPADR.low == 0xFA ? 6 : 8;
        AddSpriteCycles(8 * k_suzy_ram_read_ticks);

        for (int i = 0; i < bytes_to_read; ++i)
        {
            u8 byte = RamRead(m_state.TMPADR.value++);
            m_state.pen_map[(i << 1) + 0] = (byte >> 4) & 0x0F;
            m_state.pen_map[(i << 1) + 1] = (byte & 0x0F);
        }
    }

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    if (m_scb_accumulation_enabled)
    {
        GLYNX_SCB_Info si = {};
        si.scb_address = m_state.SCBADR.value;
        si.scb_next = m_state.SCBNEXT.value;
        si.sprctl0 = m_state.SPRCTL0;
        si.sprctl1 = m_state.SPRCTL1;
        si.sprcoll = m_state.SPRCOLL;
        si.hpos = (s16)m_state.HPOSSTRT.value;
        si.vpos = (s16)m_state.VPOSSTRT.value;
        si.sprdline = m_state.SPRDLINE.value;
        si.sprhsiz = m_state.SPRHSIZ.value;
        si.sprvsiz = m_state.SPRVSIZ.value;
        si.stretch = m_state.STRETCH.value;
        si.tilt = m_state.TILT.value;
        si.skipped = false;
        si.hoff = (s16)m_state.HOFF.value;
        si.voff = (s16)m_state.VOFF.value;
        memcpy(si.pen_map, m_state.pen_map, 16);
        m_frame_scb_list.push_back(si);
    }
#endif

    m_state.everon = false;

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    TraceSpriteEvent(TRACE_SUZY_SPRITE_SCB);
#endif

    s32 hoff = (s16)m_state.HOFF.value;
    s32 voff = (s16)m_state.VOFF.value;

    s32 base_hpos = (s16)m_state.HPOSSTRT.value - hoff;
    s32 base_vpos = (s16)m_state.VPOSSTRT.value - voff;

    int quadrant = 0;
    QuadPos pos = m_quad_lut[quadrant][start_quad][flip];
    QuadPos size_pos = m_quad_lut[quadrant][start_quad][0];
    QuadPos start_pos = pos;

    m_state.TILTACUM.value = 0;

    s32 dx = pos.left ? -1 : +1;
    s32 dy = pos.up ? -1 : +1;

    s32 cur_y = base_vpos;
    m_state.VSIZACUM.value = size_pos.up ? 0 : m_state.VSIZOFF.value;

    while (true)
    {
        u16 line_address = m_state.SPRDLINE.value;
        u8 sprdoff = RamRead(line_address);
        AddSpriteCycles(k_suzy_ram_read_ticks);  // sprdoff byte
        u16 next_ptr = (u16)(line_address + (u16)sprdoff);

        m_state.SPRDLINE.value = next_ptr;
        m_state.PROCADR.value = next_ptr;

        if (sprdoff <= 1)
        {
            AddSpriteCycles(k_suzy_control_line_ticks);

            // end of sprite
            if (sprdoff == 0)
            {
                break;
            }

            // advance to next quadrant
            quadrant = (quadrant + 1) & 3;
            pos = m_quad_lut[quadrant][start_quad][flip];
            size_pos = m_quad_lut[quadrant][start_quad][0];

            dx = pos.left ? -1 : +1;
            dy = pos.up   ? -1 : +1;

            cur_y = base_vpos;
            m_state.VSIZACUM.value = size_pos.up ? 0 : m_state.VSIZOFF.value;

            if (pos.up != start_pos.up)
                cur_y += dy;

            continue;
        }

        u16 data_begin = (u16)(line_address + 1);
        u16 data_end   = next_ptr;

        m_state.VSIZACUM.value = m_state.VSIZACUM.value + m_state.SPRVSIZ.value;
        s16 pixel_height = (s16)(m_state.VSIZACUM.value >> 8);
        m_state.VSIZACUM.value &= 0x00FF;

        if (pixel_height <= 0)
            AddSpriteCycles(k_suzy_fast_vertical_skip_ticks);

        if (pixel_height > 0 && literal_only && bpp == 4 && m_state.SPRHSIZ.value < 0x0100)
            AddSpriteCycles(k_suzy_fast_4bpp_downscale_record_ticks);

        for (int row = 0; row < pixel_height; ++row)
        {
            s32 start_x = base_hpos;

            if (pos.left != start_pos.left)
                start_x += dx;

            bool away_x = (start_x < 0 && dx < 0) ||
                    (start_x >= GLYNX_SCREEN_WIDTH && dx > 0);

            u32 haccum_init = size_pos.left ? 0 : m_state.HSIZOFF.value;
            m_state.row_collision_burst_mask = 0;
            m_state.row_collision_read_burst_mask = 0;

            if (literal_only)
            {
                DrawSpriteLineLiteral(data_begin, data_end, start_x, cur_y, dx, bpp, type, m_state.SPRHSIZ.value, haccum_init, collide, collision_id);
            }
            else
            {
                DrawSpriteLinePacked(data_begin, data_end, start_x, cur_y, dx, bpp, type, m_state.SPRHSIZ.value, haccum_init, collide, collision_id);
            }

            bool visible_y = ((u32)cur_y < (u32)GLYNX_SCREEN_HEIGHT);
            bool away_y = (cur_y < 0 && dy < 0) || (cur_y >= GLYNX_SCREEN_HEIGHT && dy > 0);

            if ((visible_y && away_x) || (!visible_y && !away_y))
                AddSpriteCycles(k_suzy_clipped_row_ticks);

            u32 row_bus_ticks = visible_y && !away_x && !literal_only ? k_suzy_visible_row_ticks : 0;

            if (visible_y && !away_x && !literal_only)
            {
                if (reload_depth != 0)
                    row_bus_ticks += k_suzy_packed_reload_row_ticks;

                if (((u16)(data_end - data_begin) > 4))
                    row_bus_ticks -= k_suzy_packed_wide_row_discount_ticks;
            }
            AddSpriteCycles(row_bus_ticks);

            if (!away_y && reload_depth >= 2)
                AddSpriteCycles(k_suzy_stretch_row_ticks);
            if (!away_y && reload_depth >= 3)
                AddSpriteCycles(k_suzy_tilt_row_ticks);

            cur_y += dy;

            m_state.TILTACUM.value = (u16)(m_state.TILTACUM.value + m_state.TILT.value);
            s32 tilt_carry = (s16)m_state.TILTACUM.value >> 8;
            base_hpos += tilt_carry;
            m_state.TILTACUM.value &= 0x00FF;

            m_state.SPRHSIZ.value += m_state.STRETCH.value;
        }

        if (vertical_stretch)
        {
            s16 add = (s16)m_state.STRETCH.value * (s16)pixel_height;
            m_state.SPRVSIZ.value += add;
        }

    }

    u16 colpos = m_state.SCBADR.value + m_state.COLLOFF.value;

    if (!literal_only)
        AddSpriteCycles(k_suzy_packed_scb_ticks);

    if (collide)
    {
        switch (type)
        {
            case 2: // BOUNDARY-SHADOW
            case 3: // BOUNDARY
            case 4: // NORMAL
            case 6: // XOR
            case 7: // SHADOW
                RamWrite(colpos, m_state.fred);
                break;
            default:
                // BACKGROUND, BACKGROUND NON-COLLIDING, NON-COLLIDABLE
                break;
        }
    }

    if (IS_SET_BIT(m_state.SPRGO, 2))
    {
        u8 depository = RamRead(colpos);
        depository = m_state.everon ? UNSET_BIT(depository, 7) : SET_BIT(depository, 7);
        RamWrite(colpos, depository);
    }

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    if ((collide && type >= 2 && type != 5) || IS_SET_BIT(m_state.SPRGO, 2))
        TraceSpriteEvent(TRACE_SUZY_SPRITE_COLLISION);
#endif

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    AddSpriteBoundingBox();
#endif
}

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
INLINE void Suzy::BeginSpriteBoundingBox()
{
    m_sprite_bounding_box_active = false;

    if (unlikely(m_sprite_bounding_box_mode != GLYNX_SPRITE_BOUNDING_BOX_DISABLED))
    {
        m_sprite_bounding_box_active = 
                (m_sprite_bounding_box_mode == GLYNX_SPRITE_BOUNDING_BOX_ALL) || 
                ((m_sprite_bounding_box_mode == GLYNX_SPRITE_BOUNDING_BOX_SPRCOLL_BIT_7) && IS_SET_BIT(m_state.SPRCOLL, 7));
        m_sprite_bounding_box_valid = false;
        m_sprite_bounding_box_min_x = 0x7FFFFFFF;
        m_sprite_bounding_box_min_y = 0x7FFFFFFF;
        m_sprite_bounding_box_max_x = -0x7FFFFFFF;
        m_sprite_bounding_box_max_y = -0x7FFFFFFF;
    }
}

INLINE void Suzy::AddSpriteBoundingBox()
{
    if (!m_sprite_bounding_box_active || !m_sprite_bounding_box_valid)
        return;

    GLYNX_Sprite_Bounding_Box box = {};
    box.x0 = m_sprite_bounding_box_min_x;
    box.y0 = m_sprite_bounding_box_min_y;
    box.x1 = m_sprite_bounding_box_max_x;
    box.y1 = m_sprite_bounding_box_max_y;
    m_sprite_bounding_box_list.push_back(box);
}
#endif

INLINE u32 Suzy::CalculateFastLiteralRowTicks(u32 source_bytes, u32 source_pixels,
                                              u32 output_pixels, s32 x, s32 dx,
                                              int bpp, u16 hsiz)
{
    s32 clip_distance = dx > 0 ? GLYNX_SCREEN_WIDTH - x : x + 1;
    u32 outputs_before_clip = MIN(output_pixels, (u32)clip_distance);
    bool regular_clip = output_pixels > outputs_before_clip;
    u32 pipeline_source_pixels = source_pixels;

    if (regular_clip && hsiz == 0x0100)
        pipeline_source_pixels = MIN(source_pixels, outputs_before_clip + 1);

    switch (bpp)
    {
        case 1:
        {
            u32 pipeline_pixels = MAX(pipeline_source_pixels, outputs_before_clip);
            u32 ticks = k_suzy_literal_row_internal_ticks +
                    ((pipeline_pixels >> 1) * k_suzy_literal_1bpp_pixel_pair_ticks) +
                    k_suzy_fast_1bpp_row_handoff_ticks;

            if (regular_clip && outputs_before_clip < k_suzy_pixel_fifo_outputs)
                ticks -= k_suzy_fast_packed_clip_overlap_ticks;

            if (!regular_clip && output_pixels > 0)
            {
                s32 last_x = x + dx * (s32)(output_pixels - 1);
                bool partial_word = dx > 0 ? (last_x & 1) == 0 : (last_x & 1) != 0;

                if ((pipeline_pixels & 1) != 0)
                    ticks += k_suzy_literal_1bpp_half_pair_ticks;

                if (partial_word)
                    ticks += k_suzy_pixel_builder_even_end_ticks;
                else if ((pipeline_pixels & 1) == 0)
                    ticks += k_suzy_pixel_builder_complete_end_ticks;
            }

            return ticks;
        }

        case 2:
        {
            u32 ticks = k_suzy_literal_row_internal_ticks + (pipeline_source_pixels << 1);
            ticks += regular_clip ? k_suzy_source_fifo_burst_ticks : ((pipeline_source_pixels << 1) / k_suzy_unpacker_shift_bits);
            return ticks;
        }

        case 3:
            return k_suzy_literal_row_internal_ticks + (pipeline_source_pixels << 1) + (pipeline_source_pixels >> 2);

        case 4:
        default:
        {
            if (hsiz > 0x0100 && source_pixels == 1)
                return k_suzy_literal_4bpp_upscale_ticks + (output_pixels << 1);

            u32 source_ticks = ((pipeline_source_pixels * k_suzy_pipeline_pixel_pair_ticks + 1) >> 1);

            if (source_ticks >= k_suzy_literal_4bpp_source_overlap_ticks)
                source_ticks -= k_suzy_literal_4bpp_source_overlap_ticks;

            u32 video_ticks = k_suzy_visible_row_ticks +
                    ((source_bytes + k_suzy_source_fifo_bytes) >> 3) +
                    ((outputs_before_clip * k_suzy_pipeline_pixel_pair_ticks + 1) >> 1);

            u32 ticks = MAX(source_ticks, video_ticks);

            if (regular_clip && outputs_before_clip >= GLYNX_SCREEN_WIDTH)
                ticks += k_suzy_pixel_builder_complete_end_ticks << 1;

            return ticks;
        }
    }
}

INLINE void Suzy::DrawSpriteLineLiteral(u16 data_begin, u16 data_end,
                                        s32 x, s32 y, s32 dx,
                                        int bpp, int type, u16 hsiz, u32 haccum_init, bool collide, u8 collision_id)
{
    u32 source_bytes = (u16)(data_end - data_begin);
    u32 source_pixels = (((source_bytes << 3) - 1) / (u32)bpp);
    u32 output_pixels = (haccum_init + source_pixels * hsiz) >> 8;
    bool visible_y = (u32)y < (u32)GLYNX_SCREEN_HEIGHT;
    bool away_x = (x < 0 && dx < 0) || (x >= GLYNX_SCREEN_WIDTH && dx > 0);

    if (visible_y && !away_x)
    {
        AddSpriteCycles(CalculateFastLiteralRowTicks(source_bytes, source_pixels,
                output_pixels, x, dx, bpp, hsiz));
    }

    ShiftRegisterReset(data_begin);

    u32 h_accum = haccum_init;
    bool render = ((u32)y < (u32)GLYNX_SCREEN_HEIGHT);

    while (m_state.shift_register_address != data_end)
    {
        u32 pi = ShiftRegisterGetBits(bpp, data_end);
        if (pi == SHIFTREG_EOF)
            break;

        u8 pen = m_state.pen_map[pi & 0x0F];

        h_accum += (u32)hsiz;
        s32 pixel_count = (s32)(h_accum >> 8);
        h_accum &= 0xFF;

        if (pixel_count > 0)
        {
            if (render)
            {
                for (s32 p = 0; p < pixel_count; ++p)
                {
                    DrawPixel(x, y, pen, type, collide, collision_id, false, bpp);
                    x += dx;
                }

                if ((dx > 0 && x >= GLYNX_SCREEN_WIDTH) || (dx < 0 && x < 0))
                    render = false;
            }
            else
            {
                x += dx * pixel_count;
            }
        }
    }

    m_state.PROCADR.value = data_end;
}

INLINE void Suzy::DrawSpriteLinePacked(u16 data_begin, u16 data_end,
                                       s32 x, s32 y, s32 dx,
                                       int bpp, int type, u16 hsiz, u32 haccum_init, bool collide, u8 collision_id)
{
    u32 source_bytes = (u16)(data_end - data_begin);
    bool visible_y = (u32)y < (u32)GLYNX_SCREEN_HEIGHT;
    bool away_x = (x < 0 && dx < 0) || (x >= GLYNX_SCREEN_WIDTH && dx > 0);
    bool charge_timing = visible_y && !away_x;

    ShiftRegisterReset(data_begin);
    if (charge_timing)
    {
        AddSpriteCycles(source_bytes * k_suzy_ram_read_ticks);
        AddSpriteCycles(k_suzy_packed_line_ticks);
        AddSpriteCycles(k_suzy_packed_row_internal_ticks - k_suzy_packed_packet_ticks);
        if ((type & 0x07) == 6)
            AddSpriteCycles(k_suzy_packed_row_internal_ticks + k_suzy_literal_1bpp_half_pair_ticks);
    }
    m_state.pack_pixel_pair = 0;

    u32 h_accum = haccum_init;
    bool render = ((u32)y < (u32)GLYNX_SCREEN_HEIGHT);

    while (m_state.shift_register_address != data_end)
    {
        u32 header = ShiftRegisterGetBits(5, data_end);
        if (header == 0 || header == SHIFTREG_EOF)
            break;

        u32 is_literal = header >> 4;
        u32 count = (header & 0x0F) + 1;

        if (charge_timing && !is_literal)
        {
            AddSpriteCycles(source_bytes > 4 ?
                k_suzy_source_fifo_burst_ticks : k_suzy_packed_packet_ticks);
        }

        if (is_literal)
        {
            while (count--)
            {
                u32 pi = ShiftRegisterGetBits(bpp, data_end);

                if (pi == SHIFTREG_EOF)
                {
                    m_state.PROCADR.value = data_end;
                    return;
                }

                u8 pen = m_state.pen_map[pi & 0x0F];
                AddPackedPixelTicks(charge_timing && render);

                h_accum += (u32)hsiz;
                s32 pixel_count = (s32)(h_accum >> 8);
                h_accum &= 0xFF;

                if (charge_timing && render && pixel_count > 1)
                    AddSpriteCycles((u32)(pixel_count - 1) << 1);

                if (pixel_count > 0)
                {
                    if (render)
                    {
                        for (s32 p = 0; p < pixel_count; ++p)
                        {
                            DrawPixel(x, y, pen, type, collide, collision_id, false, 0);
                            x += dx;
                        }

                        if ((dx > 0 && x >= GLYNX_SCREEN_WIDTH) || (dx < 0 && x < 0))
                            render = false;
                    }
                    else
                    {
                        x += dx * pixel_count;
                    }
                }
            }
        }
        else // RLE
        {
            u32 pixel_index = ShiftRegisterGetBits(bpp, data_end);
            if (pixel_index == SHIFTREG_EOF)
            {
                m_state.PROCADR.value = data_end;
                return;
            }

            u8 pen = m_state.pen_map[pixel_index & 0x0F];

            while (count--)
            {
                AddPackedPixelTicks(charge_timing && render);

                h_accum += (u32)hsiz;
                s32 pixel_count = (s32)(h_accum >> 8);
                h_accum &= 0xFF;

                if (charge_timing && render && pixel_count > 1)
                    AddSpriteCycles((u32)(pixel_count - 1) << 1);

                if (pixel_count > 0)
                {
                    if (render)
                    {
                        for (s32 p = 0; p < pixel_count; ++p)
                        {
                            DrawPixel(x, y, pen, type, collide, collision_id, false, 0);
                            x += dx;
                        }

                        if ((dx > 0 && x >= GLYNX_SCREEN_WIDTH) || (dx < 0 && x < 0))
                            render = false;
                    }
                    else
                    {
                        x += dx * pixel_count;
                    }
                }
            }
        }
    }

    if (charge_timing && !render)
    {
        m_state.sprite_cycles -= k_suzy_fast_packed_clip_overlap_ticks;
        m_sprite_total_cycles -= k_suzy_fast_packed_clip_overlap_ticks;
    }

    m_state.PROCADR.value = data_end;
}

INLINE void Suzy::DrawPixel(s32 x, s32 y, u8 pen, int type, bool collide, u8 collision_id, bool pipeline_timing, int literal_bpp)
{
    if ((u32)x >= (u32)GLYNX_SCREEN_WIDTH)
        return;
    if ((u32)y >= (u32)GLYNX_SCREEN_HEIGHT)
        return;

#if !defined(GLYNX_DISABLE_DISASSEMBLER)
    if (unlikely(m_sprite_bounding_box_active))
    {
        m_sprite_bounding_box_valid = true;
        m_sprite_bounding_box_min_x = MIN(m_sprite_bounding_box_min_x, x);
        m_sprite_bounding_box_min_y = MIN(m_sprite_bounding_box_min_y, y);
        m_sprite_bounding_box_max_x = MAX(m_sprite_bounding_box_max_x, x);
        m_sprite_bounding_box_max_y = MAX(m_sprite_bounding_box_max_y, y);
    }
#endif

    m_state.everon = true;
    bool transparent = false;
    bool non_collidable = false;

    switch (type & 0x07)
    {
        case 0: // BACKGROUND
        case 1: // BACKGROUND NON-COLLIDING
            transparent = false;
            non_collidable = true;
            break;
        case 2: // BOUNDARY-SHADOW
            transparent = (pen == 0x00) || (pen == 0x0F);
            non_collidable = (pen == 0x00) || (pen == 0x0E);
            break;
        case 3: // BOUNDARY
            transparent = (pen == 0x00) || (pen == 0x0F);
            non_collidable = (pen == 0x00);
            break;
        case 4: // NORMAL
            transparent = (pen == 0x00);
            non_collidable = transparent;
            break;
        case 5: // NON-COLLIDABLE
            transparent = (pen == 0x00);
            non_collidable = true;
            break;
        case 6: // XOR
        case 7: // SHADOW
            transparent = (pen == 0x00);
            non_collidable = (pen == 0x00) || (pen == 0x0E);
            break;
        default:
            // should not happen
            transparent = true;
            non_collidable = true;
            break;
    }

    if (pipeline_timing)
    {
        bool collision_read = collide && type != 1 && type != 5;
        bool collision_write = collision_read && (type == 0 ? pen != 0x0E : !non_collidable);
        AddPipelinePixel(x, transparent, collision_write ? 2 : (collision_read ? 1 : 0));
    }

    if (transparent && non_collidable)
        return;

    u16 pixel_offset = (u16)(y * (GLYNX_SCREEN_WIDTH / 2)) + (u16)(x >> 1);
    bool is_left = ((x & 1) == 0);

    if (collide)
    {
        if (type == 0) // BACKGROUND
        {
            u32 burst_bit = 1u << (x >> 3);

            if (pen == 0x0E)
            {
                if (!pipeline_timing && (m_state.row_collision_read_burst_mask & burst_bit) == 0)
                {
                    m_state.row_collision_read_burst_mask |= burst_bit;
                    u32 ticks = (m_state.row_collision_burst_mask & burst_bit) != 0 ?
                            k_suzy_collision_merge_burst_ticks : k_suzy_collision_clear_burst_ticks;

                    if (literal_bpp == 0)
                        AddSpriteCycles(k_suzy_collision_merge_burst_ticks >> 1);
                    else
                        AddSpriteCycles(ticks);
                }
            }
            else
            {
                if (!pipeline_timing && (m_state.row_collision_burst_mask & burst_bit) == 0)
                {
                    m_state.row_collision_burst_mask |= burst_bit;
                    u32 ticks = (m_state.row_collision_read_burst_mask & burst_bit) != 0 ?
                            k_suzy_collision_merge_burst_ticks : k_suzy_collision_clear_burst_ticks;

                    if (literal_bpp == 0)
                        AddSpriteCycles(k_suzy_collision_merge_burst_ticks >> 1);
                    else
                        AddSpriteCycles(ticks);
                }

                u16 coll_addr = m_state.COLLBAS.value + pixel_offset;
                u8 back = RamRead(coll_addr);

                if (is_left)
                    back = (u8)((back & 0x0F) | (collision_id << 4));
                else
                    back = (u8)((back & 0xF0) | (collision_id & 0x0F));

                RamWrite(coll_addr, back);
            }
        }
        else if (non_collidable && pen == 0x0E && (type == 2 || type == 6 || type == 7))
        {
            u32 burst_bit = 1u << (x >> 3);

            if (!pipeline_timing &&
                ((m_state.row_collision_burst_mask | m_state.row_collision_read_burst_mask) & burst_bit) == 0)
            {
                m_state.row_collision_read_burst_mask |= burst_bit;
                if (literal_bpp == 0)
                    AddSpriteCycles(k_suzy_collision_clear_burst_ticks >> 1);
                else
                    AddSpriteCycles(k_suzy_collision_clear_burst_ticks);
            }
        }
        else if (!non_collidable)
        {
            u32 burst_bit = 1u << (x >> 3);

            if (!pipeline_timing && (m_state.row_collision_burst_mask & burst_bit) == 0)
            {
                m_state.row_collision_burst_mask |= burst_bit;
                u32 ticks = (m_state.row_collision_read_burst_mask & burst_bit) != 0 ?
                    k_suzy_collision_merge_burst_ticks : k_suzy_collision_detect_burst_ticks;

                if (literal_bpp == 0)
                    AddSpriteCycles((x & 0x08) != 0 ? ticks : ticks >> 1);
                else
                    AddSpriteCycles(ticks);
            }

            u16 coll_addr = m_state.COLLBAS.value + pixel_offset;
            u8 back = RamRead(coll_addr);
            u8 back_nib = is_left ? (back >> 4) : (back & 0x0F);

            if (back_nib > m_state.fred)
                m_state.fred = back_nib;

            if (is_left)
                back = (u8)((back & 0x0F) | (collision_id << 4));
            else
                back = (u8)((back & 0xF0) | (collision_id & 0x0F));

            RamWrite(coll_addr, back);
        }
    }

    if (!transparent)
    {
        u16 video_addr = m_state.VIDBAS.value + pixel_offset;
        u8 video_byte = RamRead(video_addr);
        bool is_xor = ((type & 0x07) == 6);
        u8 new_nib = pen;

        if (unlikely(is_xor))
        {
            if (is_left)
            {
                new_nib ^= (u8)((video_byte >> 4) & 0x0F);
                video_byte = (u8)((video_byte & 0x0F) | ((new_nib & 0x0F) << 4));
                if (!pipeline_timing && literal_bpp == 0)
                    AddSpriteCycles(k_suzy_rmw_ticks);
            }
            else
            {
                new_nib ^= (u8)(video_byte & 0x0F);
                video_byte = (u8)((video_byte & 0xF0) | (new_nib & 0x0F));
            }
        }
        else
        {
            if (is_left)
                video_byte = (u8)((video_byte & 0x0F) | ((new_nib & 0x0F) << 4));
            else
                video_byte = (u8)((video_byte & 0xF0) | (new_nib & 0x0F));
        }

        RamWrite(video_addr, video_byte);
    }
}

INLINE u8 Suzy::RamRead(u16 address)
{
    return m_ram[address];
}

INLINE u16 Suzy::RamReadWord(u16 address)
{
    return (u16)(m_ram[address] | (m_ram[(u16)(address + 1)] << 8));
}

INLINE void Suzy::RamWrite(u16 address, u8 value)
{
    m_ram[address] = value;
}

INLINE void Suzy::ShiftRegisterReset(u16 address)
{
    m_state.shift_register_address = address;
    m_state.PROCADR.value = address;
    m_state.shift_register_current = RamRead(address);
    m_state.shift_register_bit = 7;
}

INLINE u32 Suzy::ShiftRegisterGetBits(int n, u16 stop_addr)
{
    if (m_state.shift_register_address == stop_addr)
        return SHIFTREG_EOF;

    int bits_in_current_byte = (m_state.shift_register_bit + 1);
    u16 bytes_remaining_after_current = (u16)((stop_addr - 1) - m_state.shift_register_address);
    int remaining_bits = bits_in_current_byte + (int)bytes_remaining_after_current * 8;

    // Hardware quirk: refuse when exactly equal, dropping the last bit
    if (n >= remaining_bits)
        return SHIFTREG_EOF;

    u32 mask = (1u << n) - 1;

    if (n <= bits_in_current_byte)
    {
        u32 value = ((u32)m_state.shift_register_current >> (bits_in_current_byte - n)) & mask;
        m_state.shift_register_bit -= n;
        return value;
    }

    int bits_from_next_byte = n - bits_in_current_byte;
    u32 window = (u32)m_state.shift_register_current << 8;

    m_state.shift_register_address++;
    m_state.PROCADR.value = m_state.shift_register_address;
    m_state.shift_register_current = RamRead(m_state.shift_register_address);
    m_state.shift_register_bit = 7 - bits_from_next_byte;

    window |= m_state.shift_register_current;
    return (window >> (8 - bits_from_next_byte)) & mask;
}

INLINE void Suzy::UpdateMath(u32 cycles)
{
    if (m_state.math_cycles > 0)
    {
        if (m_state.math_cycles > cycles)
        {
            m_state.math_cycles -= cycles;
        }
        else
        {
            DebugSuzy("Math operation completed");
            m_state.math_cycles = 0;
            m_state.sprsys_mathbusy = false;
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
            TraceMathCompletionEvent();
#endif
#if !defined(GLYNX_DISABLE_DISASSEMBLER)
            ResetTraceMathEventPairing();
#endif
        }
    }
}

INLINE bool Suzy::MathIsNegative(u16 value)
{
    if (value == 0)
        return true;
    if (value == 0x8000)
        return false;
    return (value & 0x8000) != 0;
}

#endif /* SUZY_INLINE_H */
