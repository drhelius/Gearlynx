# 7. Arithmetic in Suzy

Suppose a program needs the area of a rectangle 255 pixels wide and 2 pixels high. Both dimensions fit in one byte. Their product, 510, needs nine bits. A multiplier that kept only the low byte would give 254. Suzy accepts two 16-bit integers and keeps all 32 bits of their product. It can also add that product to a running total, or divide a 32-bit unsigned integer by a 16-bit unsigned integer.

The CPU supplies the numbers one byte at a time. Writing a particular byte starts the calculation. Suzy then works while the CPU continues to run. The CPU can do independent work, check a status bit and read the answer. Arithmetic uses registers inside Suzy, so there is no sprite list to prepare and no need to give up the RAM bus.

## One bank of registers

Each letter in a name such as `AB` stands for one byte. Read the name with the most significant byte on the left. If `A = $12` and `B = $34`, the value of `AB` is `$1234`. In address order the low byte comes first. The CPU writes `B` first and `A` last. The four bytes `JKLM` form the **accumulator**, which holds a running sum. Keeping a value modulo 2³² means retaining only its low 32 bits.

| Operation | Inputs | Outputs |
|---|---|---|
| Multiply | `AB`, `CD` | `EFGH = AB × CD` |
| Multiply and accumulate | `AB`, `CD`, old `JKLM` | `EFGH = AB × CD`, new `JKLM = old JKLM + EFGH` modulo 2³² |
| Unsigned divide | `EFGH`, `NP` | Quotient in `ABCD`, remainder field in `LM`, zeros in `JK` |

The product of one operation is already in the dividend registers for the next. For a nonnegative product, wait for the multiply to finish, load the divisor `NP` and write the product’s top byte back to `E`. Division always treats `EFGH` as unsigned, even after a signed multiply. A divide overwrites both multiplication inputs and the running total. Save anything still needed before starting the next operation.

![AB times CD produces EFGH. In a division EFGH and NP supply the inputs.](figures/math.svg)

*Figure 7.1. The same four bytes can hold a product and then serve as the dividend. Copy the running sum before a divide reuses its registers.*

Suzy also uses this storage to draw sprites. A sprite is an image that Suzy paints into RAM. During drawing, some of the very same bytes hold positions and pointers. An **alias** is another address for the same storage. A change through either address is visible through both. The arithmetic addresses also decode special commands on writes.

| Low address | High address | Low and high byte names | Sprite register sharing these bytes | Effect of writing the high byte |
|---|---|---|---|---|
| `$FC52` | `$FC53` | `MATHD`, `MATHC` | `SPRDLINE` at `$FC12` | Prepare `CD`, including its sign in signed mode |
| `$FC54` | `$FC55` | `MATHB`, `MATHA` | `HPOSSTRT` at `$FC14` | Prepare `AB` and **start multiplication** |
| `$FC56` | `$FC57` | `MATHP`, `MATHN` | `VPOSSTRT` at `$FC16` | Complete the divisor `NP` |
| `$FC60` | `$FC61` | `MATHH`, `MATHG` | `SPRDOFF` at `$FC20` | Complete the low half of `EFGH` |
| `$FC62` | `$FC63` | `MATHF`, `MATHE` | `SPRVPOS` at `$FC22` | Complete the dividend and **start division** |
| `$FC6C` | `$FC6D` | `MATHM`, `MATHL` | `SCBADR` at `$FC2C` | Complete the low half of `JKLM` |
| `$FC6E` | `$FC6F` | `MATHK`, `MATHJ` | `PROCADR` at `$FC2E` | Complete the high half of `JKLM` |

Every CPU write to a low byte clears its partner high byte. It leaves the other pairs alone. For example, writing `H` clears `G` but leaves `F` and `E` alone. Writing `F` clears `E` without launching a divide. Only an explicit write to `$FC63` starts it. Writing `$FC23` reaches the same storage through the sprite address and has no divide command. Similarly, when Suzy puts a product into `EFGH`, filling `E` does not start another calculation.

Writing `MATHM` has an extra effect. It clears the arithmetic warning bit. To set the entire accumulator to zero, write zero to `M` and `K`. Their high partners clear automatically.

## The control and status port

The word **busy** means that the unit still owns its working registers. Read `SPRSYS` at `$FC92` to find out which unit is busy. Writing to the same address controls several functions. Some bits have entirely different meanings in the two directions.

| Bit | Mask | Read from `SPRSYS` | Write to `SPRSYS` |
|---|---|---|---|
| 7 | `$80` | Arithmetic busy | 1 selects signed multiplication, 0 unsigned |
| 6 | `$40` | Arithmetic warning | 1 adds each product to `JKLM`, 0 leaves it alone |
| 5 | `$20` | Last arithmetic carry | 1 suppresses sprite collisions globally |
| 4 | `$10` | Vertical stretch enabled | 1 applies stretch to vertical size as well as horizontal size |
| 3 | `$08` | Left-hand mode selected | 1 selects left-hand mode |
| 2 | `$04` | Unsafe access recorded | 1 clears the unsafe flag, 0 leaves it alone |
| 1 | `$02` | Stop request pending | 1 requests a stop at the current sprite's end, 0 cancels the request |
| 0 | `$01` | Sprite engine busy | Ignored |

Keep a copy of the desired settings in RAM. To change one mode, edit that copy and write the resulting byte. For example, a carry would disable collisions if software read the status and wrote it straight back. Keep the bit 2 clear command separate from persistent settings.

Before using the shared bank, check that bits 7 and 0 are both clear. If a sprite list is active, finish its bus handoff as described in Chapter 6. Spinning in a CPU loop while waiting for sprites can prevent them from getting the bus. Once arithmetic starts, polling bit 7 is sufficient if no other code starts sprite work.

Accessing `$FC00` through `$FC83` while either unit is busy can set the unsafe flag. This covers reads as well as writes. The status port is outside that region. Arithmetic has an additional peculiarity. Even a correctly ordered calculation sets the unsafe flag. After taking the status and result, write your control settings with bit 2 set if you want to detect a later unsafe access. Clearing unsafe leaves the warning and carry alone.

## Multiplication

For an unsigned product, clear the sign and accumulate controls. Write `D`, `C`, `B`, then `A`. With unsigned inputs below 256, the `D` write supplies a zero `C` for free. The write to `A` is still essential even when its value is zero.

This 65C02 fragment calculates the rectangle area. It assumes Suzy is idle, the CPU can see its registers and the other control settings are meant to be zero. `STZ` stores a zero byte. `LDA` copies bit 7 of the byte into the CPU's negative flag, so `BMI` branches while arithmetic is busy.

```asm
    stz $FC92
    lda #$FF
    sta $FC52
    lda #$02
    sta $FC54
    stz $FC55
wait_product:
    lda $FC92
    bmi wait_product
```

The last load leaves the completion status in the CPU accumulator. Save that byte now if the flags matter. Reading `$FC60` through `$FC63` in order gives `$FE`, `$01`, `$00`, `$00`. In the order `EFGH` the answer is `$000001FE`, or 510. The CPU's own carry flag has no connection to Suzy's carry bit.

### Signed operands and the sign latches

A signed 16-bit integer normally uses two's complement. The bit pattern for −3 is `$FFFD`. In signed mode, writing the high byte of an operand makes Suzy save a sign in a separate one-bit storage element, or **latch**, and replace the operand with its magnitude. Suzy multiplies the magnitudes. When the saved signs differ it negates the 32-bit answer.

Set bit 7 **before** loading either operand. For −3 times 5, write `$FD` to `D` and `$FF` to `C`. The pair now holds `$0003` and its saved sign is negative. Write `$05` to `B` and `$00` to `A`. The product is `$FFFFFFF1`, the 32-bit representation of −15.

Now write only `$05` to `D`. The visible pair becomes `$0005` but its old negative sign survives. Multiplying it by a newly loaded positive 3 still gives −15. Writing zero to `C` after the `D` write would have corrected the sign. Always write both bytes when replacing a signed operand.

Two input patterns need special care.

- `$0000` saves a negative sign. Its product is still zero, but a later low-byte-only change can inherit that sign.
- `$8000` saves a positive sign. Multiplying it by 2 yields `$00010000`, or +65,536. Ordinary signed arithmetic would give −65,536. For the full two's-complement input range, handle this case separately or multiply unsigned magnitudes and apply the sign in software.

A constant signed `CD` can stay in place, complete with its saved sign, while the program loads successive `AB` values. Reading back the magnitude and writing it again as a signed operand can lose the original sign.

## Adding a series of products

An **accumulator** is a register that feeds its old value into an adder and takes the sum back. With bit 6 set, Suzy puts each product in `EFGH` and adds that 32-bit pattern to `JKLM`. The low 32 bits of the sum replace `JKLM`. A carry out of bit 31 goes to status bits 6 and 5.

For example, load `M, L, K, J` with `$F0, $FF, $FF, $FF`, respectively. Select unsigned accumulation and multiply `$0010` by `$0010`.

```text
    $FFFFFFF0    old JKLM
  + $00000100    product in EFGH
  -----------
   $1000000F0    full sum
```

The retained total is `$000000F0`. The leading 1 is the carry. With the other modes off, the status after completion is `$64` because warning, carry and unsafe are all set. Writing zero to `M` changes the status to `$24` and also changes the low word of the total to zero. Save the total before using that write to clear a warning.

Signed accumulation uses the same binary adder. A carry out and signed overflow answer different questions. Adding `$FFFFFFFF` (−1) to `$00000001` gives zero with a carry, a perfectly valid signed result. Adding 1 to `$7FFFFFFF` produces `$80000000` without a carry, yet the signed result is out of range. To detect signed overflow, look for two addends of the same sign producing a sum of the opposite sign.

## Division

Load the divisor in the order `P, N`. Load the dividend in the order `H, G, F, E`. The final `E` write starts the calculation. Division is always unsigned, even when the signed multiplication control is set. Accumulation has no effect on a divide. Wait for bit 7 to clear and save the status. Read the quotient low byte first at `$FC52` through `$FC55`.

For example, divide `$00010000` by `$000A`. Write `$0A, $00` to `P, N` and `$00, $00, $01, $00` to `H, G, F, E`. The quotient is `$00001999`, or 6,553. The arithmetic identity is

```text
65,536 = 6,553 × 10 + 6
```

The remainder belongs in `LM`, and `JK` clears. The remainder bytes can be unreliable on the Lynx. When an exact remainder matters, keep a copy of the dividend and calculate `dividend − quotient × divisor`. For a quotient wider than 16 bits, split it into high and low words. Multiply each by the divisor, shift the high product left 16 bits and add the low product. For a valid unsigned division the combined product fits in 32 bits. Save the quotient before using Suzy for those products, since their operands go into the same registers.

A zero divisor produces `$FFFFFFFF` in `ABCD` and sets both the warning and carry bits. Discard the remainder in this case. Check the warning even when the quotient looks distinctive. Dividing `$FFFFFFFF` by 1 legitimately gives the same quotient with both bits clear.

### Keeping a fraction in an integer

Suppose the ball from Chapter 1 should appear 12 pixels wide, and its image has eight pixels across. The ratio 12 ÷ 8 is 1.5. An integer divide gives 1 and discards the half. The sprite engine can represent the fraction if we count in units of 1/256 instead.

Multiply the numerator by 256 before dividing. This simply moves the 12 one byte to the left. Load `$00000C00` as the dividend and `$0008` as the divisor. The quotient is `$00000180`. Its low word describes one whole unit in the high byte and 128 units of 1/256 in the low byte. Chapter 9 uses this exact value, `$0180`, to generate three output pixels for each pair of input pixels.

### Reading the two arithmetic flags

| Completed operation | Bit 6, warning | Bit 5, last carry |
|---|---|---|
| Unsigned multiplication alone | No new warning, an old value can remain | 0 |
| Signed multiplication alone | No new warning, an old value can remain | 1 when the product was negated and nonzero |
| Either multiplication with accumulation | Carry out of the 32-bit sum | Same carry out |
| Division by a nonzero divisor | 0 | 1 for an inexact division, 0 for an exact division |
| Division by zero | 1 | 1 |

Read the flags as part of the operation that produced them. For a series of sums, save any carries you need as you go. A later addition can replace a previous carry with zero.

## How long the unit stays busy

One tick of the 16 MHz system clock is 62.5 ns. A plain unsigned multiply takes 44 ticks, or 2.75 µs. Selecting signed multiplication, accumulation or both gives 54 ticks, or 3.375 µs. The extra 10 ticks apply once.

Division takes `176 + 14 × z` ticks. Count consecutive zero bits from bit 15 of the **divisor** to find `z`. A zero word has 16 leading zeros.

| Divisor | Leading zeros | Ticks | Time |
|---|---|---|---|
| `$8000` | 0 | 176 | 11 µs |
| `$1234` | 3 | 218 | 13.625 µs |
| `$000A` | 12 | 344 | 21.5 µs |
| `$0001` | 15 | 386 | 24.125 µs |
| `$0000` | 16 | 400 | 25 µs |

These intervals start with the command write. A complete CPU routine also spends time loading operands, checking status and transferring the result. A polling loop can discover completion only at one of its reads.

An interrupt can occur between any two instructions of a calculation. Waiting for the busy bit to clear in an interrupt handler protects the calculation in progress but leaves the interrupted program's operands, sign latches, result and flags at risk. Assign the shared registers to one part of the program at a time, from the first mode or operand write through the final result read. Keep interrupt work that might borrow Suzy outside that interval.

---

[← Lending the bus to Suzy](06-bus.md) · [Contents](README.md) · [Sprite lists and image data →](08-sprite-data.md)
