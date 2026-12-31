# 3. The processor inside Mikey

The ball in Chapter 1 needs a horizontal position. A program can keep that position in a single byte. Suppose it contains 79 and the ball moves one pixel to the right. What happens between reading 79 and writing 80? What if a timer requests the CPU's attention halfway through the move?

Mikey contains an eight-bit processor in the 65C02 family. It can read a byte, add one and write the result in a single instruction. It can also split the work across several instructions. The choice matters because the CPU can accept an interrupt at the end of an eligible instruction. An **interrupt** temporarily diverts execution to a routine called a **handler**. After the handler finishes, execution can resume at the interrupted program's next instruction.

## From bytes to actions

The **program counter**, or PC, holds the address from which the CPU will fetch the next instruction byte. Suppose PC starts at `$2000`. The following four bytes load the number 79 into a CPU register called the **accumulator** and then store it at address `$0024`.

| Address | Byte | CPU action |
|---|---|---|
| `$2000` | `$A9` | Decode “load the accumulator with the next byte” |
| `$2001` | `$4F` | Put 79 in the accumulator |
| `$2002` | `$85` | Decode “store the accumulator in zero page” |
| `$2003` | `$24` | Use `$0024` as the destination address |

The CPU writes `$4F` to `$0024` as a separate data transfer. The PC now holds `$2004`. The data transfer did not consume another byte of code.

**Assembly language** gives these instructions short names called mnemonics. An assembler translates a mnemonic and its operand into bytes. In assembly the four bytes above are

```asm
    LDA #$4F
    STA $24
```

The `#` means the number itself. Without it, `LDA $4F` would read the contents of address `$004F`. The distinction is important on a machine where a read can take a byte from a device.

The operation `INC $24`, encoded as `$E6 $24`, now advances the ball one pixel. It reads `$4F`, adds one, writes `$50` and leaves the accumulator alone. This is a read-modify-write operation. An interrupt handler can see the position before the instruction or after it completes. Display DMA has its own timing and can still see different parts of a larger update at different times.

## The registers

The CPU keeps a few values in small storage elements inside Mikey. They are separate from the memory-mapped peripheral registers. Instructions select CPU registers by their opcode.

| Register | Width | Use |
|---|---:|---|
| `A` | 8 bits | Accumulator for arithmetic, logic and data movement |
| `X` | 8 bits | Index for addresses, loop counter or temporary byte |
| `Y` | 8 bits | Second index, loop counter or temporary byte |
| `S` or `SP` | 8 bits | Stack pointer, the low byte of the address for the next push |
| `P` | 8-bit stacked form | Processor status, including six working flags |
| `PC` | 16 bits | Program counter |

After a reset the CPU takes the low byte of PC from `$FFFC` and the high byte from `$FFFD`. It masks ordinary interrupt requests and selects binary arithmetic. Initialize the registers and flags a routine needs. In particular, the state after the boot ROM has run is different from the instant of reset.

### What the status bits mean

A **flag** records a one-bit result or selects a mode of operation. A set flag is one and a clear flag is zero. When an instruction affects only some flags, the others keep their previous values. The following table shows the byte saved on the stack.

| Bit | Mask | Name | Meaning |
|---:|---|---|---|
| 7 | `$80` | `N`, negative | Usually a copy of bit 7 of the result |
| 6 | `$40` | `V`, overflow | Signed arithmetic overflow, also set from bit 6 by a memory `BIT` instruction |
| 5 | `$20` | Reserved | Reads as one in a saved status byte |
| 4 | `$10` | `B`, break | One in the copy saved by `PHP` or `BRK`, zero on a hardware interrupt |
| 3 | `$08` | `D`, decimal | Select decimal correction for addition and subtraction |
| 2 | `$04` | `I`, interrupt disable | Mask ordinary hardware interrupt requests when set |
| 1 | `$02` | `Z`, zero | Usually one when the result is zero |
| 0 | `$01` | `C`, carry | Carry from addition, absence of borrow after subtraction, or a bit shifted out |

Bits 4 and 5 describe the saved status format. Restoring the status from the stack changes the six working flags. It cannot turn a previous break indication into a new request.

The flag instructions act on one flag at a time. `CLC` and `SEC` clear and set carry. `CLD` and `SED` select binary and decimal arithmetic. `CLI` and `SEI` clear and set the interrupt mask. `CLV` clears overflow. Instructions that produce byte results normally supply `N` and `Z` directly.

### Moving a byte

| Instructions | Action | Flags changed |
|---|---|---|
| `LDA`, `LDX`, `LDY` | Load A, X or Y | N, Z from the loaded byte |
| `STA`, `STX`, `STY` | Store A, X or Y | None |
| `STZ` | Write a zero byte, preserving A, X and Y | None |
| `TAX`, `TAY` | Copy A into X or Y | N, Z |
| `TXA`, `TYA` | Copy X or Y into A | N, Z |
| `TSX` | Copy S into X | N, Z |
| `TXS` | Copy X into S | None |
| `INC`, `DEC` | Add or subtract one in A or memory | N, Z |
| `INX`, `DEX`, `INY`, `DEY` | Add or subtract one in X or Y | N, Z |

For example, after `LDA #$80` the negative flag is set and zero is clear. A subsequent `STZ $24` writes zero to the ball position while leaving both flags alone. A branch on zero immediately afterward still sees the result of the load.

## Finding an operand

An **addressing mode** tells the CPU how to interpret the operand bytes. The address it eventually uses for the data is the **effective address**. Several forms can reach the same byte while taking different amounts of code space and time.

| Mode | Example | How to use the operand |
|---|---|---|
| Implied | `INX` | The opcode alone selects X |
| Accumulator | `ASL A` | Shift the byte in A |
| Immediate | `LDA #$40` | Load the byte `$40` |
| Zero page | `LDA $40` | Read `$0040` |
| Zero page indexed | `LDA $40,X`, `LDX $40,Y` | Add the index within zero page |
| Absolute | `LDA $3140` | Read `$3140` |
| Absolute indexed | `LDA $3140,X`, `LDA $3140,Y` | Add the index to the full 16-bit address |
| Zero page indirect | `LDA ($40)` | Follow the pointer at `$0040` |
| Indexed indirect | `LDA ($40,X)` | Add X before following the pointer in zero page |
| Indirect indexed | `LDA ($40),Y` | Follow the pointer in zero page, then add Y |
| Absolute indirect | `JMP ($3140)` | Load PC from the word at `$3140` |
| Absolute indexed indirect | `JMP ($3140,X)` | Load PC from the word at `$3140 + X` |
| Relative | `BNE loop` | If Z is clear, add the signed distance to the following PC |
| Zero page and relative | `BBR2 $40,loop` | On Lynx II, branch if bit 2 at `$0040` is clear |

The assembler can use a **label**, such as `loop`, to name an address. For a relative branch it computes a distance to the label. For an absolute jump it places the address itself in the instruction. Appendix A lists the modes available to each operation.

### Indexing a table

Suppose X holds `$03`. With zero-page indexing, `LDA $FE,X` reads `$0001`. The sum `$FE + $03` is `$0101`, but only eight bits survive. An absolute indexed load with base `$00FE` would read `$0101`. Its encoding is `$BD $FE $00`, while the shorter zero-page form is `$B5 $FE`. Many assemblers choose the shorter form when the base fits in one byte. Check the encoding when the difference matters.

Full address arithmetic wraps at 16 bits. With X still equal to three, the absolute indexed address `$FFFE + X` becomes `$0001`. The carry from computing an address does not change the processor's carry flag.

### Following a pointer

Put these four bytes in zero page. Let X be 2 and Y be 3.

| Address | Byte | Meaning |
|---|---|---|
| `$0040` | `$FE` | Low byte of the first pointer |
| `$0041` | `$31` | High byte of the first pointer |
| `$0042` | `$60` | Low byte of the second pointer |
| `$0043` | `$48` | High byte of the second pointer |

- `LDA ($40)` reads the word `$31FE`, then loads the byte there.
- `LDA ($40,X)` first calculates `$40 + 2 = $42`. It reads the word `$4860` at that location and loads the byte at `$4860`. This form selects one of several pointers.
- `LDA ($40),Y` reads the first pointer and calculates `$31FE + 3 = $3201`. It loads the byte at `$3201`. This form selects one of several bytes in an array.

The parentheses indicate when to read the pointer. An index inside them selects its location. An index outside them modifies the address read from it. Both bytes of a zero-page pointer come from zero page, so the high byte of a pointer starting at `$00FF` comes from `$0000`.

### Jumping through a pointer

`JMP $4800` sets PC directly to `$4800`. `JMP ($4800)` reads a low byte at `$4800` and a high byte at `$4801`, then uses the resulting word as PC. The pointer in `JMP ($31FF)` straddles a page boundary. Its high byte comes from `$3200`. The Lynx advances the full pointer address.

`JMP ($4800,X)` selects a word from a table of destinations. Put consecutive two-byte addresses at `$4800`, `$4802`, `$4804` and so on. X counts bytes, so X must be twice the entry number. For entry 2, X is 4 and the CPU fetches the address from `$4804` and `$4805`. A jump saves no return address.

## Binary arithmetic

The CPU's adder handles eight data bits and one carry input. An unsigned byte represents 0 through 255. In **two's complement**, the same byte represents a signed integer from −128 through 127. If bit 7 is clear the two interpretations agree. If bit 7 is set, subtract 256 from the unsigned value. Thus `$80` means −128 and `$FF` means −1 in signed arithmetic.

### Addition and subtraction

`ADC` adds with carry. With decimal mode clear, the full sum is `A + operand + C`. The low eight bits replace A and the ninth bit goes to C. Use `CLC` before an independent addition. A set V means that adding two numbers of the same sign produced a result with the opposite sign.

`SBC` subtracts with borrow. The difference is `A − operand − (1 − C)`. Use `SEC` before an independent subtraction. A set C after the subtraction means no borrow was necessary. V is set when the inputs have opposite signs and the result has a different sign from the original A. Both instructions set N and Z from the byte left in A.

| Calculation | A afterward | C | V | N | Z |
|---|---|---:|---:|---:|---:|
| `$7F + $01` with C clear | `$80` | 0 | 1 | 1 | 0 |
| `$FF + $01` with C clear | `$00` | 1 | 0 | 0 | 1 |
| `$80 + $80` with C clear | `$00` | 1 | 1 | 0 | 1 |
| `$00 − $01` with C set | `$FF` | 0 | 0 | 1 | 0 |
| `$80 − $01` with C set | `$7F` | 1 | 1 | 0 | 0 |
| `$05 − $04` with C clear | `$00` | 1 | 0 | 0 | 1 |

The first two rows show why the CPU keeps both C and V. In the first row, unsigned 127 plus one fits in eight bits. Signed 127 plus one exceeds the positive limit. In the second row, unsigned 255 plus one needs a ninth bit, while signed −1 plus one is exactly zero.

### Carrying into a second byte

Suppose the word at `$30` is `$12F8` and the word at `$32` is `$020D`. Add them and store the result at `$34`.

```asm
    CLD
    CLC
    LDA $30
    ADC $32
    STA $34
    LDA $31
    ADC $33
    STA $35
```

The low bytes add to `$105`. The CPU stores `$05` and sets carry. The store and the following load leave C alone. The high-byte addition therefore gives `$12 + $02 + 1 = $15`. The result in RAM is `$1505`. The final carry indicates overflow of the full unsigned sum. Z describes only the high byte. To determine whether the whole result is zero, look for a one bit in either byte. The OR operation described below does this in one instruction when one byte is already in A.

For subtraction, start with `SEC` and use `SBC` for both bytes. A borrow in the low byte clears C, causing the high-byte subtraction to subtract one more. The same technique works for longer strings of bytes.

### Comparing two numbers

`CMP`, `CPX` and `CPY` compare A, X and Y respectively with an operand. They form a binary difference without storing it. They ignore the incoming carry and decimal mode. C means the register was at least as large as the operand in unsigned arithmetic. Z means equality. N copies bit 7 of the difference. V remains unchanged.

For unsigned coordinates, `CMP #$A0` followed by a branch on carry set detects a value at or beyond 160. For signed values, N alone can mislead. Comparing `$80` with `$01` produces `$7F`, with N clear, although −128 is less than 1. One way to compare signed bytes is to invert bit 7 of both before an unsigned comparison. Another is to perform a binary subtraction with C initially set and use the exclusive OR of N and V as the signed less-than condition. The latter changes A and requires a fresh V from the subtraction.

## Decimal arithmetic

A **nibble** is half a byte. In packed binary-coded decimal, or **BCD**, each nibble holds one decimal digit from 0 to 9. The byte `$29` represents decimal 29 in BCD and decimal 41 as an ordinary binary number. `SED` selects decimal correction in `ADC` and `SBC`. It leaves the bits already in registers and memory unchanged. Loads, compares, increments, decrements and address calculations still use their usual rules.

A binary nibble carries at 16. A decimal digit must carry at ten. The difference of six explains the correction. With C clear, adding `$29` and `$23` produces a low digit sum of 12. Adding six gives 18, or `$12`. Keep the 2 and carry one into the tens digit. The tens sum is `2 + 2 + 1 = 5`, giving `$52`. If the tens digit also exceeds nine, correct it by adding `$60` and set carry for the next byte.

For subtraction, a borrow from the low digit requires subtracting six from the binary difference. A borrow from the whole byte requires another correction of `$60`. For example, with C set, `$50 − $01` first gives `$4F` in binary. The low digit borrowed, so subtract `$06` to obtain `$49`. C stays set. With `$00 − $01` both corrections apply. The result is `$99` and C clears.

| Decimal calculation | A afterward | C | Z | N |
|---|---|---:|---:|---:|
| 85 + 25 | `$10` | 1 | 0 | 0 |
| 99 + 01 | `$00` | 1 | 1 | 0 |
| 40 + 41 | `$81` | 0 | 0 | 1 |
| 29 − 23 | `$06` | 1 | 0 | 0 |
| 00 − 01 | `$99` | 0 | 0 | 1 |

These examples start with C clear for addition and set for subtraction. After `ADC`, C = 1 means a decimal carry. After `SBC`, C = 0 means a decimal borrow.

N and Z reflect the final corrected byte. N copies bit 7, so 81 sets it even though the decimal quantity is positive. For decimal addition V comes from the signed addition after applying the low-digit carry and before the high-digit correction. For subtraction it comes from the binary difference before decimal correction.

Each decimal `ADC` or `SBC` costs one additional CPU cycle. Use valid digit pairs as inputs. An `INC` on `$09` gives `$0A` even with D set, which is outside the BCD digit range. Clear D with `CLD` when returning to ordinary binary arithmetic.

## Logic and bit operations

**Bitwise** operations combine corresponding bits independently. The ones in a mask mark the positions of interest. For example, `$04` selects bit 2. `AND` keeps a one where both inputs have one. `ORA` sets a bit where either input has one. `EOR` sets a bit where the two inputs differ. All three replace A and set N and Z from the result.

| Instruction | Effect |
|---|---|
| `AND #$04` | Isolate bit 2 in A |
| `AND #$FB` | Clear bit 2 in A |
| `ORA #$04` | Set bit 2 in A |
| `EOR #$04` | Invert bit 2 in A |
| `EOR #$FF` | Invert every bit in A |

`BIT` examines a mask without changing A or its operand. Z is one if the bitwise AND of A and the operand is zero. The immediate form `BIT #$04` affects only Z. A memory form such as `BIT $40` also copies bits 7 and 6 of the memory byte into N and V. Those two bits come directly from memory, even when A is zero.

`TSB` and `TRB` use the ones in A to set or clear bits in memory. Both set Z from the AND of A and the **old** byte. Suppose A is `$0C` and `$40` contains `$A2`. `TSB $40` writes `$AE` and sets Z because none of the selected bits was originally set. A following `TRB $40` writes `$A2` and clears Z because both were set. Both instructions perform a read and a write. Use them on RAM, and consider the independent effects of reading and writing before using either on a device.

### Shifts and rotates

A shift moves every bit one place and sends the bit that falls off the end to carry. A rotate uses the previous carry to fill the vacant position. Each instruction operates on A or a memory byte and sets N and Z from the result.

| Operation | Direction | New bit at the vacant end | New C |
|---|---|---|---|
| `ASL` | Left | Bit 0 becomes zero | Old bit 7 |
| `LSR` | Right | Bit 7 becomes zero | Old bit 0 |
| `ROL` | Left | Bit 0 becomes old C | Old bit 7 |
| `ROR` | Right | Bit 7 becomes old C | Old bit 0 |

For a 16-bit left shift, shift the low byte first and rotate the high byte. If the word at `$30` is `$1281`, `ASL $30` changes the low byte to `$02` and sets C. `ROL $31` brings that one into the bottom of the high byte, giving `$25`. The word is now `$2502`. The final C holds the old bit 15. To shift right with zero fill, do `LSR $31` then `ROR $30`.

## Branches and loops

A conditional branch reads a flag and chooses between the next instruction in sequence and a nearby destination. The branch itself leaves the flags unchanged.

| Flag | Branch if clear | Branch if set |
|---|---|---|
| Zero | `BNE`, unequal after a comparison | `BEQ`, equal after a comparison |
| Carry | `BCC`, unsigned less than after a comparison | `BCS`, unsigned greater than or equal after a comparison |
| Negative | `BPL`, bit 7 clear | `BMI`, bit 7 set |
| Overflow | `BVC` | `BVS` |

`BRA` always branches. Every ordinary branch has a one-byte signed displacement, so the destination can be 128 bytes behind or 127 bytes ahead of the PC **after** the displacement byte. For example, put the following loop at `$2100`.

```asm
    LDX #$03
loop:
    DEX
    BNE loop
```

| Address | Instruction bytes | Effect |
|---|---|---|
| `$2100` | `$A2 $03` | Set X to 3 |
| `$2102` | `$CA` | Decrement X, setting Z if the result is zero |
| `$2103` | `$D0 $FD` | Add −3 to `$2105` when Z is clear |

The displacement is `$2102 − $2105 = −3`, encoded as `$FD`. The branch goes back twice and falls through on the third pass. Starting X at zero would give 256 passes because the first decrement wraps to `$FF`.

### How long does the loop take?

An ordinary conditional branch takes two cycles if it falls through, three when taken within a page and four when taken across a page. For the page comparison, use the PC following the displacement. A branch at `$21FE` with displacement `$FE` goes from the following PC of `$2200` back to `$21FE`. This costs four cycles when taken, although its target is its own opcode. `BRA` uses the taken counts.

The example loop needs two cycles for `LDX`, six for three executions of `DEX` and eight for the branches. The total is 16 CPU cycles. To turn this into ticks, suppose sequential reads are enabled and the bus is free throughout.

| Step | Tick calculation | Ticks |
|---|---|---:|
| Load X | Boundary opcode plus fast literal | 5 + 4 = 9 |
| First decrement | Fast opcode plus fast internal cycle | 4 + 4 = 8 |
| First branch | Two fast fetches plus fast taken cycle | 4 + 4 + 4 = 12 |
| Second decrement | First fetch at the branch target plus internal cycle | 5 + 4 = 9 |
| Second branch | Two fast fetches plus fast taken cycle | 4 + 4 + 4 = 12 |
| Last decrement | First fetch at the branch target plus internal cycle | 5 + 4 = 9 |
| Last branch | Two fast fetches, fall through | 4 + 4 = 8 |

The loop takes 67 ticks, or about 4.19 µs, including its initial load. With fast reads disabled the same 16 cycles take 80 ticks. The extra cycle of a taken branch can be fast, but the cycle for crossing a page always takes five ticks. Every taken branch ends the fast sequence, even one with displacement zero.

Indexed reads have a page rule too. `LDA $21F0,X` takes four cycles within page `$21` and five if X moves the address into page `$22`. Appendix A lists the other instructions affected.

### Single-bit instructions on Lynx II

Lynx II can work on individual zero-page bits using instructions that encode the bit number in the opcode. The number ranges from 0 to 7, with bit 0 the least significant. None of these instructions changes the flags.

| Example | Action |
|---|---|
| `RMB3 $24` | Clear bit 3 of the byte at `$0024` |
| `SMB3 $24` | Set bit 3 |
| `BBR3 $24,loop` | Branch if bit 3 is clear |
| `BBS3 $24,loop` | Branch if bit 3 is set |

`RMB` and `SMB` use two bytes and five cycles. The bit branches use three bytes and take five, six or seven cycles for fall-through, taken within the page or taken across a page, respectively. Their displacement is relative to the PC after all three bytes.

The order of accesses matters for the bit branches. The CPU fetches the opcode and zero-page address, reads the zero-page byte, then fetches the displacement. The data read ends the fast sequence, so the displacement needs five ticks. That fetch does not start a new fast sequence, and the cycle after it also takes five. With the first two bytes eligible for fast reads, the three timings are 23, 28 and 33 ticks before bus pauses.

On Lynx I each of those opcodes acts as a **one-byte** no-operation instruction. The byte after it becomes a new opcode. For instance, `$07 $EA` clears bit 0 of `$00EA` on Lynx II. On Lynx I the CPU executes the one-cycle reserved byte `$07` and then the two-cycle `NOP` encoded by the next byte, `$EA`. Replacing the operand with `$00` would instead execute a software break on Lynx I.

For code intended to run on both machines, use the common instructions. For instance, `LDA $24` followed by `AND #$08` and `BEQ loop` branches when bit 3 is clear. This sequence changes A, N and Z. If choosing code by model, Mikey's hardware revision register at `$FD88` reads `$01` on Lynx I and `$02` on Lynx II with the register page visible.

## The stack and subroutines

The **stack** is a last-in, first-out store. A **push** writes a byte at `$0100 + S`, then decrements S. A **pull** increments S, then reads the byte at `$0100 + S`. The high byte of every stack address stays `$01`. S wraps between `$00` and `$FF`. There is no automatic check for running out of space.

At the start of a program that can discard any earlier stack contents, `LDX #$FF` followed by `TXS` makes the first push go to `$01FF`. Reinitializing S inside a routine loses the route back to its caller.

| Push | Pull | What moves |
|---|---|---|
| `PHA` | `PLA` | Accumulator |
| `PHX` | `PLX` | X |
| `PHY` | `PLY` | Y |
| `PHP` | `PLP` | Processor status |

Pushes leave the flags alone. Pulling A, X or Y sets N and Z from the byte. Pulling P restores the six working flags. When saving more than one register, restore them in reverse order. To preserve both A and the original flags, use `PHP` then `PHA`, and later `PLA` then `PLP`. The final `PLP` restores the flags that `PLA` just changed.

### Why the return address looks one byte short

A **subroutine** is a section of code that can run from several call sites and return to each caller. `JSR` jumps to a subroutine after putting an address on the stack. `RTS` retrieves that address and adds one.

Suppose S is `$FF` and the instruction at `$2300` is `JSR $4800`, encoded as `$20 $00 $48`. The address of the last byte of this instruction is `$2302`. The CPU pushes its high byte `$23` at `$01FF`, then its low byte `$02` at `$01FE`. Now S is `$FD` and execution continues at `$4800`.

If the routine balances its pushes and pulls, `RTS` finds `$02` first and `$23` second. It adds one to `$2302`, so execution resumes at `$2303`. Both call and return take six cycles. Each nested call consumes another two stack bytes until it returns. Reserve space for interrupt entry and the handler's own stack use as well.

## Interrupt entry and return

An **interrupt request**, or IRQ, is a signal that a device needs attention. Mikey combines several requests on one line to the CPU. Setting the I flag masks that line at the processor. A timer can still count and record a request while I is set. The decision to enter a handler and the act of clearing a device request are separate operations.

Suppose the next instruction would be at `$3456`, S is `$FF` and the status saved for a hardware interrupt is `$29`. This means D and C are set, I is clear and the saved bit 5 is one. The vector in RAM is the one installed in Chapter 2, with `$00` at `$FFFE` and `$48` at `$FFFF`.

| Step | Action | Result |
|---:|---|---|
| 1 | Push high byte of the next PC | `$01FF` gets `$34`, S becomes `$FE` |
| 2 | Push low byte of the next PC | `$01FE` gets `$56`, S becomes `$FD` |
| 3 | Push status with B clear | `$01FD` gets `$29`, S becomes `$FC` |
| 4 | Set I and clear D in the working flags | Further ordinary requests are masked, arithmetic is binary |
| 5 | Read the vector low byte then high byte | PC becomes `$4800` |

![Addresses $01FF through $01FD receive $34, $56 and $29. The IRQ vector supplies $4800.](figures/stack.svg)

*Figure 3.1. The stack preserves the interrupted program’s state. The vector supplies the handler address.*

These are the effects of entry, which occupies seven CPU cycles, or 34 ticks before bus pauses. It takes 35 if the low digit of the interrupted address is `$F`. The CPU saves the status **before** changing I and D. The handler can perform binary arithmetic even if it interrupted decimal code. A, X, Y and the memory map remain as they were. If the handler changes any of them, it must restore the values the interrupted program still needs.

`RTI`, return from interrupt, pulls status, then the low and high bytes of PC. It uses the address exactly as stored. In the example S returns to `$FF`, D and C are set again, I clears and execution can resume at `$3456`. Using `RTS` here would take the status byte as part of the address and leave a byte behind.

### A handler for one timer

Suppose Timer 6 is the only enabled interrupt source, the Mikey registers are visible, and the program has reserved and cleared `$25` for a count. Timer 6 uses bit 6 of Mikey's pending register. Writing a one in that position at `$FD80` acknowledges just that request. A handler for this particular arrangement could be

```asm
timer6_handler:
    PHA
    LDA #$40
    STA $FD80
    INC $25
    PLA
    RTI
```

The handler saves A, acknowledges the timer and increments a RAM byte. It leaves X and Y untouched. `PLA` affects N and Z, but `RTI` restores the original flags. The extra push of A brings peak stack use to four bytes including entry. The count wraps after 256 increments. If several timer periods pass while one request remains pending, there may be only one request to acknowledge.

When several devices can request service, inspect the pending bits and handle the appropriate devices. Acknowledge only what has been served. If a condition is still requesting attention when `RTI` restores an unmasked status, the CPU can enter the handler again before the interrupted program executes another instruction. Chapter 4 describes the pending bits and how to clear them.

### When a mask change takes effect

For an ordinary instruction the CPU decides whether a request can be accepted using the interrupt mask before the instruction changes it. It finishes the instruction before entering the handler. The CPU samples the request line at the start of the last cycle, so a request that arrives later waits for one more instruction. This gives several important cases.

- `CLI` with I previously set allows the next ordinary instruction to finish before a pending IRQ is taken. In `CLI`, `INC $24`, `SEI`, a request already pending at `CLI` can therefore see the incremented position and return to `SEI`.
- `SEI` cannot cancel an IRQ already recognized while I was clear. Entry can follow the `SEI` itself.
- `PLP` can change I and has the same delay for a newly unmasked request. `RTI` also checks the restored state on return, so an outstanding request can cause immediate reentry.
- The ordinary no-operation instruction, `NOP` at opcode `$EA`, takes two cycles and allows interrupt entry. The reserved **one-cycle** no-operation bytes do not accept an IRQ at their end. If `CLI` precedes a run of such bytes with a request pending, the first ordinary instruction after that run can finish before entry.

For example, the bytes `$58 $03 $03 $E8 $78` perform `CLI`, two reserved no-operations, `INX` and `SEI`. With a pending IRQ initially masked, the CPU increments X before entering the handler. The saved return address points to `SEI`. Inserting `$EA` immediately after `CLI` allows entry after that `NOP` and before X changes.

### Software break and nonmaskable interrupt

`BRK`, opcode `$00`, enters through the same vector as IRQ even if I is set. The byte after the opcode is a **signature** available for software to interpret. The saved PC skips it. If `$3000` contains `$00` and `$3001` contains `$42`, the saved return address is `$3002`. The saved status has B set. As on IRQ, the CPU sets I and clears D after saving status.

A shared handler can distinguish a break from an ordinary IRQ by examining bit 4 of the saved status. With no additional pushes, `TSX` copies S into X and `LDA $0101,X` reads that byte provided the stack frame has not wrapped. Save any registers the handler must preserve and adjust the offset for its own pushes. For example, push A and then X before executing `TSX`. Now the saved status is at `$0103,X`, the low return byte at `$0104,X` and the high return byte at `$0105,X`. A fresh `PHP` would always give B set and cannot identify how the handler was entered.

A **nonmaskable interrupt**, or NMI, has a separate vector at `$FFFA` and `$FFFB`. The I flag cannot block it. Mikey's normal timer and serial requests use IRQ. The NMI input is separate and has clocked delays between the external signal and the CPU.

## Choosing an instruction sequence

Return to the ball at position 79. A single `INC $24` occupies two bytes and takes five CPU cycles. With binary arithmetic selected, the four instructions below give the same new position.

```asm
    LDA $24
    CLC
    ADC #$01
    STA $24
```

This version occupies seven bytes and takes ten CPU cycles. It also changes A, C and V, which `INC $24` preserves. Suppose a handler increments the same position after the load. The handler writes 80. The main program still has 79 in A, adds one and writes 80 again. One of the two moves has disappeared.

With a single `INC $24` in each routine, the CPU completes one update before starting the other, so the final position is 81. A similar choice on a device register needs a separate analysis. A read may consume data or report status, and a write may issue a command. The first step in choosing the instruction is knowing what the addressed byte represents.

---

[← Memory and bus timing](02-memory.md) · [Contents](README.md) · [Counting time and requesting service →](04-timers.md)
