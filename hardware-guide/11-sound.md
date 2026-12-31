# 11. Sound

A steady tone needs two things. Something must decide **when** to change the voltage at the speaker, and something must decide **what value** to use next. Mikey keeps these decisions separate. A counter supplies regularly spaced pulses. A small memory circuit generates a sequence of bits, one per pulse. Each bit chooses one of two signed values, or tells Mikey which way to move the previous value.

Changing just the spacing of the pulses speeds up or slows down the pattern. Changing just the pattern can turn a clear tone into a rough buzz or a hiss. Once set up, all four sound channels can do this while the CPU works on something else.

## From a clock to a voltage

Follow one channel from left to right. A counter receives clocks from a divider or another counter. When it tries to count down past zero, it produces a **borrow**. Each borrow advances a **shift register**, a row of twelve one-bit storage cells. The starting pattern in those cells is called the **seed**.

On each step the stored bits move one place along the row. A logic gate combines selected bits from the old pattern to supply the new bit at the entrance. That same bit chooses the sign of the volume. The channel can use this signed value directly as its new output, or add it to the previous output. This second operation is called **integration**.

A register holds its value until something changes it. Between borrows, the output therefore stays at one level. The CPU can also write that level directly. Both ways of making sound use the same path from the output register to the mixer.

The mixer combines the channel levels. Mikey represents the result with pulses whose widths vary with the signal. This is **pulse-width modulation**. If a pulse stays high for half of each cycle, its average voltage lies halfway between the low and high levels. Making it wider raises the average. A low-pass filter smooths the pulses so the amplifier receives mainly their changing average. The volume wheel controls the listening level, down to silence.

## Eight registers per channel

The channel number runs from 0 to 3. Add eight bytes to move from a register in one channel to the same register in the next. All eight registers can be read and written. The counter, shifter, output and status can change while the CPU is reading them.

| Register | Channel 0 | Channel 1 | Channel 2 | Channel 3 | Contents |
|---|---|---|---|---|---|
| `VOL` | `$FD20` | `$FD28` | `$FD30` | `$FD38` | Signed volume or step size, bits 7–0 |
| `SHFTFB` | `$FD21` | `$FD29` | `$FD31` | `$FD39` | Eight feedback switches |
| `OUTVAL` | `$FD22` | `$FD2A` | `$FD32` | `$FD3A` | Signed output level, bits 7–0 |
| `L8SHFT` | `$FD23` | `$FD2B` | `$FD33` | `$FD3B` | Shift register bits 7–0 |
| `TBACK` | `$FD24` | `$FD2C` | `$FD34` | `$FD3C` | Unsigned reload value, bits 7–0 |
| `CTL` | `$FD25` | `$FD2D` | `$FD35` | `$FD3D` | Clock, mode and ninth feedback switch |
| `COUNT` | `$FD26` | `$FD2E` | `$FD36` | `$FD3E` | Unsigned live count, bits 7–0 |
| `MISC` | `$FD27` | `$FD2F` | `$FD37` | `$FD3F` | Shift register bits 11–8 and counter status |

For example, `AUD2OUTVAL` is the output of channel 2 at `$FD32`. The timer names `BKUP`, `CTLA`, `CNT` and `CTLB` also occur for the last four registers. The upper half of the audio `CTLB` byte stores part of the waveform, so clearing this byte has a larger effect than clearing the status of an ordinary timer.

The channels start with counting off and zero output. To take over a channel that has already been used, set its state explicitly. Stopping its counter leaves the old output in place.

## Choosing the clock

| `CTL` bit | Mask | Effect |
|---|---|---|
| 7 | `$80` | Include shift register bit 7 in the feedback calculation. Audio channels have no interrupt enable here. |
| 6 | `$40` | Clear `DONE`. Holding the bit high keeps clearing `DONE` as the channel runs. |
| 5 | `$20` | Set for integration. Clear for direct selection of the positive or negative volume. |
| 4 | `$10` | Set to reload on each borrow. Clear for one shot. |
| 3 | `$08` | Enable counting from the selected clock. |
| 2–0 | `$07` | Select one clock from the table below. |

| Selector | Time between input clocks | Input rate |
|---|---|---|
| 0 | 1 µs | 1 MHz |
| 1 | 2 µs | 500 kHz |
| 2 | 4 µs | 250 kHz |
| 3 | 8 µs | 125 kHz |
| 4 | 16 µs | 62.5 kHz |
| 5 | 32 µs | 31.25 kHz |
| 6 | 64 µs | 15.625 kHz |
| 7 | One borrow from the linked predecessor | Set by the predecessor |

The prescalers run continuously. Enabling a channel lets it take the next edge of the selected clock. If a clock from selectors 1 through 6 is in the high first half of its period at that moment, the channel also counts at once. The time from the enable write to the next edge depends on the phase of the divider. The spacing of subsequent edges is fixed.

Each accepted clock does one of two things.

- If `COUNT` is positive, Mikey subtracts one. A change from 1 to 0 leaves the waveform alone.
- If `COUNT` is already zero, Mikey produces a borrow, sets `DONE`, advances the waveform once and passes a clock to the next unit. With reload enabled, it copies `TBACK` into `COUNT`. Otherwise the count stays at zero.

For a reloading channel the interval between waveform steps is

```text
step interval = (TBACK + 1) × input clock period
step rate     = input clock rate / (TBACK + 1)
```

With a backup of 3, successive counts after a reload are 3, 2, 1, 0, then 3 again. Four input clocks separate the borrows. A backup of zero gives one step per input clock. At the other extreme, a backup of 255 and a 64 µs clock give 16.384 ms between steps.

The first interval depends on `COUNT`, which is independent of `TBACK`. Load both at startup for a regular first interval. To change speed without cutting the current interval short, change only `TBACK`. To place the next borrow on the next accepted clock, write zero to `COUNT`.

### One shot and DONE

In one-shot mode the channel advances the waveform **once** at the end of the count. It then ignores further ordinary clocks while `DONE` is set. The output holds that last value. A one-shot borrow does not play an entire cycle or automatically return the output to zero.

Changing `COUNT` alone cannot restart a completed one shot. Stop counting, clear `DONE`, load the new count and start again. Clearing `DONE` while the channel is still enabled at zero allows another borrow on the next clock. Leaving `CTL` bit 6 high can produce a borrow on every clock in this state. To clear `DONE` without changing the shift register, write the desired control byte with bit 6 set and then write it again with bit 6 clear.

In reload mode `DONE` records that at least one borrow has occurred since the last clear. It does not count borrows or stop the channel. To arrange an interrupt at a related rate, use an ordinary timer in the link chain.

### Linking the channels

The links form a ring with the odd-numbered timers.

```text
Timer 1 → Timer 3 → Timer 5 → Timer 7 → Audio 0 → Audio 1 → Audio 2 → Audio 3
   ↑                                                                    │
   └────────────────────────────────────────────────────────────────────┘
```

Selector 7 makes a unit listen to its predecessor, with Audio 3 feeding Timer 1. The source can run on a regular divider. The destination must be enabled and set to linked mode. Selecting linked mode throughout a stationary ring gives it no initial clock.

For example, run Timer 7 on a 4 µs clock with a backup of 24. It borrows every 100 µs. Set Audio 0 to linked reload mode with `CTL = $1F` and a backup of 4. It advances every fifth timer borrow, or every 500 µs. Give Audio 1 the same control and a backup of 1. It advances every 1 ms. The two audio channels need not have the same waveform. A channel at zero volume can still supply a clock.

Initialize the receiving stages first and start the clock source last. Each linked stage handles its input in its own time slot, one extra 16-tick cycle after the slot first comes up. Timers occupy slots 0 through 7 of the cycle and audio channels occupy slots 8, 10, 12 and 14. The product of the division factors gives the steady interval, while slot order determines when the changes become visible.

CPU access to a channel's eight registers also waits for its slot, adding up to 15 master ticks. Two reads of different parts of a running shifter can therefore describe different moments.

## Reading status and supplying a clock by hand

| `MISC` bit | Read | Write |
|---|---|---|
| 7–4 | Shifter bits 11–8, in order | Replace those four bits |
| 3 | `DONE` | Set or clear `DONE` |
| 2 | Last clock indication | No stored value |
| 1 | Borrow in | A change from clear to set supplies one clock |
| 0 | Borrow out | No stored value |

Bit 2 is the current level of the selected clock, high in the first half of each period. It does not indicate a borrow. The borrow indications in bits 1 and 0 are brief and can disappear at the channel's next slot. Poll `DONE` when the event must remain visible.

A write to `MISC` can clock the counter even with automatic counting off. Suppose bit 1 is clear and the count is `$40`. Write `$0A`. Bit 1 supplies a clock, reducing the count to `$3F`. Bit 3 sets `DONE`. Reading back the byte gives `$08`. The clock bit does not stay set.

If the count was zero, the injected clock can cause a real borrow, including a waveform step and a clock to the successor. The clock acts first. The write then installs bits 7–3 of the supplied byte, replacing even the high shifter bits and `DONE` produced by that step. This makes an unplanned read-modify-write especially troublesome. To load a seed, write the desired upper nibble with the lower four bits clear.

## Building the bit pattern

Number the twelve cells from 0 to 11. At each step, the old bit in position 0 moves to position 1, position 1 moves to position 2, and so on. The old bit in position 11 falls off the end. The important question is what enters position 0.

Mikey takes copies of selected old bits, called **taps**, and combines them with exclusive OR. Exclusive OR gives 1 when an odd number of the selected bits are 1. Mikey inverts that result. An even number of ones therefore supplies a new **1**, and an odd number supplies a new **0**. The new bit enters position 0 and also controls this step's sound output.

This circuit is often called a linear feedback shift register, or LFSR. The inversion matters. An all-zero seed produces a 1 on the first step.

![The channel timer advances a shifter with inverted exclusive-OR feedback. The new bit controls the volume sign.](figures/audio.svg)

*Figure 11.1. The direct path through one channel. In integration mode the signed contribution is added to the previous output.*

| Feedback switch | `SHFTFB` bit 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | `CTL` bit 7 |
|---|---|---|---|---|---|---|---|---|---|
| Shifter bit selected | 0 | 1 | 2 | 3 | 4 | 5 | 10 | 11 | 7 |

Shifter bits 6, 8 and 9 still store and move data. There is no switch to take feedback directly from them. In particular, setting `SHFTFB` bit 7 selects shifter bit **11**. To select shifter bit **7**, use `CTL` bit 7.

To load a 12-bit seed, stop the channel and split the number between two bytes. For `$AB3`, write `$B3` to `L8SHFT` and `$A0` to `MISC`. To reconstruct the number from a stopped channel, take the upper nibble of `MISC`, shift it left four more places and combine it with `L8SHFT`.

### A six-step waveform

Select only shifter bit 2 with `SHFTFB = $04` and `CTL` bit 7 clear. Start at `$000`. Each new bit is the inverse of the bit that entered three steps earlier. The low three cells determine everything that follows.

| Step | Old low three bits | Old bit 2 | New bit | New low three bits |
|---|---|---|---|---|
| 1 | `000` | 0 | 1 | `001` |
| 2 | `001` | 0 | 1 | `011` |
| 3 | `011` | 0 | 1 | `111` |
| 4 | `111` | 1 | 0 | `110` |
| 5 | `110` | 1 | 0 | `100` |
| 6 | `100` | 1 | 0 | `000` |

The output repeats `111000` immediately. Older bits still travel through the unused upper cells. The complete 12-bit register need not return to its initial value for the sound to repeat.

The seed can change the period. Start the same circuit with low bits `010`. The first step makes `101`, and the next makes `010` again. The bit pattern now repeats every two steps. The counter has the same speed, yet the tone is three times as high.

### Long sequences and constant outputs

With `SHFTFB = $A9` and `CTL` bit 7 clear, the taps are 11, 5, 3 and 0. Starting at `$000`, the first twelve bits are `101001011101`. The state returns to zero after 4,095 steps. This long, precisely repeating pattern can sound like noise. At 10,000 steps per second the full pattern takes 409.5 ms.

There are 4,096 possible 12-bit states. With these four taps, `$FFF` is a fixed point. Four ones give a new 1 and the register stays full. The other 4,095 states form the long cycle. Other tap choices can have several shorter cycles. With no taps at all the incoming bit is always 1, regardless of the seed.

A constant bit produces a constant output in ordinary mode. In integrate mode it can drive the output steadily to a limit. A working counter and a changing `DONE` flag do not guarantee an audible tone.

## Turning each bit into a level

Both `VOL` and `OUTVAL` use eight-bit two's complement. The values `$00`, `$7F`, `$80` and `$FF` mean 0, 127, −128 and −1. A negative volume reverses the direction of each step.

| Incoming bit | Signed contribution |
|---|---|
| 1 | `VOL` |
| 0 | The negative of `VOL` |

With integration clear, the contribution becomes the new output. With integration set, Mikey adds the contribution to the old output. In either case it limits the final result to the range −128 through 127. This is **saturation**. At the upper limit another positive step leaves the output at 127. The next negative step immediately brings it back down.

![The repeated pattern 111000 holds the positive and negative levels for three steps each.](figures/tone.svg)

*Figure 11.2. Direct mode with positive volume V. Each step lasts one borrow interval.*

For example, start at zero with `VOL = 9` and use the six-step sequence above.

| Incoming bit | 1 | 1 | 1 | 0 | 0 | 0 |
|---|---|---|---|---|---|---|
| Ordinary output | 9 | 9 | 9 | −9 | −9 | −9 |
| Integrated output | 9 | 18 | 27 | 18 | 9 | 0 |

Integration makes a staircase that rises and falls. With a larger step it can flatten at the top or bottom. Starting at 120 and adding 20 gives 127. Subtracting 20 then gives 107. The excess 13 was lost. Even in ordinary mode there is one asymmetric case. Negating a volume of −128 gives +128, which must be limited to +127.

Writing `VOL` changes the next step. Writing `OUTVAL` changes the level immediately and supplies a new starting point for integration. With `VOL = 0`, ordinary mode sets the output to zero at the next borrow. Integration adds zero and preserves the previous level. In both modes the shifter and link continue to run.

## Setting up a 1 kHz tone

A complete cycle of `111000` takes six waveform steps, so a 1 kHz tone would need 6,000 steps per second. A 1 µs clock would need a divisor of 166.67. The nearest integer is 167. Subtract one to obtain a backup of 166, or `$A6`.

Make these writes in order. The example assumes channel 0 is routed to the output.

| Address | Value | Reason |
|---|---|---|
| `$FD25` | `$00` | Stop the channel and disconnect tap 7. |
| `$FD22` | `$00` | Begin at zero output. |
| `$FD20` | `$30` | Select a magnitude of 48. |
| `$FD21` | `$04` | Use only tap 2. |
| `$FD23` | `$00` | Clear the low eight shifter bits. |
| `$FD27` | `$00` | Clear the upper four shifter bits and `DONE`. |
| `$FD24` | `$A6` | Set the recurring interval. |
| `$FD26` | `$A6` | Give the first interval the same count. |
| `$FD25` | `$18` | Enable counting and reload on the 1 µs clock. |

The output stays at zero until the first borrow. It then stays at +48 for 501 µs and at −48 for 501 µs. The full period is 1,002 µs and the frequency is about 998 Hz. The general relationship for a repeating ordinary waveform is

```text
frequency = input clock rate / ((TBACK + 1) × steps per repeat)
```

To hear the integrated shape from a known starting point, repeat the setup with `$10` for the volume and `$38` for the final control byte. The peak is now 48 after three positive steps. Simply switching modes on a running channel would begin with whatever level, count and shifter state happened to be present.

For a smooth change of speed, leave the shifter running and adjust the backup. Changing the feedback switches also preserves the shifter, so the very next step starts a new pattern from the old state. To restart the same sound predictably, restore the seed, output and count together while stopped.

## Playing stored samples

A digital recording consists of a succession of numbers representing the level at equally spaced instants. This is **pulse-code modulation**, or PCM. Stop a channel's counter and write successive signed bytes to `OUTVAL`. The output holds each byte until the next write. `VOL` has no part in these writes. Leaving the counter running allows a borrow to overwrite a sample.

For 8,000 samples per second, arrange a timer event every 125 µs. A 1 µs clock with backup and initial count 124 gives this interval. At each event, copy one byte from RAM to `$FD22`. Eight thousand bytes give one second of sound. If the stored samples use unsigned values centered at 128, invert bit 7 of each byte to put the center at zero. For example, `$00`, `$80` and `$FF` become `$80`, `$00` and `$7F`. Finish at zero to avoid leaving a large level change for the next sound.

The timer can interrupt the CPU, but the CPU must still fetch and write each byte. Delays in serving the interrupt change the time for which the previous level is held. The same issue arises when several channels need samples at once.

## Mixing and stereo

Lynx I combines the channels into one signal. Both sides of the headphone jack carry that mix. Lynx II provides separate paths to the left and right sides of the headphones. A channel has one waveform and two independent gains. Moving a sound across the stereo field leaves its frequency and waveform state intact.

| Lynx II register | Address | Function |
|---|---|---|
| `ATTEN_A` | `$FD40` | Channel 0 gain codes |
| `ATTEN_B` | `$FD41` | Channel 1 gain codes |
| `ATTEN_C` | `$FD42` | Channel 2 gain codes |
| `ATTEN_D` | `$FD43` | Channel 3 gain codes |
| `MPAN` | `$FD44` | Choose which paths use the gain codes |
| `MSTEREO` | `$FD50` | Disconnect selected paths |

These registers read and write on Lynx II. The interval `$FD45` through `$FD4F` contains no additional gain controls. On Lynx I the stereo registers ignore writes and read as `$FD`.

Each `ATTEN` register holds the left gain in bits 7–4 and the right gain in bits 3–0. Each four-bit code runs from 0 for silence to 15 for full level. Both control registers use the same bit positions.

| Bit | 7 | 6 | 5 | 4 | 3 | 2 | 1 | 0 |
|---|---|---|---|---|---|---|---|---|
| Side | Left | Left | Left | Left | Right | Right | Right | Right |
| Channel | 3 | 2 | 1 | 0 | 3 | 2 | 1 | 0 |

For each side of each channel, apply the following rules in order.

1. If its `MSTEREO` bit is 1, the path is silent.
2. Otherwise, if its `MPAN` bit is 0, the path is at full level.
3. Otherwise, the gain is the corresponding four-bit code divided by 15.

At reset the control bytes and gain codes are zero. With attenuation bypassed and all paths connected, all four channels reach both sides at full level. Writing just an `ATTEN` byte on a freshly started machine has no audible effect.

For example, put `$F5` in `$FD42` and `$44` in `MPAN`, with `MSTEREO = $00`. Channel 2 now reaches the left side at full level and the right at one third. An output of −60 contributes −60 on the left and −20 on the right. Setting `MSTEREO` bit 2 disconnects only the right path. Clearing it restores the one-third gain. Preserve the other bits of these shared controls when changing a single channel.

## The analog output

The digital sum passes through the pulse-width converter and an analog low-pass filter. The original output circuit uses a single resistance-capacitance stage with a corner frequency around 4 kHz. At the corner, a sinusoidal signal has fallen to about 71 percent of its low-frequency amplitude. Higher frequencies fall progressively. A square wave loses much of the high-frequency content that makes its corners sharp. The original Lynx I amplifier drives an 8 Ω speaker. Chapter 14 follows the different Lynx II output stages.

The pulse-width converter has a small irregularity in the low four bits. As the low nibble passes from 8 to 9, an error in the treatment of its top bit can disturb a single converter clock by up to one sixteenth of full scale. This is downstream of `OUTVAL`. The digital value read by the CPU still follows the arithmetic described above.

---

[← Collisions and special pens](10-collisions.md) · [Contents](README.md) · [The serial port and ComLynx →](12-serial.md)
