# 16. One complete frame

Return to the ball from Chapter 1. This time there is a wall. The ball moves one pixel to the right, touches the wall and should reverse direction on the next update. We will build the picture with three sprites, follow one contact down to the RAM byte and arrange the next display without tearing.

**Tearing** happens when the screen contains parts of two different pictures because the displayed data changed midway through a scan. Here we will keep one complete picture available to Mikey at all times. If drawing finishes late, the old picture remains visible for one more pass.

## Reserve the memory

Use the normal upright scan, the standard 159 µs line and zero horizontal and vertical window offsets. Keep the CPU code, stack and working variables outside the following regions.

| Region | Purpose |
|---|---|
| `$4000–$4057` | Three SCBs, spaced 32 bytes apart, including space for results |
| `$4200–$422E` | Source data for the fill, the wall and the ball |
| `$9000–$AFDF` | Picture A |
| `$B000–$CFDF` | Picture B |
| `$D000–$EFDF` | Collision numbers for the picture being drawn |

Only one collision buffer is needed. The display never reads it. The CPU must finish using a result before the next list overwrites it. In this example picture A is on the screen. It shows the ball one pixel short of the wall. Suzy will draw into B. Set `VIDBAS = $B000`, `COLLBAS = $D000` and `COLLOFF = $0017`. Keep both size offsets at `$007F` and the global collision disable bit clear. Initialize the chips as in Chapters 5, 9 and 15.

![Pictures A and B alternate between the display and drawing circuits. Collision RAM belongs to the new picture.](figures/buffer.svg)

*Figure 16.1. When every picture is ready on time, the two framebuffers exchange jobs on each pass.*

Choose black for pen 0, orange for pen 3 and cyan for pen 12. Write `$00` to both `$FDA0` and `$FDB0` for black. Use the orange and cyan register values from Chapter 5. The two pictures use this same palette. Changing the colors to prepare picture B would recolor A while it was still visible.

## Prepare the frame interrupt

The main program and frame interrupt share a one-byte flag called **ready**. Zero means the back buffer is available to draw into. One means a complete picture is waiting for the interrupt. The CPU writes the new buffer address to two RAM bytes first and sets ready last. The handler is the only code that writes the display address once operation begins.

Suppose the program reserves `$30` for ready, `$31` and `$32` for the low and high address bytes, and `$33` for the high byte of the picture selected for display. Both pictures in this example have low byte zero. Initialize ready to zero and `$33` to `$90`. With CPU interrupts masked, install the address of `frame_irq` in the RAM IRQ vector and select the RAM vectors. Leave other sources disabled. Clear the old Timer 2 request by writing `$04` to `$FD80`, set `$FD09` to `$9F` and allow CPU interrupt entry. Before starting each new list, the main program waits for ready to be zero. The handler appears below.

## Build the list

Each block reloads both sizes and an eight-byte pen map. The link in the clear points to the wall. The wall points to the ball. A zero link ends the list. Hexadecimal bytes below are in RAM order. The single byte at offset 23 is reserved for a result.

```text
$4000   C0 90 00 20 40 00 42 00 00 00 00 00 A0 00 66
$400F   01 23 45 67 89 AB CD EF 00

$4020   C0 90 09 40 40 10 42 1A 00 00 00 00 01 00 66
$402F   01 23 45 67 89 AB CD EF 00

$4040   04 90 03 00 00 20 42 14 00 0A 00 00 01 00 01
$404F   03 00 00 00 00 00 00 00 00
```

The first two blocks use four-bit, entirely literal, background drawing. One usable index in one source row is enough. Give the first block a width of 160 (`$A000`) and a height of 102 (`$6600`). Pen 0 paints black and collision number 0 clears every cell. The wall starts at x = 26 (`$1A`), has unit width and extends through all 102 rows. It paints pen 12 and writes collision number 9. Both operations replace the old cells without reporting hits.

The last block selects one-bit, entirely literal, normal drawing with collision number 3. Its map starts with `$03`. Source 0 becomes transparent and source 1 becomes pen 3. Unit sizes preserve the shape. The following three streams complete the picture.

```text
$4200   02 00 00
$4210   02 C0 00
$4220   02 38 02 7C 02 FE 02 FE 02 FE 02 7C 02 38 00
```

Each ball row has an offset of 2. Seven useful bits of each following byte describe seven positions, with bit 0 left over. For example, `$38` supplies `0011100` and `$FE` supplies `1111111`. The top row starts at y = 10. Only the middle three rows reach the wall.

![The seven by seven ball at x 19 leaves the wall untouched. At x 20 its middle three rows reach column 26. The collision array records three replacements of number 9 with number 3.](figures/contact.svg)

*Figure 16.2. A small part of the screen before and after the move. The last view identifies the three contacts. The CPU receives one maximum, regardless of how many cells contributed it.*

## Follow the contact

Use the Chapter 6 handoff starting at `$4000`. After the clear and wall, pixel (26, 13) has pen C and collision number 9. Its neighbor at x = 27 is black and empty. The even x puts the wall in the high nibble.

```text
offset         = 13 × 80 + 26 / 2 = 1,053 = $041D
video byte     = $B000 + $041D = $B41D
collision byte = $D000 + $041D = $D41D
```

| Stage | Video at `$B41D` | Collision at `$D41D` | Ball's running maximum |
|---|---|---|---|
| After clear | `$00` | `$00` | Ball has yet to start |
| After wall | `$C0` | `$90` | Ball has yet to start |
| After ball reaches row 13 | `$30` | `$30` | 9, first encountered on row 12 |

At the end of the ball Suzy writes `$09` to `$4040 + $17 = $4057`. That is the number the CPU needs. Reading the collision nibble at the point of contact now would return the ball's own number. Once sprite busy clears, the CPU reads `$4057`, takes the low nibble, and changes the horizontal step from +1 to −1 for the following picture. If the ball had been drawn before the background-type wall, there would be no such result.

## Publish the finished picture

Once B is complete, the main program stores zero at `$31`, `$B0` at `$32` and 1 at `$30`.

The following handler assumes Timer 2 is the only enabled IRQ source and that both address stores finish before the latch, 318 µs after blanking begins. The handler acknowledges the frame even when no picture is ready.

```asm
frame_irq:
    pha
    lda #$04
    sta $FD80
    lda $30
    beq keep_picture
    lda $31
    sta $FD94
    lda $32
    sta $FD95
    sta $33
    stz $30
keep_picture:
    pla
    rti
```

An interrupt between the two RAM address stores sees ready clear and leaves both display registers alone. An interrupt after publication sees both new bytes. The main program must leave the address and picture untouched until ready clears. It can then use the other picture as its next drawing target. For these two aligned buffers, load the byte at `$33`, XOR it with `$20` and store the result in `VIDBAS` high at `$FC09`. This exchanges `$90` and `$B0` while leaving the RAM byte at `$33` alone.

The handler runs during blanking. At its return the old scan has ended and the new address may still be waiting for the latch. This reuse of the old buffer is safe only when the handler makes the deadline. If the CPU can spend several lines with interrupts blocked, defer the swap until a verified early blank interval. An old pending frame request alone does not establish the current line.

## Put a time on the result

The standard frame gives 267,120 ticks. At the display address latch, 5,088 ticks have elapsed since blanking began. On the ready path the handler needs 28 CPU cycles through the store at `$FD95`. Including seven cycles for IRQ entry gives 35 cycles. At five ticks each, that is at most 175 ticks from acceptance before bus pauses. Allow separately for the one tick to the linked request, the wait for acceptance and any bus delays. A long transfer or a disabled IRQ can consume that margin before the handler even starts.

For a concrete budget, suppose CPU preparation takes 19,200 ticks and the elapsed handoff, including all display delays and intervening interrupt work, takes 100,000 ticks. Updating the result and publishing the address costs another 800. The total is 120,000 ticks, or 7.5 ms. If work starts at a frame boundary there are 147,120 ticks left until the next one. The next frame boundary is at tick 267,120 and the next address latch is at tick 272,208. Finishing the picture early gives it time to wait for this handoff. These are illustrative elapsed times. Use the actual list, alignment, interrupt load and line positions when estimating another scene.

If a frame interrupt arrives during drawing, ready is still zero. The handler leaves the displayed picture alone. The CPU returns to the busy check and offers the bus again. The same mechanism that protects a two-byte address also prevents a partially drawn picture from reaching the panel.

The ball has moved one pixel. Its shape occupies fifteen source bytes, the wall is one repeated pen, the contact survives in a single result byte, and the final handoff to the display takes two register writes. The work between those writes and the light on the screen is the work of the entire machine.

---

[← From reset to the cartridge loader](15-startup.md) · [Contents](README.md) · [CPU opcodes and cycles →](appendix-opcodes.md)
