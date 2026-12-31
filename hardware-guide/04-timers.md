# 4. Counting time and requesting service

Suppose a program must change a sound every millisecond. A delay loop would hold the CPU busy, and its duration would change with memory traffic. A timer can keep time while the CPU does something else. At the end of each interval it can ask for service, clock another timer or cause a hardware action directly.

## Count through zero

Each of Mikey's eight timers has an eight-bit down counter, `CNT`, and an eight-bit backup register, `BKUP`. A selected source supplies input clocks. An input clock subtracts one from a positive count. When the count is already zero, the next input clock causes a **borrow**. The timer has finished one interval.

Two modes determine what happens next. A **one-shot** leaves the count at zero and stops counting. A **reloading timer** copies its backup value into the counter on that same borrow and carries on. Both set a status bit called `DONE`.

![With count and backup both 2, the successive states are 2, 1, 0, 2, 1, 0, 2. A borrow occurs on the third and sixth inputs. A one-shot stays at zero after the first borrow.](figures/borrow.svg)

*Figure 4.1. Values in the boxes apply after the indicated edge. The borrow markers identify events. Their drawn width has no timing significance.*

A backup of 2 gives **three** input periods between borrows. A backup of zero gives one. Writing a new backup changes the value loaded on the next reload. It leaves the running count alone. You can therefore choose an initial delay independently of the repeating interval. With a 4 µs input, set `CNT = 4` and `BKUP = 249`. The first borrow takes five input edges. Each later borrow comes exactly 1 ms after the preceding one.

## The clock selector

Mikey divides the master clock down to several slower clocks. This divider, the **prescaler**, runs continuously. Selecting a source connects the timer to an existing clock. It does not start a fresh period. An eighth setting connects the timer to the borrow output of another counter. This is called **linking**.

| Selector | Ticks per input | Input period | Longest interval between reloads |
|---:|---:|---:|---:|
| 0 | 16 | 1 µs | 256 µs |
| 1 | 32 | 2 µs | 512 µs |
| 2 | 64 | 4 µs | 1.024 ms |
| 3 | 128 | 8 µs | 2.048 ms |
| 4 | 256 | 16 µs | 4.096 ms |
| 5 | 512 | 32 µs | 8.192 ms |
| 6 | 1,024 | 64 µs | 16.384 ms |
| 7 | — | One incoming link event | Depends on the preceding counter |

For selectors 0 through 6, the repeating interval in microseconds is `(BKUP + 1) × 2^selector`. The first interval has a phase uncertainty of one input period, because the enabling write can fall anywhere in the period.

Enabling can also supply a clock by itself. The counter responds when its clock input rises, and each source is high during the first half of its period. If you turn counting on during that half, the timer counts at once. This applies to selectors 1 through 6. With a starting count of 4 and a 4 µs input, the first borrow therefore comes about 14–18 µs after enabling.

Rewriting the count also leaves the source phase intact. If two timers use the same slow source and both start in the low half of the same period, their first decrements can occur together even if the enabling instructions were several microseconds apart. Changing the selector picks up the phase of the new source.

## Four bytes per timer

Timer number `n` starts at `$FD00 + 4 × n`. All four registers support reads and writes. The two control bytes separate the choice of operating mode from the state of the most recent count.

| Offset | Name | Read | Write |
|---:|---|---|---|
| 0 | `BKUP` | Reload value | Set future reload value |
| 1 | `CTLA` | Control settings | Select source, mode and interrupt behavior |
| 2 | `CNT` | Current value | Replace the count immediately |
| 3 | `CTLB` | Completion and clock state | Set or clear completion, optionally supply an input |

### Control A

| Bit | Mask | Effect of writing one |
|---:|---|---|
| 7 | `$80` | Enable interrupt requests on borrow, except on Timer 4 |
| 6 | `$40` | Clear `DONE` and keep clearing it as the timer runs |
| 5 | `$20` | Legacy magnetic input mode on odd timers. Leave clear for normal counting |
| 4 | `$10` | Reload on borrow. Zero selects one-shot operation |
| 3 | `$08` | Accept clocks from the selected source |
| 2–0 | `$07` | Three-bit clock selector from the table above |

### Control B

| Bit | Mask | Meaning |
|---:|---|---|
| 7–4 | `$F0` | Reserved on ordinary timers. Write zero |
| 3 | `$08` | `DONE` records a completed interval. Software can also write it |
| 2 | `$04` | Last clock state. High in the first half of each period of the selected source |
| 1 | `$02` | Borrow in. A high bit can indicate an incoming count event |
| 0 | `$01` | Borrow out. A terminal event has occurred |

The two low bits are transient. A later read can miss them. For a persistent indication use `DONE` or an interrupt pending bit. Bit 2 follows the prescaler, so its value depends on when you read it. It says nothing about a borrow. This level is inferred from the behavior of the counters.

A write with bit 1 high when that bit was low supplies a count event, even with ordinary counting disabled. For example, stop the timer, clear `CTLB`, load `CNT = $80` and write `$0A` to `CTLB`. The count becomes `$7F` and the stored completion bit reads as `$08`. The write supplied one decrement and set `DONE`. The input bit does not stay set. A software clock at zero can produce borrow side effects. The clock acts first and the value written in bit 3 then determines the stored `DONE` state. Avoid a read-modify-write instruction on this byte. To clear completion alone, write a whole zero byte.

### The two ways to get a one-shot wrong

If `DONE` is already set, a one-shot ignores its ordinary input clocks. Loading a new count and turning counting back on can leave a perfectly good value frozen in `CNT`. Stop the timer, clear `CTLB`, load the new count and enable counting last.

The opposite problem occurs if you leave bit 6 of `CTLA` high. Its clear action repeats. A one-shot that has reached zero can attempt a new borrow on every clock. Even a single clear of `DONE` while the one-shot remains enabled at zero arms another borrow. Stop it first. A reloading timer, by contrast, continues counting with `DONE` set. Its second borrow need not change that bit at all.

## The wiring between counters

The sound channels each contain a timer of their own. Call them A0 through A3 here. They participate in the same fixed link network as the general timers T0 through T7. Each receiving stage chooses whether to listen to its link. A stage using a direct clock can still send borrows to the next stage.

![T0 feeds T2 then T4. T6 stands alone. T1, T3, T5, T7, A0, A1, A2 and A3 form a ring in that order.](figures/links.svg)

*Figure 4.2. Each arrow is a possible count input. Set the destination selector to 7 to use it. A ring of counters all waiting for another counter needs an initial event.*

| Timer | Register range | Input at selector 7 | Usual job |
|---|---|---|---|
| 0 | `$FD00–$FD03` | None | Start each display line |
| 1 | `$FD04–$FD07` | Audio 3 | General timing |
| 2 | `$FD08–$FD0B` | Timer 0 | Count lines in a frame |
| 3 | `$FD0C–$FD0F` | Timer 1 | General timing |
| 4 | `$FD10–$FD13` | Timer 2 | Supply the serial bit clock divider |
| 5 | `$FD14–$FD17` | Timer 3 | General timing |
| 6 | `$FD18–$FD1B` | None | Independent timing |
| 7 | `$FD1C–$FD1F` | Timer 5 | General timing or input to Audio 0 |

Timer 4 normally uses its own direct source for communications. The link from Timer 2 is available if deliberately selected. Timers 0 and 6 have no predecessor. Selector 7 cannot give them a periodic input by itself.

Two reloading stages multiply their division ratios. Load Timer 1 and Timer 3 with `$FF` in both counter and backup. Start Timer 3 with `CTLA = $1F` to wait for borrows, then Timer 1 with `$18` to count microseconds. The low byte expires every 256 µs and the high byte every 65.536 ms. Start downstream stages first so they see the first borrow.

A counter that starts at `$FFFF` and falls past `$0000` returns to `$FFFF`. The calculation below uses **modulo** arithmetic, keeping only the remainder after division by 65,536. It cannot tell how many complete wraps have passed.

For a stopped measurement, disable counting at Timer 1, allow any last link to reach Timer 3 and read the two counts. If the combined value is `$FEFB`, elapsed input clocks modulo 65,536 equal `$FFFF − $FEFB = $0104`, or 260 µs worth of clocks. A pair of reads while running can straddle a borrow and assemble a value that never existed. Read high, low, high and retry if the high byte changed. This protects against a normal rollover between reads. For an exact endpoint, stop the source and account for the time taken by the stop instruction.

## Why the time of a register access matters

Mikey gives each timer and sound channel a recurring opportunity to access its state. Number the ticks of a 16-tick round from 0 to 15. Timer `n` uses slot `n`. Audio channels 0 through 3 use slots 8, 10, 12 and 14. An access arriving at phase 14 for Timer 3 waits through the wrap to phase 3, five extra ticks. Another access to that timer one full microsecond later sees the same phase.

![A 16-tick round with timer slots 0 through 7 and audio slots 8, 10, 12 and 14. From phase 14 to Timer 3 in the next round takes five ticks.](figures/slots.svg)

*Figure 4.3. The wait is the forward distance from the access phase to the target slot, modulo 16. It can range from zero to 15 ticks.*

For close timing calculations, separate three instants. The prescaler supplies an edge. A terminal count sends a link event. The linked destination consumes that event in its own service slot. A linked stage lets one more round pass before it acts. The slot of Timer 2 comes one tick after a borrow of Timer 0, and Timer 2 changes 16 ticks after that. Captures show this for Timers 0 and 2, and the other links are assumed to behave alike. Chaining preserves the long-term division ratio even though the stages do not all change at once.

One useful phase convention numbers a repeating group of 1,024 ticks so that slot numbers are the low four bits. The following table gives a relative schedule for the directly clocked sources. For example, 56 modulo 64 selects ticks 56, 120, 184 and so on. The origin is a choice of coordinates. Software cannot assume that the first instruction after reset begins at tick zero.

| Source period | Tick numbers of active edges |
|---:|---:|
| 1 µs | 1 modulo 16 |
| 2 µs | 17 modulo 32 |
| 4 µs | 56 modulo 64 |
| 8 µs | 120 modulo 128 |
| 16 µs | 120 modulo 256 |
| 32 µs | 376 modulo 512 |
| 64 µs | 897 modulo 1,024 |

For example, tick 120 clocks the 4, 8 and 16 µs sources together. All three are in slot 8. Changing a timer from one of those sources to another just before that instant can give a much shorter first interval than a fresh divider would suggest.

## From borrow to interrupt

There are three separate questions. Has the timer finished an interval? Does Mikey have a request pending? Will the CPU enter a handler? Each question has a different answer stored in a different place.

1. `CTLB.DONE` records a borrow even if the timer interrupt is disabled.
2. On a normal timer borrow, `CTLA` bit 7 enables the setting of a pending bit in Mikey. The enable also gates that bit on its way to the CPU. Disabling the source can hide an existing pending bit without erasing it.
3. An enabled pending request asserts the interrupt request line (IRQ). The CPU's interrupt disable flag `I` controls entry to the handler. Mikey can still wake the CPU while `I` is set.

Two register addresses read the same pending byte. Writing a one to **`INTRST` at `$FD80`** clears the corresponding pending bit. Writing a one to **`INTSET` at `$FD81`** sets it in software. Writing zeros leaves the corresponding bits alone. Neither operation clears a timer's `DONE` bit.

![An enabled timer borrow sets a pending bit. The enable gates that bit on its way to the CPU.](figures/irq.svg)

*Figure 4.4. A timer request can wake the CPU even when the I flag blocks entry to the handler. Timer 4 has separate wiring.*

| Bit | 7 | 6 | 5 | 4 | 3 | 2 | 1 | 0 |
|---|---|---|---|---|---|---|---|---|
| Request | T7 | T6 | T5 | Serial | T3 | T2 | T1 | T0 |

The serial port uses bit 4 for transmit and receive readiness. Timer 4 supplies timing but has no ordinary timer IRQ. If a selected serial condition is still true, clearing bit 4 can immediately set it again. Chapter 12 shows how to remove that condition.

A pending bit has room for a single fact. Two borrows before acknowledgment can look exactly like one. Read a snapshot, select the sources the handler owns and acknowledge those bits promptly. Writing back `$FF` can lose an event on a different source that arrived after the snapshot. A handler that wants to count every interval must finish or acknowledge quickly enough for the shortest period involved.

## A millisecond clock

Timer 6 is convenient because no other unit depends on its output. Assume the IRQ vector and handler are installed, and that setup takes place with CPU interrupts disabled. The following code stops Timer 6, clears both kinds of old state and loads 250 periods of 4 µs each.

```asm
    stz $FD19
    stz $FD1B
    lda #$40
    sta $FD80
    lda #$F9
    sta $FD18
    sta $FD1A
    lda #$9A
    sta $FD19
```

The final value combines `$80` for the interrupt, `$10` for reload, `$08` for counting and `$02` for the source. Enable CPU interrupts when the rest of the system is ready. With Timer 6 as the only interrupt source, the handler in Chapter 3 now counts milliseconds modulo 256 in `$25`. Initialize that byte to zero before starting.

For a single delayed request, change the final control byte to `$8A`. Repeating the initialization sequence then arms a new delay. For periodic polling without IRQ entry, keep `$9A` and the CPU interrupt mask set during the poll, read `$FD81` and acknowledge only bit 6. This still leaves a potential wake request in Mikey, which matters when the CPU lends the bus to Suzy.

---

[← The processor inside Mikey](03-processor.md) · [Contents](README.md) · [From a byte in RAM to light on the screen →](05-display.md)
