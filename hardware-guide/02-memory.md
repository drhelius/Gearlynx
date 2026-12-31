# 2. Memory and bus timing

Suppose the CPU writes `$37` to address `$FE20` and immediately reads that address. Can it get a different byte back even if nothing else has touched memory? Yes. At reset the write goes to RAM and the read comes from the boot ROM. The byte `$37` is still there. One bit in a control register makes it visible.

To follow a memory access, ask three questions. Who is using the bus? Which device responds to this address in this direction? How long does the transfer take?

## One address per byte

The CPU uses 16 bits to select an address and transfers eight bits of data at a time. There are 65,536 possible addresses, from `$0000` through `$FFFF`. The Lynx has that many bytes of physical RAM, or 64 KiB.

Split an address into two bytes. At `$2342` the high byte is `$23` and the low byte is `$42`. All 256 addresses with the same high byte form a **page**. Page `$23` starts at `$2300` and ends at `$23FF`. A 16-bit address wraps from `$FFFF` to `$0000`.

A **word** in the CPU examples is a 16-bit quantity. It occupies two bytes, with the low byte at the lower address. This order is called **little-endian**. If the bytes at `$1200` and `$1201` are `$42` and `$23`, the word there is `$2342`. A word that holds an address is a **pointer**. The CPU can follow this pointer by reading those two bytes and then accessing `$2342`. Each access goes through the address selection circuitry separately.

The lowest two pages have special uses. Instructions can name a location in **zero page**, `$0000` through `$00FF`, with just one address byte. The **stack** occupies page `$01`, from `$0100` through `$01FF`. The CPU saves return addresses and other temporary values there. Both pages are ordinary RAM. Nothing prevents a misplaced video buffer from overwriting the stack.

## Who answers a read or a write?

A set of gates called the **address decoder** uses the address, the read or write signal and the current map settings to select a device. In **memory-mapped I/O**, a device register responds to a memory address. A CPU store can therefore start a calculation or change a color using the same instruction that stores a byte in RAM.

An **overlay** selects another device in place of RAM for some accesses. The RAM still occupies the same physical addresses. Changing the map neither copies bytes nor clears them.

A **vector** is a pointer at a fixed address that tells the CPU where to begin executing after a particular event. An **interrupt** asks the CPU to pause the current program and run a service routine. The CPU can temporarily block, or **mask**, ordinary interrupt requests. A separate nonmaskable interrupt bypasses that control. A **software break** is an instruction that deliberately enters a service routine. Each entry path uses one of the vectors at the top of the CPU map.

| CPU address | Bytes | Read at reset | Write at reset |
|---|---:|---|---|
| `$0000`–`$00FF` | 256 | Zero page RAM | RAM |
| `$0100`–`$01FF` | 256 | Stack page RAM | RAM |
| `$0200`–`$FBFF` | 64,000 | General RAM | RAM |
| `$FC00`–`$FCFF` | 256 | Suzy registers | Suzy registers |
| `$FD00`–`$FDFF` | 256 | Mikey registers | Mikey registers |
| `$FE00`–`$FFF7` | 504 | Boot ROM | RAM |
| `$FFF8` | 1 | RAM | RAM |
| `$FFF9` | 1 | Map control register `MAPCTL` | `MAPCTL` |
| `$FFFA`–`$FFFB` | 2 | Nonmaskable interrupt vector in ROM | RAM |
| `$FFFC`–`$FFFD` | 2 | Reset vector in ROM | RAM |
| `$FFFE`–`$FFFF` | 2 | Interrupt request and software break vector in ROM | RAM |

Mikey contains 512 bytes of boot ROM. The span from `$FE00` to `$FFFF` is 512 addresses wide, but two addresses interrupt the ROM mapping. The CPU always sees RAM at `$FFF8` and always reaches `MAPCTL` at `$FFF9`. This leaves 504 ROM bytes in the main window and six in the vector window. Only those six bytes supply the three vectors.

![The CPU sees two register pages and a ROM region. The last eight bytes include RAM, the map register and three vectors.](figures/map.svg)

*Figure 2.1. The four upper pages at reset. The last eight addresses are enlarged below.*

For example, write `$37` to `$FE20` with `MAPCTL` set to `$00`. A read still gives the boot ROM byte at offset `$20`. Write `$04` to `MAPCTL`. The next read at `$FE20` gives `$37`. Write `$00` to `MAPCTL` again and the ROM byte reappears. The vectors came from ROM throughout.

![A write at $FE20 reaches RAM under both maps. The read source switches from ROM to RAM.](figures/overlay.svg)

*Figure 2.2. Removing the ROM overlay exposes the byte written earlier.*

The register pages work differently. When Suzy is visible, a store at `$FC08` goes to Suzy. It leaves the RAM byte at `$FC08` alone. This is true even for an address where the device ignores the write. To store a byte in that RAM location with the CPU, first hide Suzy.

The cartridge has no window in this map. The CPU reads successive cartridge bytes through Suzy's data ports at `$FCB2` and `$FCB3`. Repeated reads at one port can return successive bytes because the cartridge address counter advances. To run code from a cartridge, the system loads code into RAM.

## Selecting the map

Both chips receive writes to `MAPCTL` at `$FFF9`. Suzy needs just bit 0 to decide whether to respond on page `$FC`. Mikey handles the full map and is the only chip that answers a read of `MAPCTL`. The control byte starts at `$00` on reset.

Each one in a **bit mask** marks a bit of interest. For example, the mask `$08` picks out bit 3. The low four bits written to `MAPCTL` independently remove four overlays. A one exposes RAM. Bit 7 controls the speed of sequential instruction reads, described below. Keep the reserved bits clear when writing.

| Bit | Mask | Write 0 | Write 1 |
|---:|---|---|---|
| 0 | `$01` | Select Suzy at `$FC00`–`$FCFF` | Select RAM for reads and writes |
| 1 | `$02` | Select Mikey at `$FD00`–`$FDFF` | Select RAM for reads and writes |
| 2 | `$04` | Read boot ROM at `$FE00`–`$FFF7` | Read RAM there |
| 3 | `$08` | Read ROM vectors at `$FFFA`–`$FFFF` | Read RAM vectors there |
| 4–6 | `$70` | Reserved | Reserved |
| 7 | `$80` | Allow fast sequential reads | Disable fast sequential reads |

With `$08`, software supplies the vectors in RAM while the boot ROM body remains visible. With `$0C`, both ROM windows give way to RAM and both register pages remain accessible. With `$0F`, every CPU address except `$FFF9` selects RAM. With `$8F`, the CPU sees that same map with fast sequential reads disabled.

Changing the map affects instruction reads too. Code executing at `$FE20` can replace the very bytes it is about to execute by changing bit 2. Place the routine that changes the map and all data it needs in an unaffected region. A routine in the range `$0200` through `$FBFF` stays visible under every map.

### Readback on the two models

Both models take the same actions on a write. On a read, Lynx I returns the byte written. Lynx II returns bits 0–3 unchanged, bits 4–6 high and bit 7 inverted. On Lynx II, a one in bit 7 on a **read** means the fast mode is enabled. A one in bit 7 on a **write** disables it.

| Last write | Lynx I read | Lynx II read | Sequential reads |
|---|---|---|---|
| `$00` | `$00` | `$F0` | Enabled |
| `$03` | `$03` | `$F3` | Enabled |
| `$0C` | `$0C` | `$FC` | Enabled |
| `$83` | `$83` | `$73` | Disabled |
| `$8C` | `$8C` | `$7C` | Disabled |

A **read-modify-write** instruction reads a location, changes the value and writes the result to that location. On Lynx II, even a change confined to bit 0 of `MAPCTL` can reverse the speed setting because the instruction also writes back the other seven bits. The same problem arises if a routine saves a read of `MAPCTL` and later writes it back.

Keep a **shadow**, a RAM byte containing the last value deliberately written. Initialize it when setting a known map. Make changes to that copy and write the complete new byte to `MAPCTL`. If an interrupt routine can change the map too, protect the pair of updates so that the two copies cannot get out of step.

### Installing a vector while ROM is visible

Suppose the CPU is running in low RAM with the register pages visible, ROM selected for both windows and maskable interrupts disabled. The interrupt routine is ready at `$4800`. Place a valid pair of bytes in RAM for each vector that will be used before selecting the RAM vectors.

1. Write `$00` at `$FFFE` and `$48` at `$FFFF`. These writes reach RAM. At this point a CPU read still returns the ROM vector.
2. Finish preparing the other vectors. Bit 3 changes the source of all six bytes together.
3. Put `$08` in the shadow and write it to `$FFF9`. Now a vector read at `$FFFE` and `$FFFF` gives the word `$4800`.
4. Clear any unwanted pending requests in Mikey before allowing maskable interrupts.

If the RAM vector is already live, a request between the two stores could send the CPU to an address made from one old byte and one new byte. Keep the relevant interrupt from occurring during the change. The CPU interrupt mask does not block a nonmaskable interrupt.

A hardware reset selects the ROM vectors again before the CPU reads `$FFFC` and `$FFFD`. Writing a RAM reset vector does not redirect power-up.

## Sharing the same RAM

The display circuits and Suzy use physical RAM directly. A transfer in which hardware accesses memory without the CPU copying each byte is called **direct memory access** or **DMA**. The CPU overlays govern CPU accesses. For instance, a display read at `$FC08` fetches pixel data from RAM even when a CPU write to `$FC08` changes a Suzy register. Hiding a register page does not stop that chip's work.

Chapter 1 counted the 8,160 bytes needed for a screen. Where can we put them?

A buffer starting at `$E000` occupies `$E000` through `$FFDF`, inclusive. The display can read all of it. A CPU routine that clears it with the reset map would write to Suzy and Mikey registers as it passed through pages `$FC` and `$FD`. Putting the buffer at `$DC00` instead moves its last byte to `$FBDF`. The entire buffer now stays accessible to the CPU under every map.

Initialize each RAM value before depending on it. At power-up the physical cells have no useful guaranteed pattern. The boot process also uses RAM before the application starts.

## Registers with side effects

A device can use the same address for two different purposes according to the direction of transfer. At `$FD80`, reading gives the pending interrupt bits. Writing a one in a bit position clears the corresponding request. A routine that reads this register, adds one and writes the result can acknowledge several unrelated requests. Write a mask containing just the bits to acknowledge.

Register width also matters. Some 16-bit Suzy registers clear their high byte when the CPU writes the low byte. For example, to put `$3456` into the video base register, write `$56` at `$FC08` first, then `$34` at `$FC09`. Reversing the stores leaves `$0056`. The two writes are separate events. The hardware can see the intermediate value.

Two addresses that select the same storage are **aliases**. Suzy reads at `$FC40`–`$FC6F` mirror `$FC00`–`$FC2F`. Some writes through the upper range have special arithmetic functions. Writing `$FC55`, for example, starts a multiply. A shared read value does not imply interchangeable write operations. The holes at `$FC30`–`$FC3F` and `$FC70`–`$FC7F` read as `$FF` and ignore writes while Suzy is visible.

Read `SPRSYS` at `$FC92` before using Suzy's shared working registers. Bit 0 indicates sprite work and bit 7 indicates arithmetic work. Accessing the working area at `$FC00` through `$FC83` while either is busy can set the unsafe-access indication in bit 2. This applies to reads as well as writes. A polling loop should read the status register itself.

## How long does a memory cycle take?

At 16 MHz, one system tick lasts 62.5 ns. A normal CPU memory cycle takes five ticks, or 312.5 ns. A fast instruction read takes four ticks, or 250 ns. A **CPU cycle** is one step in an instruction. Some steps read or write a byte and others do internal work. The instruction's cycle count and the elapsed tick count answer different questions.

### Rows, columns and page mode

Dynamic RAM (DRAM) stores charge in cells arranged in rows and columns. To reduce the number of pins, the memory uses the same eight address wires twice. A **strobe** tells the receiving circuit when to use a value on those wires. First the controller presents the row address and asserts the **row address strobe** or RAS. Then it presents the column address and asserts the **column address strobe** or CAS.

Selecting a row brings its cells into the RAM's sensing circuits. While the row stays selected, another column can be accessed by cycling CAS without repeating the row selection. This is the electrical basis of **page mode**. The DRAM row spans 256 bytes. Mikey uses a narrower rule to decide when the CPU can take advantage of a short cycle. It recognizes opportunities from the instruction being executed and the position in the instruction stream. A CPU read from boot ROM can use the same short timing, even though the ROM needs no DRAM strobes.

![RAS stays low while three separate CAS pulses select successive columns.](figures/dram.svg)

*Figure 2.3. A page-mode read sequence. The low portions of RAS and CAS are active. The diagram shows signal order, without specifying setup or hold times.*

An instruction starts with an **opcode** byte identifying the operation. It may have one or two **operand** bytes giving a literal value, an address or a branch distance. Together these bytes form part of the instruction stream. A separate read of the value *at* an address is a data read.

Some internal steps also read the instruction stream. The second cycle of a one-byte instruction reads the byte after the opcode and throws it away. That cycle follows the same rules as a fetch.

A four-tick instruction fetch requires all of the following.

- Bit 7 in the last write to `MAPCTL` is clear.
- The CPU can continue a sequence of instruction reads. The first fetch after an interruption takes five ticks.
- No enabled interrupt request is waiting. While one is, even with interrupts masked in the CPU, only the cycle right after each opcode fetch can be fast.
- The address of the byte being fetched does not end in hexadecimal zero. Every 16-byte boundary forces a normal cycle, even in the middle of an instruction.

A boundary byte starts another run of fast reads. For example, fetching `$200F`, `$2010` and `$2011` during an uninterrupted run costs `4 + 5 + 4 = 13` ticks. All three are in CPU page `$20`. The 16-byte fetch boundary is distinct from a change of CPU page.

### Count each byte

Consider these instructions starting at `$200D`. The first loads a literal into the accumulator, the CPU's main data register. The second replaces it with a byte from RAM. The last is the ordinary two-cycle no-operation instruction. Assume fast mode, a continuing sequence on entry and no competing bus request.

| Address | Byte or action | Purpose | Ticks |
|---|---|---|---:|
| `$200D` | `$A9` | Load a literal | 4 |
| `$200E` | `$37` | The literal itself | 4 |
| `$200F` | `$AD` | Load from a full 16-bit address | 4 |
| `$2010` | `$42` | Low address byte, on a 16-byte boundary | 5 |
| `$2011` | `$23` | High address byte | 4 |
| `$2342` | Read RAM | Data at the specified address | 5 |
| `$2012` | `$EA` | No operation, first fetch after a data read | 5 |
| `$2013` | Internal step | Read the next byte and discard it | 4 |

![The boundary at $2010 and the data read at $2342 affect different cycles.](figures/fetch.svg)

*Figure 2.4. Bar widths follow tick counts. The boundary changes one operand fetch. The data access also changes the following opcode fetch.*

The total is 35 ticks, or 2.1875 µs. With fast mode disabled the same eight CPU cycles take 40 ticks. Moving the code one byte earlier merely moves the boundary from the low address byte to the high address byte. Moving it two bytes earlier puts the boundary at the no-operation instruction, which already needs a normal fetch. That saves one tick.

### When does the sequence end?

A **branch** can change the next instruction address by adding a signed distance called a **displacement**. A taken branch adds the distance. A branch that falls through continues in sequence. A **jump** supplies a destination directly or through a pointer. A **subroutine call** also saves a return address on the stack. Chapter 3 follows each operation in detail.

| Event | Next instruction fetch |
|---|---|
| Another opcode or operand, including a literal | Can be fast across the instruction boundary |
| An internal step that reads the instruction stream again | Can be fast, and so can the next fetch |
| Data read or write, including a register, stack or pointer access | Normal |
| Write to `MAPCTL`, even when enabling fast mode | Normal |
| Relative branch that falls through | Can be fast |
| Taken relative branch with zero displacement | Normal, although the next address follows in sequence |
| Taken relative branch to a different address | Normal at the destination |
| Direct absolute jump | Normal at the destination |
| Jump through a pointer, subroutine call or return | Normal after the pointer or stack accesses |
| Interrupt entry | Normal after the stack and vector accesses |

A few instructions skip bytes or interrupt the instruction stream before fetching the last byte. For software breaks, reserved encodings and bit branches, use the exceptions in [Appendix A](appendix-opcodes.md).

A physical RAM access also needs the right row selected. Display or refresh activity can replace that row. When that happens, allow a full row selection on the next CPU RAM access in addition to the time occupied by the other transfer. The sequence rules alone describe CPU activity on an otherwise available bus.

A repeated absolute load from RAM illustrates why reading nearby data does not improve the timing. Each data read ends the sequence, even if the data shares a page with the code. Away from operand boundaries the next load costs `5 + 4 + 4 + 5 = 18` ticks. An address operand on a boundary makes it 19. An opcode on a boundary adds nothing in this case because the preceding data read already forces five ticks.

## Waiting for a device

For a hardware access the decoder can finish the cycle as soon as the device is ready. A **data transfer acknowledge** signal, often called **DTACK**, tells the controller that the transfer can complete. A device that is already available needs no extra time. If it is busy internally the CPU can wait additional ticks during that same cycle.

Use these figures to budget a single CPU transfer before bus contention.

| Transfer | Ticks including the normal cycle |
|---|---:|
| Normal RAM read or write, normal ROM read, `MAPCTL` access | 5 |
| Eligible sequential instruction read | 4 |
| Ordinary Mikey register or display palette access | 5 |
| Timer register at `$FD00`–`$FD1F` or audio channel register at `$FD20`–`$FD3F` | 5–20 |
| Suzy register write | 5 |
| Suzy register read | 9, or 10–11 below `$FC80` |
| Cartridge data read through Suzy | 15 |

### Why a timer access varies

Mikey services its timers and audio channels in a repeating sequence of 16 ticks. Number the ticks in that sequence from 0 to 15. Timer 0 through Timer 7 have slots 0 through 7. Audio channels 0 through 3 have slots 8, 10, 12 and 14. The remaining odd slots are unused. All registers of a particular timer or channel share its slot.

Take the phase at which the CPU would finish its normal transfer. Count forward to the desired slot, wrapping at 16. The difference is the extra wait. Reaching Timer 6 at phase 6 adds nothing. Reaching it at phase 7 adds 15 ticks. Reaching it at phase 13 adds nine ticks, for a 14-tick data cycle. A change of one tick earlier in the program can therefore change the wait at a register.

### Why a Suzy write needs care

Suzy accepts a write in a five-tick CPU cycle without waiting for its internal destination to acknowledge completion. Ordinary internal placement can take up to six ticks. Separate store instructions normally leave time for this because the CPU must fetch more instruction bytes. Avoid instructions that perform consecutive accesses to Suzy within a single instruction, especially a read-modify-write on a register.

A cartridge write needs a longer interval. The end of the CPU write cycle alone does not guarantee completion at the cartridge. For a conservative schedule, leave 12 clear system ticks after that cycle before another access to Suzy, including a read of an unrelated register. Chapter 13 follows the timing at the cartridge pins.

## Putting the timing together

Dynamic RAM loses charge over time. **Refresh** periodically restores the charge in a row. During visible lines each display burst includes the refresh, so there is no separate charge. In vertical blank, the interval between visible frames, budget four ticks every 256 system ticks across a window two lines long. Chapter 6 gives its limits. With display DMA off, assume one refresh every 256 ticks throughout.

The display has first claim on the bus, followed by refresh, the CPU and Suzy. A bus pause takes time even if the CPU is ready to run. The later chapters on display timing and bus handoff describe when these requests occur.

For an instruction or a short sequence, first count the CPU cycles, including any branch and decimal arithmetic cycles. Call this count `C`. Count the instruction stream cycles that actually get fast timing as `F`. Let `W` be the extra device wait ticks beyond the normal five and `B` the ticks lost to other bus users. Then

```text
elapsed ticks = 5 × C − F + W + B
elapsed microseconds = elapsed ticks / 16
```

For example, a load from a timer at a full 16-bit address takes four CPU cycles. Suppose the opcode starts a new sequence, both address bytes get fast timing, the timer adds nine wait ticks and there is no bus pause. The total is `5 × 4 − 2 + 9 = 27` ticks. The five ticks of the normal data access are already in the four-cycle count.

A loop can run for the same number of instructions on successive frames and still take different amounts of time. Use a hardware timer when an action must occur after a particular interval.

---

[← Inside the Lynx](01-architecture.md) · [Contents](README.md) · [The processor inside Mikey →](03-processor.md)
