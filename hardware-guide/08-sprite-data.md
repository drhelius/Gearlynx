# 8. Sprite lists and image data

A Lynx sprite has a short life. Suzy reads its description, paints its pixels into RAM and moves on to the next description. The pixels remain until something changes them. Moving a sprite for the next frame means restoring the old area or building a new picture, then painting at the new location. Modifying the description alone leaves the existing picture unchanged.

This arrangement separates three things that often change at different rates. An image describes the shape. A **sprite control block**, abbreviated **SCB**, describes one use of the image. A **framebuffer** holds the picture made by combining many such uses. Ten objects can share one image and have ten different positions, sizes and colors.

## Two kinds of pointer

A pointer is a number that gives the address of another item. The CPU puts the address of the first SCB in `SCBNEXT` at `$FC10–$FC11`. Each active SCB supplies two more addresses.

- The **link** tells Suzy where to find the next SCB. The link can point anywhere in RAM outside page zero, so adjacent blocks in the drawing order can be far apart in memory.
- The **data pointer** tells Suzy where to find this sprite's image. Inside the image, short distances from one row to the next take the place of full pointers.

Suzy follows links in **painter's order**. An opaque pixel in a later sprite covers what an earlier sprite painted at that position. A transparent pixel leaves the earlier color in place. The same order matters to the collision system, which can record what was at a position before the current sprite reached it.

A zero **high byte** in `SCBNEXT` ends the list. Both `$0000` and `$00FE` terminate it. Use `$0000` for clarity. This rule applies to the first pointer too. A link back into the list creates a cycle and can keep Suzy busy indefinitely. The image data pointer has no such page-zero termination rule.

Suzy sees the entire 64 KiB address range as RAM. Putting the address of a CPU-visible ROM routine in an SCB would select the RAM underneath that ROM. Keep the list, images and result bytes in RAM, away from memory that the drawing itself will overwrite. All 16-bit addresses and fields in an SCB are stored low byte first.

## Reading a control block

The image supplies small numbers called **indices**. A **pen map** turns each index into a display pen. A row can list the indices directly in **literal** form or group them in packets in **packed** form. Each **quadrant** is a portion of the image drawn in one horizontal and one vertical direction.

Count byte positions from zero at the start of the SCB. A field labeled `+5` starts five bytes after that address. The first five bytes suffice to decide whether to draw the sprite and where to go next.

| Offset in bytes | Length | Field | Meaning |
|---|---|---|---|
| 0 | 1 | `SPRCTL0` | Index depth, flips and drawing operation |
| 1 | 1 | `SPRCTL1` | Encoding, optional fields, skip and starting directions |
| 2 | 1 | `SPRCOLL` | Collision number and local disable |
| 3 | 2 | `SCBNEXT` | Link to the next SCB |
| 5 | 2 | `SPRDLINE` | Address of the first image record |
| 7 | 2 | `HPOSSTRT` | Signed horizontal position of the reference point |
| 9 | 2 | `VPOSSTRT` | Signed vertical position of the reference point |
| 11 onward | Variable | Size, stretch, tilt | Optional words selected by the reload depth |
| After the last word | 0 or 8 | Pen map | Optional replacement for the current 16-entry map |

The reference point is the position from which drawing begins. The image may extend right, left, up and down from that point. Chapter 9 develops the geometry. For a simple rectangle, begin at its upper left corner and draw right and down.

When the skip bit is set, Suzy still reads the first five bytes, including the link. It then proceeds directly to the next SCB. It skips the image pointer, position, optional fields, drawing and result write. A five-byte skipped block is legal. To turn it into an active block later, first supply all the fields its control bits will require.

### The first three bytes

The same control names occur at the write-only ports `$FC80`, `$FC81` and `$FC82`. A fetch from the list loads those controls from RAM for each sprite. To change one list entry, edit its RAM bytes before starting the list. A read of the ports returns `$FF`.

**`SPRCTL0` at offset 0**

| Bits | Mask | Function |
|---|---|---|
| 7–6 | `$C0` | `00`, `01`, `10`, `11` select 1, 2, 3, 4 bits per source index, respectively |
| 5 | `$20` | 1 reverses horizontal drawing direction in each quadrant |
| 4 | `$10` | 1 reverses vertical drawing direction in each quadrant |
| 3 | `$08` | Reserved, write 0 |
| 2–0 | `$07` | 0 background, 1 background without collision, 2 boundary-shadow, 3 boundary, 4 normal, 5 non-colliding, 6 exclusive OR, 7 shadow |

**`SPRCTL1` at offset 1**

| Bits | Mask | Function |
|---|---|---|
| 7 | `$80` | 1 selects entirely literal rows, 0 selects packed rows |
| 6 | `$40` | Keep clear for the working adder-based sizing circuit. The alternate shifter mode is faulty |
| 5–4 | `$30` | Reload depth from 0 to 3, detailed below |
| 3 | `$08` | 1 reuses the current pen map, 0 loads eight new bytes |
| 2 | `$04` | 1 skips this SCB after the link |
| 1 | `$02` | 1 starts up, 0 starts down, before flips |
| 0 | `$01` | 1 starts left, 0 starts right, before flips |

**`SPRCOLL` at offset 2**

| Bits | Mask | Function |
|---|---|---|
| 7–6 | `$C0` | Unused, write 0 |
| 5 | `$20` | 1 disables collision processing for this sprite |
| 4 | `$10` | Unused, write 0 |
| 3–0 | `$0F` | Collision number from 0 through 15 |

The collision number is independent of the color. Number 0 can replace an old number with zero. To leave collision memory alone, use the disable control. Chapter 10 describes each drawing operation.

### The variable part

A **reload** takes new values from the SCB. The depth field chooses how many consecutive words to read. A horizontal or vertical size of `$0100` means one destination pixel or row per input. Stretch changes the size as drawing proceeds. Tilt changes the starting horizontal position.

| Bits 5–4 | Words fetched in order | Pen map starts at | Length with reused map | Length with new map |
|---|---|---|---|---|
| `00` | None | +11 | 11 | 19 |
| `01` | Horizontal size, vertical size | +15 | 15 | 23 |
| `10` | Both sizes, stretch | +17 | 17 | 25 |
| `11` | Both sizes, stretch, tilt | +19 | 19 | 27 |

Offsets and lengths in this table are decimal. A present horizontal size begins at +11, vertical size at +13, stretch at +15 and tilt at +17. An omitted word occupies **no space**. For depth 1 with a new pen map, placing two dummy words after the sizes would turn those four bytes into the first half of the map.

Depth 0 keeps the current size registers. A preceding stretch can have changed those sizes since they were loaded. Omitted stretch and tilt contribute zero to the new sprite. Map reuse is independent of all four depths. A skipped SCB cannot supply either new sizes or a new map.

A chain can start with one fully specified block, then repeat just the 11-byte part for objects with the same sizes and colors. Initialize the first block explicitly unless the state left by earlier work is known. A new list can inherit the previous sizes and map.

Software may keep other data after the fetched bytes. One common addition is a byte where Suzy will write the collision result. Its address comes from a separate register, `COLLOFF`. It does not automatically follow the last field. With mixed block lengths, reserving byte +27 for the result works for all four depths. Leave any necessary gap **after** the fields that Suzy reads.

## From a source index to a color

A one-bit image can choose between two **indices**, 0 and 1. A two-bit image has four choices, a three-bit image eight and a four-bit image sixteen. An index selects a four-bit **pen** through the map in Suzy. A pen is the number used for drawing and, for an ordinary opaque write, the number placed in the framebuffer. Mikey's display palette later converts that number to a color.

Consider a two-bit image with indices `0, 1, 2, 3`. If the first two map bytes are `$07` and `$EF`, those indices select pens `$0`, `$7`, `$E` and `$F`. The higher four bits, or **high nibble**, of map byte 0 contain the pen for index 0. Its low nibble contains the pen for index 1. The same pattern repeats for each pair.

| Map byte | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| High nibble selects for index | 0 | 2 | 4 | 6 | 8 | A | C | E |
| Low nibble selects for index | 1 | 3 | 5 | 7 | 9 | B | D | F |
| Identity map, hexadecimal | 01 | 23 | 45 | 67 | 89 | AB | CD | EF |

Include all eight bytes when loading a map, even for one-bit data. The operation type acts on the **mapped pen**. For example, a normal sprite can make source index 0 opaque by mapping it to pen 7, or make index 1 transparent by mapping it to pen 0.

A page boundary introduces a specific fault. If the **first byte of the map** has low address byte `$FA`, only six bytes load. Entries `$C` through `$F` keep their previous values. A depth-1 block at `$42EB` puts its map at `$42EB + $0F = $42FA`. Moving the block one byte avoids that address. Recheck placement whenever the reload depth changes. A later four-bit sprite that reuses the map can reveal the fault even if the loading sprite used only two indices.

## The image is a sequence of records

The data pointer addresses a one-byte **offset**. For an ordinary row this is the distance from the offset byte itself to the next offset byte. A value of 4 therefore encloses three bytes of pixel data. Add the offset to the record's starting address, even when the pixel decoder stops early.

| Offset | Meaning |
|---|---|
| `$00` | End this sprite's image and finish its result processing |
| `$01` | Advance to the next quadrant. The next record begins one byte later |
| `$02` through `$FF` | One source row containing 1 through 254 bytes after the offset |

A single-quadrant image can end directly with `$00`. Consecutive `$01` records let a design leave quadrants empty. They consume no image rows.

There is no separate width or height field. Each row has its own byte limit, and the number of records determines how many rows are available. The size words control magnification. They do not tell Suzy how many bytes to read.

Within a row, data bits arrive most significant first, starting at bit 7. A value may straddle a byte boundary. The next row always starts on a byte boundary with a fresh offset.

### Why the last bit matters

The unpacker needs at least one bit left over **after** a field. If exactly four bits remain and the next index requires four, that index is lost. If a necessary field would end at bit 0 of the last data byte, append a zero byte to the row and increase its offset. Apply the rule to the entire row, including any packet headers. Intermediate byte boundaries are harmless.

This quirk makes the distinction between the two row formats important. In a packed row a zero header can end the row. In an entirely literal row extra zeros are image data.

## Entirely literal rows

With `SPRCTL1` bit 7 set, every complete usable group of bits is an index. For a row containing `n` data bytes after the offset, with `b` bits per index, the count is

```text
source indices = floor((8 × n − 1) / b)
```

Here `floor` means to discard the fractional part. The subtraction reserves the final bit. A group that cannot be completed produces no pixel.

| Bits per index | 1 data byte | 2 data bytes | 3 data bytes | Maximum with 254 data bytes |
|---|---|---|---|---|
| 1 | 7 | 15 | 23 | 2,031 |
| 2 | 3 | 7 | 11 | 1,015 |
| 3 | 2 | 5 | 7 | 677 |
| 4 | 1 | 3 | 5 | 507 |

For a four-bit sprite, the complete stream `02 A5 00` in hexadecimal gives one row containing index `$A`, followed by the end of the sprite. Its second nibble, `$5`, would use the last bit. Changing the stream to `03 A5 00 00` now gives three indices, `$A, $5, $0`. The first zero byte belongs to the row. The second is the end record.

If the intended data ended exactly on a byte boundary, a zero pad adds 7, 3, 2 or 1 additional zero indices at depths 1, 2, 3 or 4 respectively. These additional indices still go through the map, the scaler and the drawing operation. They can cover an existing pixel or affect a collision. Even transparent padding can change the on-screen indication discussed in Chapter 10. For an exact width that the table cannot represent, use a packed row with a counted literal packet.

## Packed rows

With `SPRCTL1` bit 7 clear, the row contains **packets**. Each packet starts with a five-bit header. The first bit selects how the data is interpreted. The remaining four bits usually give the number of source indices minus one.

| Five-bit header | Contents after the header | Result |
|---|---|---|
| `00000` | None | Stop decoding this row |
| `00001` through `01111` | One index | Repeat it 2 through 16 times |
| `10000` through `11111` | 1 through 16 indices | Take each supplied index once |

The repeated form is called **run-length encoding**. To represent one isolated index use `10000`, because the apparent one-index run is the end marker. A literal packet inside a packed row still has a header and a count. An entirely literal row has neither.

After the final index of one packet, the next bit begins the next header. There is no alignment between packets. A zero header ends pixel decoding early but leaves the offset in charge of finding the next record. If the next complete field cannot be read within the row's bit limit, decoding also stops. Keep every row correctly bounded and fill unused bits with zeros.

A useful special case is `02 00`. In packed mode this is a source row with no pixels. It can still generate a vertical advance and transform updates. An offset of `01` changes the quadrant instead. In entirely literal mode `02 00` would produce one or more zero indices.

### A packed row, bit by bit

Encode the six two-bit indices `3, 3, 3, 1, 2, 0`. Begin with a run of three copies of 3, then use a literal packet for the final three indices.

```text
00010 11    10010 01 10 00    00000 0
run   3     copy  1  2  0     end   pad
```

The two headers both contain a count field of `0010`, which means three. The first has a leading 0, the second a leading 1. Regroup the bits into bytes only after concatenating the fields.

```text
00010111 00100110 00000000
   $17      $26      $00
```

Including the offset and an end-of-sprite record gives `04 17 26 00 00`. If the first byte is at `$4200`, the next offset is at `$4204`. The zero at `$4203` is part of the row. The zero at `$4204` ends the image.

![The run, literal packet and end field occupy three bytes together with one padding bit.](figures/pack.svg)

*Figure 8.1. Packet boundaries cut across byte boundaries. The first header and its index take seven bits. The next header begins in the last bit of the first byte.*

For a run of 16 four-bit indices the repeated form takes 5 + 4 = 9 useful bits. A literal packet of the same length takes 5 + 64 = 69. Conversely, many one-index literal packets cost nine bits apiece for a four-bit image. Choose a format by considering both the number of bytes and the number of headers Suzy must decode.

## Following one complete block

Put the packed example at `$4200` and this SCB at `$4000`. Each line starts with its RAM address. The remaining columns contain successive hexadecimal bytes.

```text
$4000   44 10 03 00 00
$4005   00 42 14 00 0A 00
$400B   00 01 00 01
$400F   01 23 45 67 89 AB CD EF
$4017   00
$4200   04 17 26 00 00
```

1. `$44` gives two bits per index and type 4, normal drawing. `$10` selects packed data, reloads both sizes, loads a new map and starts down and right. `$03` supplies collision number 3. The next link is zero.
2. The image starts at `$4200`. The position is `($0014, $000A)`, or (20, 10). Both sizes are `$0100`. The map passes every index through unchanged.
3. With zero screen offsets and ordinary size offsets the six indices produce six positions at x = 20 through 25 on row 10. Pens 3, 3, 3, 1 and 2 overwrite video. The final pen 0 leaves x = 25 unchanged.
4. The eight map bytes end at `$4016`. If `COLLOFF = $0017`, Suzy writes the result at `$4017` when collision processing is enabled. That byte lies outside the 23 bytes fetched as fields.

The same image could appear again by changing the link bytes at `$4003` to `20 40` and placing a second block at `$4020`. With `SPRCTL1 = $08` the second block inherits the unit sizes and the map. Only 11 field bytes are needed. With the same `COLLOFF`, reserve its result at `$4037`, regardless of the shorter block.

---

[← Arithmetic in Suzy](07-arithmetic.md) · [Contents](README.md) · [Drawing with Suzy →](09-drawing.md)
