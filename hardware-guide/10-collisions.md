# 10. Collisions and special pens

Suppose a ball touches a wall. Looking at the finished picture tells us the color at the point of contact. The ball may already have covered the wall, and the two might even use the same color. How can the program tell what the ball touched?

Suzy can maintain a second picture in memory. Instead of colors it holds four-bit **collision numbers** chosen by the program. As Suzy paints the ball it can inspect each old number before putting the ball's number in its place. One byte associated with the ball's control block then tells the CPU what Suzy found.

## Two buffers and a result byte

The **collision buffer** has the same layout as the normal framebuffer. Each position takes one nibble. A row is 80 bytes and a complete buffer is 8,160 bytes, or `$1FE0`. Set its base address in `COLLBAS` at `$FC0A`–`$FC0B`. A buffer starting at `$D000` occupies `$D000` through `$EFDF`.

```text
offset             = 80 × y + floor(x / 2)
framebuffer byte   = VIDBAS  + offset
collision byte     = COLLBAS + offset
```

Even x uses bits 7–4 and odd x uses bits 3–0. The number in each cell describes the last operation that replaced that collision nibble. A later drawing operation can change the visible color while leaving this cell alone. A direct CPU write to the framebuffer also leaves collision RAM unchanged.

The result byte is called the **collision depository**. There is one location per SCB. Its address depends on the SCB's address, independently of any screen coordinates.

```text
result address = (SCBADR + COLLOFF) modulo 65,536
```

Program `COLLOFF` at `$FC24`–`$FC25` before starting the list. The offset is common to all entries. With `SCBADR = $4000`, an offset of `$0017` selects `$4017`. A two's-complement offset of `$FFFF` selects `$3FFF`, the byte immediately before the SCB. Either arrangement works if that byte is reserved.

A block with both sizes and a new pen map uses bytes +0 through +22. Placing the result at +23 is safe for that layout. Adding stretch would put its last two map bytes at +23 and +24. The result write would corrupt the map for the next use. For mixed layouts, reserve +27 for every result or use a consistent location before the block. The eight-byte map of a fully populated block ends at +26.

## What each pen does

The program supplies the incoming collision number in bits 3–0 of `SPRCOLL`, the third SCB byte. Bits 2–0 of `SPRCTL0` select the operation. For each generated pixel Suzy has two decisions to make. One concerns the video nibble, the other the collision nibble. Both decisions use the **pen after the sprite map**.

For video, **keep** leaves the existing pen in place, **paint** replaces it with the incoming pen and **XOR** combines them by bitwise exclusive OR. For collision, **none** skips collision work at that pixel, **preserve** keeps the old value without reporting a hit, **write** replaces it without reporting a hit and **detect** compares the old number with the largest seen so far, keeps the larger of the two for the result and then replaces the cell. Preserving a cell can still involve a memory read.

Each cell in the table gives the video action followed by the collision action. Assume collision processing is enabled. The ordinary pens are `$1` through `$D`.

| Type | Operation | Pen `$0` | Ordinary pen | Pen `$E` | Pen `$F` |
|---|---|---|---|---|---|
| 0 | Background | Paint, write | Paint, write | Paint, preserve | Paint, write |
| 1 | Background without collision | Paint, none | Paint, none | Paint, none | Paint, none |
| 2 | Boundary-shadow | Keep, none | Paint, detect | Paint, preserve | Keep, detect |
| 3 | Boundary | Keep, none | Paint, detect | Paint, detect | Keep, detect |
| 4 | Normal | Keep, none | Paint, detect | Paint, detect | Paint, detect |
| 5 | Non-colliding | Keep, none | Paint, none | Paint, none | Paint, none |
| 6 | Exclusive OR | Keep, none | XOR, detect | XOR, preserve | XOR, detect |
| 7 | Shadow | Keep, none | Paint, detect | Paint, preserve | Paint, detect |

Consider four positions beginning at an even x, using type 2 and incoming collision number 3. The video bytes begin as `$A5 $A5` and the collision bytes as `$5A $5A`. The mapped pens are `$0, $E, $F, $1`.

| Position | Pen | Video before → after | Collision before → after | Old number considered |
|---|---|---|---|---|
| First | `$0` | A → A | 5 → 5 | None |
| Second | `$E` | 5 → E | A → A | None |
| Third | `$F` | A → A | 5 → 3 | 5 |
| Fourth | `$1` | 5 → 1 | A → 3 | A |

The video bytes become `$AE $A1`, the collision bytes become `$5A $33` and the result is `$0A`. The third position shows how a wall can register contact one pixel before its visible edge. The second shows how an opaque shadow can pass over something without taking its place in collision RAM.

![Pens 0, E, F and 1 acting on a boundary-shadow sprite. Only F and 1 report contact.](figures/collision.svg)

*Figure 10.1. The incoming number is 3. The old numbers offered for comparison are 5 and A, so the result is A.*

### Boundaries, shadows and exclusive OR

With a boundary sprite, pen `$F` gives a collision surface that is invisible on the screen. A one-bit image with its two indices mapped to `$0` and `$F` can describe a collision shape without changing a single video pixel. Type 3 makes pen `$E` an ordinary colliding color. Type 2 adds the shadow behavior.

A shadow pen is a distinct palette choice. For types 2 and 7, pen `$E` paints color 14 and leaves the collision cell beneath it intact. Suzy does not calculate a darker version of whatever color was underneath. Select a suitable color for palette entry 14. Background type 0 also preserves collision data at pen `$E`, an important exception when clearing memory.

Exclusive OR produces a 1 wherever the two corresponding bits differ. For example, an old pen `$A` and an incoming pen `$6` combine as follows.

```text
    1010    old pen
XOR 0110    incoming pen
    ----
    1100    result, pen $C
```

The operation combines pen numbers before Mikey converts them to colors. Applying the same XOR again gives `$A` if nothing else changed the pixel. The collision operation has no such inverse. A second draw may detect the number left by the first. For an outline that must erase itself without disturbing collisions, disable collisions on both passes. Type 6 also has the pen-`$E` exception. It applies XOR to video and preserves the old collision cell.

## Which collision does Suzy report?

At the start of an active sprite, Suzy clears a four-bit running maximum to zero. For each in-window pixel marked **detect**, it reads the old collision nibble, retains the larger of that nibble and the running maximum, then writes the incoming collision number. The maximum survives row and quadrant changes within the sprite. At completion Suzy writes the maximum as a byte to the depository if the sprite type and controls permit detection.

For the Chapter 8 sprite, reuse `COLLBAS = $D000` and the first screen position (20, 10). The first collision byte is at `$D32A`. Suppose three earlier collision bytes there are `$24 $91 $7F`. The normal sprite has collision number 3.

| x | Mapped pen | Old number | Running maximum after this pixel | New number |
|---|---|---|---|---|
| 20 | 3 | 2 | 2 | 3 |
| 21 | 3 | 4 | 4 | 3 |
| 22 | 3 | 9 | 9 | 3 |
| 23 | 1 | 1 | 9 | 3 |
| 24 | 2 | 7 | 9 | 3 |
| 25 | 0 | F | 9 | F |

The final bytes are `$33 $33 $3F`. The result at `$4017` is `$09`. The largest number in the original three bytes was 15, but the transparent normal pixel never offered that number to the comparison. The last number actually considered was 7. The result retains the largest **participating** old number.

Several consequences follow.

- **Order matters.** If the wall was painted first, the ball can report the wall. The wall's earlier result stays as it was. Reversing the drawing order reverses which object can report contact.
- **Magnitude matters.** If a sprite touches objects numbered 2, 5 and 9 at different positions, only 9 survives. Give higher numbers to contacts that should take priority. The result is a number, so bitwise combinations of IDs cannot recover the other hits.
- **Old numbers can be covered.** If object 2 replaces object 9 at one location before the ball arrives, only 2 is available there. There is no stack of earlier objects behind that cell.
- **Equal numbers still count.** There is no check that the incoming number differs from the old one. Two separately painted pieces with number 3 can report a contact with 3.
- **Zero has two uses.** In an initially clear buffer it means empty. A detecting sprite with number 0 still reads the previous numbers, and it writes zero over the cells it touches. This can erase the evidence for a later sprite.

A zero result from an enabled detecting sprite means it encountered no nonzero number at a participating pixel during its turn. Objects drawn later can still overlap it. If the program needs every contact, it can read selected collision cells directly, use several drawing passes, or check candidate shapes in software.

## Disabling collisions and interpreting old results

Collision work can be disabled at three levels.

| Scope | Selection | Effect |
|---|---|---|
| Drawing operation | Type 1 or 5 | Never touches collision RAM. Type 1 paints pen 0, type 5 leaves it transparent |
| One SCB | Set `SPRCOLL` bit 5, mask `$20` | Suppresses collision activity while retaining the type's video behavior |
| All sprites | Write `SPRSYS` bit 5 set, mask `$20` | Suppresses collision activity across the list, including background replacement |

Either disable bit is enough. Keep the intended global value in the software copy of `SPRSYS`. A read of bit 5 returns arithmetic carry. When the entire picture needs no hardware collisions, the program can use the 8,160 bytes for other purposes as long as it keeps collision access disabled.

With collision enabled, types 2, 3, 4, 6 and 7 write a fresh result byte on completion, including zero after a miss. Type 0 can replace cells but never deposits a collision number. Types 1 and 5 leave both the collision numbers and the collision result alone. Disabled detection also leaves the old result alone. A separate control can still update bit 7.

### Everon, the on-screen indication

Write `$05` to `SPRGO` to select **Everon** along with the start bit. For each active sprite, Suzy records whether any generated destination position reached the screen window. The polarity of the stored bit is easy to reverse. A **1 in bit 7 means the sprite never reached the screen**. A zero means at least one position was inside.

This decision comes before transparency and collision selection. A normal sprite made entirely of pen 0 can clear bit 7 even though it changes no video bytes. A sprite reduced to zero output or wholly clipped sets bit 7. A skipped SCB receives no update.

| Collision result write | Everon | Byte left in the depository |
|---|---|---|
| Yes | Off | Bits 7–4 zero, bits 3–0 the largest old number |
| Yes | On | Bit 7 is 1 if never on screen, bits 6–4 zero, bits 3–0 the result |
| No | Off | Entire old byte unchanged |
| No | On | Bit 7 updated, bits 6–0 unchanged |

For example, begin with `$6B` in the depository of a non-colliding sprite. With Everon enabled, a fully clipped sprite leaves `$EB`. An on-screen sprite leaves `$6B`. Neither case reports a hit with number 11. The low nibble is stale. An enabled normal sprite wholly off screen would instead write `$80` because its new maximum is zero.

Reserve the result byte for every active block that might use Everon, even in a list with collisions globally disabled. If software reads a result, first establish whether this pass actually wrote it. Mask with `$0F` for the collision number and inspect bit 7 separately when enabled.

## Clearing a picture

Neither buffer clears automatically at the start of a list. A background sprite can initialize both at once. For a solid full-screen fill, choose the following values.

| Field | Value | Purpose |
|---|---|---|
| `SPRCTL0` | `$C0` | Four-bit source, type 0, no flips |
| `SPRCTL1` | `$90` | Entirely literal, reload both sizes and the map, draw down-right |
| `SPRCOLL` | `$00` | Write collision number 0 |
| Reference and window offsets | All zero | Start at (0, 0) |
| `SPRHSIZ`, `SPRVSIZ` | `$A000`, `$6600` | Generate 160 pixels and 102 rows |
| `HSIZOFF`, `VSIZOFF` | `$007F`, `$007F` | Use ordinary fractional starts |
| Pen map | `01 23 45 67 89 AB CD EF` | Pass the source index through |
| Image bytes | `02 20 00` | One accepted four-bit index 2, then end of sprite |

Keep the global collision disable bit clear. The offset of 2 leaves one data byte. Only the high nibble is accepted, giving index 2. At the selected sizes each destination video byte becomes `$22` and each collision byte becomes `$00`. Link the first object of the scene after this SCB. The clear itself writes no collision result.

Changing the source to `02 E0 00` with the same map paints the screen in pen 14 but leaves every old collision number in place. If that color is required, clear collision RAM separately or clear both buffers with a different pen first. To replace the video alone regardless of pen, use type 1, `SPRCTL0 = $C1`.

## Where the memory time goes

A program can think in single nibbles, but Suzy moves groups of bytes. Collision transfers use groups of eight screen positions, or four bytes. A row has 20 such groups. Pixels at x = 0 through 7 fit in one group. An equally wide span at x = 1 through 8 crosses two. The pixel builder can produce the same number of outputs in both cases while the second draw touches another region of collision RAM.

A whole group of writes or a group of reads that preserves existing collision values takes roughly 10 system ticks. A group that must read, compare and write takes about 18 ticks. A background group that mixes pen `$E` with replacing pens can also need an old-data read and a merge. These are transfer costs. Other stages can overlap them, and a partial group at an edge can expose only part of the cost.

The video side has a similar distinction. A group of solid replacement pixels can be written directly. A group containing both transparent and opaque pixels needs the old values as well. A fully transparent group can still occupy a read. For exclusive OR, the value written depends on the old video byte itself. Allow roughly another two ticks per output byte on long solid XOR spans, with some additional variation at the row end.

For a concrete comparison, take a packed four-bit row at x = 0 with four runs of 16 pens each, in the order `$0, $E, $F, $1`. Repeat it over 102 rows with display DMA off and collisions enabled. These are representative Lynx I elapsed times including the same launch and timing overhead.

| Type | Time |
|---|---|
| Background | 1,603 µs |
| Background without collision | 1,391 µs |
| Boundary-shadow | 1,797 µs |
| Boundary | 1,906 µs |
| Normal | 1,906 µs |
| Non-colliding | 1,391 µs |
| Exclusive OR | 2,121 µs |
| Shadow | 1,796 µs |

The equal times for boundary and normal have a useful explanation. The entire pen-`$F` run changes from a video write to a preserve operation, but both types still detect and replace collision numbers across that run. Hiding those pixels does little to reduce the work. For a wide decorative object with a small area of contact, consider painting the image with type 5 and using a smaller invisible boundary sprite for the contact area. The extra SCB is worthwhile only when it saves enough collision work and gives the intended drawing order.

---

[← Drawing with Suzy](09-drawing.md) · [Contents](README.md) · [Sound →](11-sound.md)
