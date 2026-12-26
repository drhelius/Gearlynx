# 9. Drawing with Suzy

A sprite can grow, shrink, lean to one side or cross a screen edge. Suzy does all of this as the image travels from its source in RAM to the framebuffer. No intermediate copy of the resized picture is needed.

It helps to follow one input at a time. A **source row** is one record in the image. A **destination row** is one pass across a row of the picture being built. One source row may generate no destination rows, one row or several. Inside each pass, one source index can likewise produce zero, one or several destination pixels.

## From picture coordinates to a byte in RAM

The screen window is 160 pixels wide and 102 rows high. Positions start at (0, 0) in its upper left corner. Increasing x moves right. Increasing y moves down. The SCB gives a reference point in a larger coordinate system. The registers `HOFF` and `VOFF` give the position of the window's upper left corner in that same system.

```text
reference x = HPOSSTRT − HOFF
reference y = VPOSSTRT − VOFF
```

These subtractions use 16-bit words. Interpret the results as signed positions. An object at (320, 90) with the window at (300, 80) starts at screen position (20, 10). Moving the window right to x = 304 brings the object to x = 16 without a change to its SCB. This makes scrolling possible with one pair of offsets for the list.

For each position inside the window, the address follows from two pixels per byte and 80 bytes per row.

```text
byte offset   = 80 × y + floor(x / 2)
video address = VIDBAS + byte offset
```

Even x selects the high nibble and odd x selects the low nibble. A direction reversal changes which position Suzy visits first. The nibble assignment at a given position stays the same.

For the six-pixel row in Chapter 8, `VIDBAS = $9000` gives a first byte address of `$9000 + 800 + 10 = $932A`. Suppose the three original bytes are `$A5 $A5 $A5`. Pens `3, 3, 3, 1, 2, 0` with normal drawing leave `$33 $31 $25` at `$932A` through `$932C`. The transparent final pen preserves the old low nibble. Mikey can continue reading a different framebuffer throughout this operation.

## Drawing away from a reference point

An image can be divided into four quadrants around the reference point. Each quadrant has a direction for the next pixel and a direction for the next row. Image bytes always arrive in increasing address order. Suzy changes the direction of the **destination** steps.

With the first quadrant going down and right from (20, 10), a single pixel at that point belongs to the first quadrant. The row above it begins at y = 9 and the column to its left begins at x = 19. This arrangement gives the center row and column to just one side each.

| Portion of the stream | Directions | First position at unit size without tilt |
|---|---|---|
| Before the first `$01` | Down and right | (20, 10) |
| After one `$01` | Up and right | (20, 9) |
| After two `$01` records | Up and left | (19, 9) |
| After three `$01` records | Down and left | (19, 10) |

![The four quadrants begin at (20, 10), (20, 9), (19, 9) and (19, 10).](figures/quadrants.svg)

*Figure 9.1. Each arrow shows motion along one axis. The first pixel of each quadrant lies on its own side of the dividing lines.*

The two low bits of `SPRCTL1` select the starting pair. Each quadrant change advances one step in the same cycle. The table shows the order before any flips.

| Bits 1–0 | First | Second | Third | Fourth |
|---|---|---|---|---|
| `00` | Down-right | Up-right | Up-left | Down-left |
| `01` | Down-left | Down-right | Up-right | Up-left |
| `10` | Up-right | Up-left | Down-left | Down-right |
| `11` | Up-left | Down-left | Down-right | Up-right |

Another `$01` after the fourth quadrant wraps to the first pair of directions. Use `$00` to end the sprite. Changing the starting pair changes which quadrant receives the first group of image records. It also changes which side includes the reference position.

Now apply horizontal flip, `SPRCTL0` bit 5, and vertical flip, bit 4. Each reverses its own step for **all** quadrants. Use `dx = +1` for right or `−1` for left and `dy = +1` for down or `−1` for up. At the start of a quadrant, compare its final directions to the first quadrant's final directions.

- When the vertical directions match, begin at the reference y. Otherwise begin at reference y plus `dy`.
- At the start of each row, use the current horizontal origin when the horizontal directions match. Otherwise add `dx` to that origin for the row's first position.

For a horizontal flip of the first example, the first two quadrants now go left from x = 20. The other two go right from x = 21. The reference stays fixed. To mirror a one-quadrant, unit-size, 12-pixel row while keeping its original left edge at x = 20, move the reference to x = 31 and draw left.

An image encoder must place the nearest pixels and rows first in each quadrant. For example, the upper-left portion starts at its lower-right corner. An image with the reference at a character's feet can grow upward while the feet stay planted. A corner reference can express a whole rectangle without quadrant changes.

## How a fraction becomes a whole pixel

Suzy uses an **8.8 fixed-point** size. The high byte counts whole output units and the low byte counts 256ths of a unit. Thus `$0080` means 0.5, `$0100` means 1, `$0180` means 1.5 and `$0200` means 2. A size is an unsigned increment. Stretch and tilt, introduced below, are signed increments in the same units.

The circuit needs an adder and storage for a fraction. At each input it adds the size to the stored fraction. Whole units go to the output, and the low eight bits go back into the accumulator for the next input. Fractions therefore carry from one input to the next.

```text
sum            = previous fraction + size
outputs        = floor(sum / 256)
new fraction   = sum modulo 256
```

Use the programmed starting offset in place of the previous fraction on the first addition. For a row that begins with `$007F` and a horizontal size of `$0180`, four source pens give the following sequence.

| Source pen | Value before addition | Sum | Output count | Retained fraction |
|---|---|---|---|---|
| A | `$007F` | `$01FF` | 1 | `$FF` |
| B | `$00FF` | `$027F` | 2 | `$7F` |
| C | `$007F` | `$01FF` | 1 | `$FF` |
| D | `$00FF` | `$027F` | 2 | `$7F` |

The output is `A B B C D D`. At size `$0080`, the first two sums are `$00FF` and `$017F`. The first gives no output, the second gives one. With the same four inputs this leaves `B D`. The discarded source indices still took work to decode.

![The four indices A B C D become A B B C D D.](figures/scale.svg)

*Figure 9.2. Every other addition carries a whole extra pixel into the output.*

For constant horizontal size `H`, before clipping, the number of pixels after `n` indices is `floor((initial offset + n × H) / 256)`. This shortcut gives the width. The step-by-step calculation also tells which pens supplied the pixels. A transparent pen takes its normal place in this sequence.

### Choosing the starting fraction

The horizontal accumulator starts again on **every destination row**. The vertical accumulator starts again on **every quadrant**. The direction used to choose each initial value is the quadrant's direction **before the flips**.

| Axis | Unflipped direction | Starting value |
|---|---|---|
| Horizontal | Right | `HSIZOFF`, usually `$007F` |
| Horizontal | Left | 0 |
| Vertical | Down | `VSIZOFF`, usually `$007F` |
| Vertical | Up | 0 |

The unequal starting fractions help distribute a rounding step around the reference point. Both offset registers hold full words. Keep their high bytes zero for a purely fractional start. Using `$0000` gives a simple truncation rule, while `$007F` puts the first carry just above half a unit. In particular, adding exactly `$0080` to `$007F` still gives no output.

A flip is a useful way to see why starting direction and final direction have separate jobs. Start down-right at x = 163, set horizontal flip, set `HSIZOFF = $007F` and `SPRHSIZ = $00FF`, and use the entirely literal one-bit row `02 A8`. The seven usable indices are `1 0 1 0 1 0 0`. The first sum is `$017E`, so the first index generates a pixel. Each of the next six also generates one. The three 1s land at x = 163, 161 and **159**. Only the last is inside the window. Starting the accumulator at zero merely because the final motion is leftward would discard the first index and move the third 1 outside the screen.

### Vertical repetition

On an ordinary source record Suzy adds `SPRVSIZ` to `VSIZACUM`. It takes the high byte of the 16-bit sum as the number of rows to generate and retains the low byte. Avoid values that overflow this word. A carry past bit 15 cannot be represented in the eight-bit row count.

A count of zero advances to the next source record without advancing y. A count of three sends the same data through horizontal decoding three times. Each pass has its own starting x, size and clipping decisions. The screen y advances by `dy` after each generated row.

## Stretch and tilt

A trapezoid can be built from one repeated row by increasing its width and shifting its left edge. Two optional SCB words supply these changes. Reload depth 2 includes `STRETCH`. Depth 3 adds `TILT`. Set stretch to zero at depth 3 if only tilt is needed.

**Stretch** adds its signed word to `SPRHSIZ` after each destination row. For example, `$0040` increases the width by a quarter of an output pixel **per source index** on the next row. A row of eight source indices therefore gains two pixels in total per step. A value of `$FF80` subtracts half a unit. The size register wraps at 16 bits. Subtracting `$0080` from `$0040` leaves `$FFC0`, a very large expansion. Plan the final rows of a taper to avoid this wrap.

**Tilt** shifts the entire next row by an amount independent of its width. Suzy starts `TILTACUM` at zero for the sprite. After each destination row it adds `TILT` to the remaining fraction in a 16-bit word. It interprets the high byte as a signed horizontal displacement, adds that displacement to `HPOSSTRT`, then keeps only the low byte of the sum in `TILTACUM`. Positive tilt moves right even if pixels are being drawn to the left.

For negative half a pixel, `TILT = $FF80`. The first sum has high byte `$FF`, meaning −1, and low byte `$80`. The next addition wraps to `$0000` and moves the origin by zero. The sequence of displacements is −1, 0, −1, 0. Truncating each negative fraction toward zero would lose that movement.

Consider an eight-index row repeated four times from x = 20 with `SPRHSIZ = $0100`, `STRETCH = $0040` and `TILT = $0080`. Draw to the right.

| Pass | Starting x | Horizontal size | Width | x positions written for opaque pens |
|---|---|---|---|---|
| 1 | 20 | `$0100` | 8 | 20–27 |
| 2 | 20 | `$0140` | 10 | 20–29 |
| 3 | 21 | `$0180` | 12 | 21–32 |
| 4 | 21 | `$01C0` | 14 | 21–34 |

![The four rows cover columns 20–27, 20–29, 21–32 and 21–34.](figures/stretch.svg)

*Figure 9.3. Stretch adds two positions per row. Tilt advances the start by one position every second row.*

After the fourth pass the next origin is 22 and the size is `$0200`. A quadrant change restarts the vertical position and its size accumulator. It does not reload the horizontal origin, the tilt fraction or the size words from the SCB. Those changes can carry into the next part of the image.

**Vertical stretch** is selected by writing bit 4 of `SPRSYS`. It uses the same `STRETCH` word. The count of repetitions is already fixed for the current source record. If that record produces `r` rows, the next record sees `SPRVSIZ + r × STRETCH`, reduced to 16 bits. For example, starting at `$0200` and stretching by `$0080` gives two rows from the first record and a size of `$0300` for the second. Its three rows then raise the size to `$0480`.

## What clipping removes

**Clipping** confines framebuffer and collision activity to x = 0 through 159 and y = 0 through 101. How much work clipping saves depends on the direction of travel.

- A row beginning at x = −30 and going right must decode enough source data to reach x = 0. A hidden prefix still determines which pen and fraction reach the edge.
- A row beginning at x = 158 and going right can paint x = 158 and 159. The first attempted output at x = 160 ends the row without touching either buffer there. No further source indices are needed on this pass.
- A row beginning at x = 160 and going right is already outside and moving away. Suzy can skip the pixel data. A later tilt can bring a different row back into view.
- A row above the window moving down must advance the geometry toward the screen. A quadrant below the window moving down can bypass the remaining repetitions much more quickly. Record offsets still guide traversal to a new quadrant or the end of the sprite.

A generated row can advance y, size and tilt even when every destination pixel is clipped. A source row whose vertical scale produced **zero** rows performs none of those updates. This distinction also explains why removing a hidden top border from an image can change its visible shape.

## Setting up the registers

The following pairs are readable and writable when Suzy is idle. Each range gives low byte then high byte. A low-byte CPU write clears its high partner. The working values change during a list, so the RAM control block remains the place to keep the original geometry.

| Address | Register | Role |
|---|---|---|
| `$FC00`–`$FC01` | `TMPADR` | Temporary fetch address during SCB and row processing |
| `$FC02`–`$FC03` | `TILTACUM` | Tilt sum and retained fraction |
| `$FC04`–`$FC05` | `HOFF` | Horizontal position of the screen window |
| `$FC06`–`$FC07` | `VOFF` | Vertical position of the screen window |
| `$FC08`–`$FC09` | `VIDBAS` | Base of the framebuffer Suzy builds |
| `$FC0A`–`$FC0B` | `COLLBAS` | Base of the collision buffer |
| `$FC0C`–`$FC0D` | `VIDADR` | Video address workspace |
| `$FC0E`–`$FC0F` | `COLLADR` | Collision address workspace |
| `$FC10`–`$FC11` | `SCBNEXT` | First SCB on launch, then the fetched link |
| `$FC12`–`$FC13` | `SPRDLINE` | Image record pointer, advanced by the offset |
| `$FC14`–`$FC15` | `HPOSSTRT` | Horizontal reference, adjusted for the window and tilt |
| `$FC16`–`$FC17` | `VPOSSTRT` | Vertical reference adjusted for the window |
| `$FC18`–`$FC19` | `SPRHSIZ` | Current horizontal size |
| `$FC1A`–`$FC1B` | `SPRVSIZ` | Current vertical size |
| `$FC1C`–`$FC1D` | `STRETCH` | Signed change to size per generated row |
| `$FC1E`–`$FC1F` | `TILT` | Signed change to horizontal origin per generated row |
| `$FC20`–`$FC21` | `SPRDOFF` | Current row offset or control value in the low byte |
| `$FC22`–`$FC23` | `SPRVPOS` | Current destination y |
| `$FC24`–`$FC25` | `COLLOFF` | Displacement from the SCB to its one-byte result |
| `$FC26`–`$FC27` | `VSIZACUM` | Vertical size sum and retained fraction |
| `$FC28`–`$FC29` | `HSIZOFF` | Starting horizontal size offset |
| `$FC2A`–`$FC2B` | `VSIZOFF` | Starting vertical size offset |
| `$FC2C`–`$FC2D` | `SCBADR` | Address of the current SCB |
| `$FC2E`–`$FC2F` | `PROCADR` | Processing address within the sprite data |

Reads at `$FC40` through `$FC6F` mirror this bank. Use the lower addresses for sprite work because some upper addresses start arithmetic or alter its flags. The ranges `$FC30`–`$FC3F` and `$FC70`–`$FC7F` read as `$FF` and ignore writes. The control bytes at `$FC80`–`$FC82` are described in Chapter 8. The complete read and write meanings of `SPRSYS` are in Chapter 7.

### Initialization and launch ports

| Address | Name | Access and use |
|---|---|---|
| `$FC83` | `SPRINIT` | Write the initialization pattern `$F3` before drawing |
| `$FC88` | `SUZYHREV` | Read hardware revision `$01` |
| `$FC89` | `SUZYSREV` | Reserved software revision address, reads `$FF` |
| `$FC90` | `SUZYBUSEN` | Write bit 0 to grant permission for RAM access. Clear at reset |
| `$FC91` | `SPRGO` | Write bit 0 to start, bit 2 to request the on-screen indication. Clear at reset |
| `$FC92` | `SPRSYS` | Write modes and stop request, read busy bits and status |
| `$FD90` | `SDONEACK` | Write any byte to Mikey to clear the previous Suzy completion |
| `$FD91` | `CPUSLEEP` | Write zero to Mikey to release the CPU's bus request when conditions allow |

Allow at least 100 ms from power-up before initializing `SPRINIT`. In bit order 7 through 0 its fields are `FC1, FC2, FC3, reserved, AC1, AC2, AC3, AC4`. Use the complete pattern `11110011`, including the 1 in the reserved position. These fields require a fixed initialization pattern. There is no established use for individual adjustments. The per-sprite choices belong in the SCB.

Keep bits 7–1 of `SUZYBUSEN` and bits 7–3 and 1 of `SPRGO` zero. `SPRINIT`, `SUZYBUSEN`, `SPRGO`, `SDONEACK` and `CPUSLEEP` are write-only. Reads return `$FF`. Use `SPRSYS` for progress.

### Preparing the picture from Chapter 8

The launch routine in Chapter 6 assumes a list at `$4000` with the drawing registers already set. We now have the SCB at `$4000` and its image at `$4200`. The following stores prepare the missing registers. Begin with Suzy idle, both chips visible to the CPU and the power-up delay complete.

```asm
    lda #$04
    sta $FC92
    lda #$F3
    sta $FC83
    stz $FC04
    stz $FC06
    stz $FC08
    lda #$90
    sta $FC09
    stz $FC0A
    lda #$D0
    sta $FC0B
    lda #$17
    sta $FC24
    lda #$7F
    sta $FC28
    sta $FC2A
```

The first four instructions clear unsafe, select ordinary drawing with collisions enabled and load the initialization pattern. The next two stores clear both screen offsets. The two base addresses, `$9000` for video and `$D000` for collision, each take a low-byte store and a high-byte store. A single store suffices for `COLLOFF = $0017` and for each size offset of `$007F`, since writing the low byte clears the high byte.

For a fresh picture, initialize the collision buffer to zero. To reproduce the video example at the beginning of this chapter, put `$A5` in the three bytes starting at `$932A`. The SCB supplies both sizes and the pen map.

Now run the Chapter 6 handoff. It grants permission, sets `SCBNEXT = $4000`, acknowledges the previous completion, starts the list and lets the CPU sleep. Use `$01` for `SPRGO`, or `$05` to request the additional on-screen indication described in Chapter 10. After an interrupt wake, lend the bus again if `SPRSYS` bit 0 is still set. On completion Suzy clears its start and busy indications and leaves the new picture in RAM. The three video bytes should read `$33 $31 $25`.

### Pausing, stopping and starting again

Removing bus permission pauses RAM-dependent work. Restore permission and release the CPU bus again to let the same work continue. Busy can remain set while permission is absent.

For a stop **between** sprites, set bit 1 in the saved `SPRSYS` controls and write the byte. Let the current SCB finish. The next link is already in `SCBNEXT`. Once stopped, acknowledge completion and start again from that link if it is valid. Either setting or clearing the start bit by writing `SPRGO` cancels the stop request.

Writing zero to `SPRGO` forces an immediate stop. It can leave a partly painted sprite. Another start begins an SCB fetch from `SCBNEXT`. It cannot resume inside a packet. To redraw an interrupted SCB, restore the intended list pointer and starting state, including any destination data on which the operation depends. Drawing an exclusive-OR image twice, for example, changes the effect.

## Why drawing time varies

Suzy overlaps work in a **pipeline**. While one group of pixels goes to RAM, later pixels can be taking shape and still later indices can be entering the unpacker. Small queues between stages let neighboring circuits work at different speeds. A **FIFO** is a queue in which the first item in is the first out.

1. The address circuit follows the SCB and image pointers. It fetches source data in four-byte groups into an eight-byte FIFO.
2. A 12-bit **shift register** holds a row of bits and moves them along to expose the next packet header or index. The pen map supplies a four-bit pen. Repetition and sizing decide how many outputs to send onward.
3. The pixel builder combines pairs of pens into bytes and keeps the information needed to decide which nibbles to replace. An eight-entry output FIFO can hold eight such pairs.
4. The video merger combines new and retained nibbles. Collision processing can read, compare and update a second set of RAM bytes.

![RAM supplies indices through a queue. The builder assembles pairs and the merger can use old RAM values.](figures/sprite.svg)

*Figure 9.4. Follow the top row from left to right and the bottom row back to memory. Both queues let one stage proceed while another waits.*

Each path can delay the others. If decoding takes 394 ticks and the output path can finish in 250 of those ticks, reducing the latter to 200 saves no time in the overlapping part. The row still needs 394 ticks there. Extra work at the row end, a destination-dependent operation or a bus handoff can extend it further.

### Estimating time from repeated rows

The first row includes setup that later rows can share. A useful way to isolate the average cost of another row is to compare one row with 102 copies of the same row under the same conditions. For a single four-bit pen expanded to eight pixels with display DMA off, representative times are 65 µs and 626 µs.

```text
extra time per row = (626 − 65) / 101 = 5.55 µs
extra ticks per row = 5.55 × 16 ≈ 89
```

For this kind of opaque, collision-free expansion an estimate of `72 + 2 × output width` ticks gives 88 ticks at width 8. At width 64 it gives 200 ticks. A large literal image reduced in size behaves quite differently. Decoding 161 four-bit indices into 20, 40, 60 or 80 pixels takes about 394 ticks per repeated row across that range. Shrinking the output still leaves all 161 indices to decode.

A full group of four destination bytes can take about 10 ticks, with successive byte slots of roughly 4, 2, 2 and 2 ticks on entirely literal two- through four-bit rows. Merging both old and new data can add about two ticks per occupied slot. A partial byte at either end must preserve the untouched nibble. Packed and one-bit rows group much of their video work by the order of the outputs. Starting at an even x is sometimes helpful, but no single alignment minimizes every row.

Other useful estimates apply to specific parts of a draw. They describe costs that can overlap.

| Work | Approximate cost in system ticks |
|---|---|
| Reload both sizes in a linked list | 8 |
| Reload the pen map | 8 |
| Additional full linked SCB compared with a repeated row of similar work | 82–84 |
| Row offset and rejection when vertical scaling gives zero rows | 20 |
| Repeated row entirely beyond the horizontal edge and moving away | 46–47 |
| Stretch update on a generated visible row | 8 |
| Additional tilt update when fully exposed | 18 |

A skipped block still costs its five-byte header and may interrupt the flow between active sprites. Reusing the map or sizes can save time when painter's order permits. A smaller source can also help, but numerous short packets consume time in the unpacker. With type 1, collisions disabled and display DMA off, 64 opaque four-bit indices repeated for 102 rows can take about 1.39 ms in four 16-index runs and 1.51 ms in four literal packets. Both cases paint the same number of pixels.

### When Mikey needs RAM

Display and refresh requests have priority over Suzy. Suzy returns the bus at a suitable point in its current work. Allow up to 40 system ticks from a request to a grant. A normal display burst takes eight bytes, about 28 ticks of RAM ownership. The request and grant can expose additional delay, around 10 ticks at some handoffs. Those intervals answer different questions. A grant delay tells how long Mikey may wait. The time Mikey owns RAM tells how long Suzy must defer memory transfers.

During such a transfer Suzy may have enough data and free space in its queues to keep unpacking or assembling pixels. When the source FIFO empties or the output queue fills, progress must wait for RAM. A long row that needs frequent video and collision transfers can lose more time than an equally wide expansion of a single pen. The effect also depends on when the request arrives. A fixed percentage added to all drawing times would miss this behavior.

For a frame budget, measure the whole list with the intended display schedule and include the CPU work around it. For a particular slow row, first decide whether cutting the source, reducing the output or avoiding collision traffic will remove work from the stage that is actually holding up the next row.

---

[← Sprite lists and image data](08-sprite-data.md) · [Contents](README.md) · [Collisions and special pens →](10-collisions.md)
