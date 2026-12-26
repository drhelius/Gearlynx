# 5. From a byte in RAM to light on the screen

A white dot can turn red without a single change to the framebuffer. A change to the framebuffer can also arrive too late to affect a pixel that the panel has yet to receive. Both effects make sense once we follow a pixel through the machine.

## Finding a pixel

Take a picture whose first byte is at address `B`. Each row contains 80 bytes, with no gaps between rows. In the formula below, `floor` means to round down to a whole number. In normal orientation the high four bits, or **high nibble**, give the pen at the even x coordinate. The low nibble gives the pen immediately to its right.

```text
address = B + 80 × y + floor(x / 2)
even x  → bits 7–4
odd x   → bits 3–0
```

With `B = $9000`, pixels (20, 10) and (21, 10) share `$932A`. The row contributes 800 bytes and the first ten pairs contribute ten more. If that byte holds `$3C`, pixel 20 uses pen 3 and pixel 21 uses pen 12. To replace only the second with pen 7, read the byte, keep `value AND $F0`, then OR in `$07` and write `$37`. Replacing a whole pair needs just a store. This difference matters when drawing long horizontal runs.

## Turning pen numbers into colors

Each palette entry holds three four-bit intensities. The sixteen possible levels per component give `16 × 16 × 16 = 4,096` choices. Mikey holds sixteen choices at a time. Two registers with the same low address digit belong to the same entry.

| Address for pen p | Bits 7–4 | Bits 3–0 |
|---|---|---|
| `$FDA0 + p` | Unused, read as zero | Green |
| `$FDB0 + p` | Blue | Red |

For pen 3, write `$08` to `$FDA3` and `$2F` to `$FDB3`. Red is 15, green is 8 and blue is 2. For pen 12, write `$0C` to `$FDAC` and `$E1` to `$FDBC`. Red is 1, green is 12 and blue is 14.

![Byte $3C selects pen 3 and pen C. Their green and blue-red bytes produce orange and cyan pixels. Each pixel has three colored subpixels.](figures/palette.svg)

*Figure 5.1. The left pixel uses the high nibble of the RAM byte. The red level comes from the low nibble of the blue/red register. The colored bars illustrate the component values.*

The palette is live. A write to just the blue/red byte immediately changes two components for later lookups. A pixel between two palette writes may receive new green and old blue/red. Updating all 16 entries takes 32 stores. A short change can fit between rows. At the standard line rate, 32 stores alone can use almost the entire gap between rows, leaving little time to load the values. Schedule a full palette change in the longer blank interval between pictures.

Pen 0 is an ordinary palette address during display. Some drawing operations leave the old pixel untouched when they encounter pen 0. That decision happens while drawing. A zero actually stored in the framebuffer always selects palette entry 0.

## The display controls

A **scan** is the ordered transfer of the picture, line by line. A display address counter walks through RAM during a scan. The CPU writes the address it wants to use on the next scan to a separate pair of registers. At a particular line boundary Mikey copies, or **latches**, this pair for use by the display circuit.

| Address | Write-only register | Purpose |
|---|---|---|
| `$FD92` | `DISPCTL` | Select display mode, direction and DMA enable |
| `$FD93` | `PBKUP` | Place a timing pulse for the LCD drivers |
| `$FD94` | `DISPADRL` | Display address bits 7–2. Bits 1–0 are ignored |
| `$FD95` | `DISPADRH` | Display address bits 15–8 |

In `DISPCTL`, set bit 3 for color and bit 2 for four-bit pens. The other selector states belong to older monochrome and two-bit modes. Use the color settings on the production panel. Leave bits 7–4 clear. Bit 1 reverses the scan through memory. Bit 0 allows video DMA. This gives `$0D` for normal operation and `$0F` for a rotated picture. With DMA disabled, fetches supply pen zero instead of new RAM data. Previously buffered pens can still reach the screen. The line and frame timers keep running.

### Reading from the other end

In normal operation use a four-byte-aligned base. The first transfer starts at `DISPADR AND $FFFC`. With **flip** enabled the first transfer starts at `(DISPADR AND $FFFC) OR 3`, uses the low nibble first and walks down through memory. Set the address to the **last byte** of the picture, `B + $1FDF`. The low two bits will come out right for an aligned buffer.

For a base of `$9000`, the last byte is `$AFDF`. Its low nibble contains (159, 101). That pixel goes to the upper left of the panel. Next comes (158, 101), followed by the low nibble of `$AFDE`. After 80 bytes the scan moves into the preceding row. The net effect is a 180° rotation. Suzy still draws into a buffer starting at `$9000`. Change the way the CPU interprets directions to match the way the console is held.

The scan wraps at the ends of the 16-bit address space. There is no separate line pitch register. Giving Mikey an address 80 bytes further on starts it one row later, and the last row will come from beyond the original picture. A program scrolling this way must supply the extra data.

## Making lines and frames

The usual circuit uses Timer 0 to start each new line. Its borrow clocks Timer 2, which counts the lines. When Timer 0 borrows with Timer 2 already at zero, the display begins the interval between visible pictures, called **vertical blank** or **VBlank**. Timer 2 processes the link in its own slot and borrows in turn. The timers can also request CPU service at those boundaries. The display does its work whether or not those interrupts are enabled.

Choose a 1 µs source and a backup of 158 for Timer 0. Each line takes 159 µs. With Timer 2 linked and its backup set to 104, there are 105 lines per frame. The first three are blank and the remaining 102 carry the picture.

```text
line     159 × 16      = 2,544 ticks
frame    105 × 2,544   = 267,120 ticks = 16.695 ms
rate     16,000,000 / 267,120          ≈ 59.898 frames/s
```

A timing signal called **REST** goes to the display circuitry. In this example it goes low at the start of the second blank line and returns high at the start of visible line 1. Its connection to the panel passes through an output control on Mikey. The usual setting lets the timing signal through. Chapter 14 explains the pin.

![Frame boundary at 0 µs, REST falls at 159 µs, the address latches at 318 µs and the first visible line begins at 477 µs. REST rises at 636 µs.](figures/frame.svg)

*Figure 5.2. The standard frame boundary, expanded to show the three blank lines. Times refer to line boundaries. CPU entry into a handler comes later.*

There are two important limits on a buffer swap. Both address bytes must be ready **before the start of the third blank line**. In this example the latch is 318 µs after the line boundary. The 1 µs source clocks Timer 0 at slot 1 and the linked Timer 2 requests its interrupt at slot 2, one tick later. Subtract that tick and the interrupt entry delay from the time available to the handler. The first visible line begins at 477 µs. Waiting until the end of the blank interval misses the latch by a whole line. A late write can leave the old picture up for another frame. If only one byte reaches the latch, an unintended mixture of the two addresses can be used.

For precision, distinguish the Timer 2 count seen at the incoming line event from the count after the linked decrement. The display examines the old count. At a standard boundary with old count 0, Timer 2 borrows and reloads 104. At the next boundary it sees 104 and drops REST. At 103 it latches the address. At 102 it begins visible row 0. At 1 it begins visible row 101. Reading `TIM2CNT` after the event usually gives the value for the next boundary. Seeing zero therefore places the CPU in the last visible line until the next borrow.

## Inside a visible line

The last 120 µs of the line carry picture information. In the standard setting that leaves 39 µs at the front. During this **horizontal blanking interval** the panel has yet to receive the new row. The line-start interrupt request occurs at the beginning of the interval. Any wait for the bus, CPU interrupt entry and register saves all come out of those 39 µs.

The panel has 480 colored subpixels across. One red, one green and one blue subpixel form one of the 160 addressable pixels. Four data lines carry the intensity for one component at a time. At four ticks per component the row takes `480 × 4 = 1,920` ticks, or twelve ticks per full pixel.

Three column drivers on the ribbon each handle 160 component positions. Mikey supplies three successive clock phases, `CLK1`, `CLK2` and `CLK3`. The board supplies complementary copies to the drivers. Each phase lasts 640 ticks. The boundaries between drivers fall inside RGB triples because 160 does not divide evenly by three.

![One line from tick 0 through 2544. The transfer starts at 624. Three 640-tick driver phases occupy the same interval as ten 192-tick groups of pixels.](figures/line.svg)

*Figure 5.3. Two ways to divide the same transfer. Driver boundaries belong to the panel wiring. The groups of sixteen pixels belong to the memory system.*

## Reading each group before it reaches the panel

Mikey reads eight bytes at a time. Each **burst** brings in sixteen pens. Call the ten groups in a row G0 through G9. While one group goes to the LCD, Mikey can fill another part of its buffer with the next group. One group lasts `16 × 12 = 192` ticks, or 12 µs.

The first group of visible row 0 needs special treatment. At the line event that starts this row, Mikey fetches its first eight bytes. The leading 39 µs of that line therefore come *after* the first fetch. For later visible rows the last burst of the preceding row has already brought in G0.

![Four consecutive group transfers with short DMA reads of the following group just after each transfer begins. The last burst in a row gets the first pens of the next row.](figures/prefetch.svg)

*Figure 5.4. The data used in a group came from an earlier burst. A request near the start of G6 is already fetching G7.*

Regular fetch opportunities begin about 8–12 ticks into each group. The actual moment a byte is read also depends on bus arbitration. These times locate a burst closely enough to explain a missed update. Keep a margin when a result must be repeatable.

| Screen pixels | Group sent | Start of transfer in standard line | When to have the RAM ready |
|---|---|---:|---|
| 0–15 | G0 | 624 | During the preceding row, or before row 0 starts |
| 16–31 | G1 | 816 | Before the burst near tick 632–636 |
| 32–47 | G2 | 1,008 | Before the burst near tick 824–828 |
| 48–63 | G3 | 1,200 | Before the burst near tick 1,016–1,020 |
| 64–79 | G4 | 1,392 | Before the burst near tick 1,208–1,212 |
| 80–95 | G5 | 1,584 | Before the burst near tick 1,400–1,404 |
| 96–111 | G6 | 1,776 | Before the burst near tick 1,592–1,596 |
| 112–127 | G7 | 1,968 | Before the burst near tick 1,784–1,788 |
| 128–143 | G8 | 2,160 | Before the burst near tick 1,976–1,980 |
| 144–159 | G9 | 2,352 | Before the burst near tick 2,168–2,172 |

On all but the last visible row, the regular opportunity near tick 2,360–2,364 prepares G0 of the following row. A new frame starts with its own first fetch. Budget ten regular opportunities per visible row plus the one at the start of the picture. The 8,160-byte payload and the number of bus transactions answer different questions.

### Two deadlines for pixel 35

Pixel 35 belongs to G2. On this row Mikey fetches its pen during G1, near tick 824. Its nominal transfer begins at `624 + 35 × 12 = 1,044`. Suppose the CPU completes a store to the framebuffer at tick 920. The stored value has changed but Mikey already holds the old pen. The dot keeps its old pen for this pass.

Now suppose the store at 920 changes the palette entry for that old pen instead. Mikey consults the palette close to transfer time. Pixel 35 can receive the new color. Other pixels using the pen after the change also take that color, until the program changes it back. A horizontal color band only needs palette writes at its upper and lower boundaries. With the scan reversed, arrange the changes in panel order.

## Setting the panel timing

Four timing outputs, P1 through P4, accompany the LCD data. P4 also serves as the horizontal timing signal H. The value in `PBKUP` positions this pulse in steps of 60 master ticks, or 3.75 µs. Timer 0 determines how long the line lasts. The driver transfer still occupies its last 1,920 ticks.

For a line of `L` ticks, allow eight ticks of phase offset and count how many complete 60-tick slots remain. The register holds one less than that count.

```text
N          = floor((L − 8) / 60)
PBKUP      = N − 1
remainder  = L − 8 − 60 × N
```

At 2,544 ticks the adjusted span is 2,536. It holds 42 complete slots and 16 ticks left over. Write 41 (`$29`). The quantized span is 2,520 ticks. Subtracting 1,920 from that gives 600, whereas the transfer starts at 624. The 24-tick difference is the eight-tick adjustment plus the 16-tick remainder. Using 600 as the start of the display would put every predicted pixel 1.5 µs early.

A value one step away moves the relationship between H and the first driver clock by 3.75 µs. A setting that is too large can put H outside the line and leave a dark screen. A setting too small can disturb synchronization. An abnormal picture can therefore have the correct line rate and perfectly good data in RAM.

## Choosing a refresh rate

With Timer 0 on its 1 µs source and Timer 2 linked, the following settings give useful reference points. All backup values are decimal. The frame rate is the reciprocal of the full frame time including blank lines.

| Timer 0 | Timer 2 | `PBKUP` | Line | Leading gap | Blank lines | Rate |
|---:|---:|---:|---:|---:|---:|---:|
| 189 | 104 | 49 | 190 µs | 70 µs | 3 | 50.13 Hz |
| 158 | 104 | 41 | 159 µs | 39 µs | 3 | 59.90 Hz |
| 126 | 104 | 32 | 127 µs | 7 µs | 3 | 74.99 Hz |
| 158 | 110 | 41 | 159 µs | 39 µs | 9 | 56.66 Hz |
| 149 | 110 | 38 | 150 µs | 30 µs | 9 | 60.06 Hz |

With Timer 2 backup `V` at least 3, the frame contains `V + 1` lines. The visible count is the smaller of 102 and `V − 2`. Values from 3 to 103 shorten the picture. Increasing `V` beyond 104 adds blank lines ahead of the picture. Values 0 through 2 cannot produce a normal visible picture. Extra blank lines follow the early address latch. They buy more time before the first fetch, without extending the two-line window for choosing the address.

The last row of the table gains six blank lines near 60 Hz at the cost of 9 µs on every line. The 75 Hz setting leaves just 112 ticks before the first driver phase. The panel still needs time for its timing signals in addition to the 120 µs transfer. A mathematically possible divider setting need not produce a stable display, and at low rates flicker can become visible.

### Bringing up a picture

For a known initial screen, first fill the buffer and set the palette. Keep video DMA off while changing the timing. Stop Timer 0 and Timer 2 and clear their control B bytes. Load both backups and counts, set the address and panel timing, arm Timer 2, then start Timer 0. Here the buffer starts at `$9000`. Neither timer requests an interrupt.

```asm
    lda #$0C
    sta $FD92
    stz $FD01
    stz $FD09
    stz $FD03
    stz $FD0B
    lda #$9E
    sta $FD00
    sta $FD02
    lda #$68
    sta $FD08
    sta $FD0A
    stz $FD94
    lda #$90
    sta $FD95
    lda #$29
    sta $FD93
    lda #$1F
    sta $FD09
    lda #$0D
    sta $FD92
    lda #$18
    sta $FD01
```

This example assumes the normal panel pin settings. Allow the timing chain to cross a full frame boundary before relying on a latched address. To request a frame interrupt on later borrows, use `$9F` for Timer 2 after installing the handler and clearing any stale frame request. In a running program, change the next display address during blanking. There is no reason to restart the timers for each new picture.

---

[← Counting time and requesting service](04-timers.md) · [Contents](README.md) · [Lending the bus to Suzy →](06-bus.md)
