# 13. Cartridges and saved data

Consider four consecutive loads from `$FCB2`. The CPU puts the same address on its bus four times, yet it can receive four consecutive bytes of a program. There are two addresses involved. The CPU address selects a **port** in Suzy. A separate circuit supplies the address seen by the memory chip on the cartridge.

The program chooses a starting region, then reads a stream of bytes. Each access advances the stream. This arrangement works well for copying a picture, a sound or a block of instructions into RAM. Finding a single byte in the middle of a region takes more work.

## Two parts of one address

The Lynx combines an eight-bit **shift register** with an eleven-bit **counter**. The shift register holds a page number. The counter supplies the offset inside the page. A cartridge connects as many of the low counter bits to its memory as it needs. In a 128 KiB ROM, for example, nine counter bits select one of 512 bytes and all eight shift register bits select one of 256 pages.

A cartridge page is a group of bytes selected by this wiring. Its size can differ from a 256-byte CPU page. A **bank** here means the memory selected by one cartridge enable signal. Banks can have different page sizes.

A memory pin called A0 selects adjacent bytes, A1 distinguishes pairs, and so on. The labels in the table refer to the pins on the **memory chip**. Wiring the same shift register to different chip pins changes the size of the page.

| Size of a bank with 256 pages | Bytes per page | ROM address pins from the shifter | ROM address pins from the counter | Offset mask |
|---:|---:|---|---|---|
| 64 KiB | 256 | A15–A8 | A7–A0 | `$00FF` |
| 128 KiB | 512 | A16–A9 | A8–A0 | `$01FF` |
| 256 KiB | 1,024 | A17–A10 | A9–A0 | `$03FF` |
| 512 KiB | 2,048 | A18–A11 | A10–A0 | `$07FF` |

Let `P` be the number of bytes per page, a power of two. For a bank with 256 pages the selected address, counted from the beginning of that bank, is

```text
address = page × P + (counter AND (P − 1))
```

The counter ranges from `$000` through `$7FF`. It returns to zero after 2,048 increments. On a smaller bank the connected low bits repeat sooner. With 512-byte pages, counter values `$000`, `$200`, `$400` and `$600` all select the first byte of the same page. **There is no carry from the counter to the page register.**

The same principle applies to memory with fewer pages. If only six low page bits reach the chip, page numbers `$00`, `$40`, `$80` and `$C0` select the same physical page. These repeated addresses are called mirrors.

## Which chip controls which signals?

Mikey supplies the serial data and clock used to load a page. Suzy supplies the byte-wide data path and two cartridge enable pulses. A short control pulse that tells another circuit when to act is called a **strobe**. There are two different jobs for strobes here. The address strobe loads one page bit. A data strobe transfers one byte and advances the counter.

| Address | Register and bits | Cartridge function |
|---|---|---|
| `$FD87` | `SYSCTL1` bit 0 | Address strobe. The rising edge shifts in one page bit. A high level holds the counter at zero. |
| `$FD87` | `SYSCTL1` bit 1 | Power hold for the console. Keep it set during cartridge operations. |
| `$FD87` | `SYSCTL1` bits 7–2 | Leave clear for normal page selection. |
| `$FD8A` | `IODIR` bit 1 | Set to 1 to drive the page data line. |
| `$FD8B` | `IODAT` bit 1 | Page data bit. A low level also turns on the switched cartridge supply. |
| `$FD8A` | `IODIR` bit 4 | Set for output on the auxiliary line `AUDIN`, clear for input. |
| `$FD8B` | `IODAT` bit 4 | Set the auxiliary output or sample the auxiliary input. Its use depends on the cartridge. |
| `$FCB2` | `RCART0` bits 7–0 | Read or write one byte with data strobe 0. |
| `$FCB3` | `RCART1` bits 7–0 | Read or write one byte with data strobe 1. |

Keep both chip register pages visible in `MAPCTL`. If RAM replaces Suzy, a load from `$FCB2` simply reads the same RAM byte each time. If RAM replaces Mikey, the instructions intended to shift the page number never reach the address generator.

`SYSCTL1` and `IODIR` are write-only. Reads return `$80` and `$FF`, respectively. Keep the intended register values in RAM. Also keep a copy of the value written to `IODAT`, because reading that address can return the levels on input pins and the current display timing signal. Chapter 14 covers the other pins. In particular, keep the display's `REST` output enabled and high in the output copy while manipulating cartridge bits.

### The two power controls

Bit 1 of `SYSCTL1` keeps the machine powered. The usual values for a page shift are `$02` for strobe low and `$03` for strobe high. Writing `$00` to lower the strobe would also release the power hold.

Bit 1 of `IODAT` has a different purpose. A cartridge can use a switched supply that is active when this bit is **low**. The supply then switches as the program sends the eight page bits. Complete the shifts together and return the data line low before transferring bytes, even if the last page bit was a 1. A cartridge wired to the unswitched supply does not depend on this final level.

## Loading a page number

Set the address strobe low and make the page data pin an output. For each page bit, beginning with bit 7, perform three writes.

1. Put the bit on `IODAT` bit 1. Leave the other output bits as they were.
2. Write `$03` to `SYSCTL1`. The change from 0 to 1 on bit 0 shifts the old page left one place, drops its old bit 7 and brings the new bit into position 0. The counter is reset.
3. Write `$02` to `SYSCTL1`. This releases the counter and prepares the strobe for the next rising edge.

After all eight shifts, drive `IODAT` bit 1 low with the strobe still low. The first byte access now uses offset zero. Changing the data pin with the strobe low leaves the stored page alone.

For example, page `$A6` has bits `10100110`. The following table starts with an old page of `$00`. It assumes the other `IODAT` outputs contribute `$08`, so a 1 on the data line makes `$0A`.

| Rising edge | Bit sent | `IODAT` before edge | Page after edge |
|---:|---:|---|---|
| 1 | 1 | `$0A` | `$01` |
| 2 | 0 | `$08` | `$02` |
| 3 | 1 | `$0A` | `$05` |
| 4 | 0 | `$08` | `$0A` |
| 5 | 0 | `$08` | `$14` |
| 6 | 1 | `$0A` | `$29` |
| 7 | 1 | `$0A` | `$53` |
| 8 | 0 | `$08` | `$A6` |

![Data bits 1 0 1 0 0 1 1 0 are sampled on successive rising strobes.](figures/shift.svg)

*Figure 13.1. Each dot marks a shift. Page values below each pulse are the values after its rising edge.*

Any previous page gives the same final result after eight edges. Sending fewer bits leaves some earlier bits in the register. A ninth edge shifts the newly selected page again.

The edge and the level have separate effects. Writing `$03` twice without a low interval shifts only once. Leaving the strobe high keeps the counter at zero, so successive reads repeat the first byte. Pulsing the strobe to rewind a stream also shifts the page. To rewind to a known page, send all eight bits again.

## Transferring bytes

A read from `RCART0` makes Suzy activate one chip enable. A read from `RCART1` activates the other. The selected chip drives eight data wires together. At the end of the strobe the counter increments by one, provided the address strobe is low.

![A 128 KiB ROM takes eight address bits from the page register and nine from the counter.](figures/cart.svg)

*Figure 13.2. The address strobe loads the page register and resets the counter. Only the offset changes on a normal byte transfer.*

The two banks **share the page register and the counter**. No bank has its own saved position. If the two banks have the same size, the following accesses after a page load visit these offsets.

| CPU operation | Bank | Offset used | Counter afterward |
|---|---:|---:|---:|
| Read `$FCB2` | 0 | 0 | 1 |
| Read `$FCB2` | 0 | 1 | 2 |
| Read `$FCB3` | 1 | 2 | 3 |
| Write `$FCB3` | 1 | 3 | 4 |
| Read `$FCB2` | 0 | 4 | 5 |

A write to a ROM leaves its contents unchanged but still advances the counter. An access using an unconnected strobe also advances it. An empty bank can read as `$FF`, which is also a perfectly valid stored byte. A single such read tells little about the cartridge.

### How a read reaches the CPU

The cartridge shares eight of Suzy's switch input lines. A ROM output can drive a 0, drive a 1 or disconnect electrically. The third state is called **high impedance**. When the ROM is idle, Suzy can read the switches. During a ROM access the selected chip drives the lines. Resistors in the switch paths let the memory levels take precedence even with a button pressed.

Suzy delays the data acknowledgment to Mikey while the selected ROM responds. Near the end of the access Suzy passes the byte to Mikey and releases the acknowledgment. It then disables the chip, allowing the lines to return to switch duty. This also keeps the cartridge from driving a transfer to main RAM.

| Part of the read | Duration at 16 MHz |
|---|---:|
| CPU bus cycle for the cartridge data read | 15 ticks, 937.5 ns |
| Nominal ROM access interval inside it | 7 ticks, 437.5 ns |
| Time available for the memory at the cartridge pins | About 392 ns |

The interval at the pins is shorter because the signals take time to travel through the circuits. The 15 ticks cover the data access alone. An instruction such as `LDA $FCB2` must also fetch its opcode and two address bytes.

### How a write differs

A store to a cartridge port gives Suzy the byte to drive. Whether a chip stores it depends on the board wiring and its write-enable state. The same address selection and final counter advance apply.

The CPU completes its five-tick write to Suzy without waiting for the external operation to finish. This is a **blind write**. The data must already be stable as the cartridge strobe begins and must remain stable briefly after it ends.

| Part of the write | Ticks | Time |
|---|---:|---:|
| Data stable before the strobe | 2 | 125 ns |
| Strobe active | 9 | 562.5 ns |
| Data held after the strobe | 1 | 62.5 ns |

The sequence occupies 12 ticks. Accessing any Suzy register during this interval can disturb the write. A simple conservative scheduling rule is to leave 12 clear ticks after the CPU's write completes before touching Suzy again. RAM instructions can occupy the gap. Include any Suzy access made by an interrupt handler when checking this timing.

![Data remains stable through two setup ticks, nine active ticks and one hold tick.](figures/write.svg)

*Figure 13.3. Timing at the cartridge during a write. The enable line is active low.*

## Finding a byte and crossing a page

Suppose a table begins at byte address `$14DFC` in a 128 KiB bank. Its pages hold 512 bytes, or `$200`. Divide the address by the page size.

```text
page number = $14DFC ÷ $200, ignoring the remainder = $A6
page base   = $A6 × $200                           = $14C00
offset      = $14DFC − $14C00                      = $1FC
```

Load page `$A6`. There is no register for writing `$1FC` into the counter. Read and discard 508 bytes. The next four reads give the bytes at `$14DFC`, `$14DFD`, `$14DFE` and `$14DFF`. The counter is now `$200`. All nine counter bits connected to this ROM are now zero.

A fifth read would give byte `$14C00`, the beginning of the old page. To continue the table at `$14E00`, shift in page `$A7` before that read. Its offset starts at zero.

For a general transfer, keep the current page, offset and number of bytes still needed in RAM. Copy the smaller of the remaining length and the space left on this page. If data remains, select the next page and continue at zero. At page `$FF` the next eight-bit page number wraps to `$00`. Moving into another bank requires an explicit choice of port or bank control.

The access cost favors arranging frequently used data near the beginning of a page. Placing the first item of a table at offset zero eliminates the initial discarded reads. Keeping several items in the order in which the program needs them lets one transfer collect them all.

Give a transfer exclusive use of the cartridge ports. An interrupt handler that reads even one byte moves the position for the interrupted code. Merely saving the CPU registers cannot preserve a cartridge position. A program that needs to resume after another cartridge operation must know which bank and page to select and how many bytes to skip.

## ROM, RAM and the auxiliary pin

A full bank can use all 19 address bits, giving 524,288 bytes. Two independent chip enables can therefore select up to 1 MiB with the basic address generator. A cartridge need not populate both banks. It can contain ROM on one strobe and writable memory on the other.

Ordinary RAM loses its contents when power is removed. **Nonvolatile RAM**, or NVRAM, keeps them between sessions. A board can supply backup power to RAM for this purpose. The CPU still transfers bytes through a cartridge port. The way the chip retains those bytes is separate from the way Suzy selects them.

For example, an 8 KiB save bank on `RCART1` can have 256 pages of 32 bytes. Only five counter bits reach that RAM. With page `$23` and counter `$047`, the selected RAM address is `$23 × 32 + 7 = $0467`. A 512-byte ROM page on `RCART0` would see the full offset `$047` at that same instant. An access to either one changes the next address for both.

### Different uses of AUDIN

The name **AUDIN** comes from an audio input. On the cartridge connector it is an auxiliary signal whose function depends on the board. The program can drive it or read it through bit 4 of Mikey's I/O port.

| `IODIR` bit 4 | `IODAT` bit 4 | Effect |
|---:|---|---|
| 0 | Read | Sample the external signal. An undriven input normally reads high. |
| 1 | Write 0 | Drive the signal low. |
| 1 | Write 1 | Drive the signal high. |

A read in output mode reflects the driven value. Switch to input before expecting a reply. The separate register also named `AUDIN` at `$FD86` reports an input comparator on bit 7. A high level gives `$80`. Bits 6–0 carry no cartridge data and the register ignores writes. Use `IODAT` bit 4 for serial save data.

A board can use the auxiliary signal in several ways.

- It can control the read or write direction of a RAM chip. Set the direction level required by the board before issuing the strobe. A board with a high read-enable signal needs it high for reads and low for writes.
- It can select an additional group of memory chips. In that arrangement a driven low selects the base banks, and a driven high selects the alternate banks.
- It can carry data in both directions for a small serial memory. The following sections describe that circuit.

These are wiring choices. Driving a bank select on one board can send a data bit or change write permission on another. Ordinary ROM boards may ignore the line altogether.

| Auxiliary bank select | `RCART0` | `RCART1` |
|---:|---|---|
| 0 | Bank 0 | Bank 1 |
| 1 | Bank 0A | Bank 1A |

With four fully populated 512 KiB banks this arrangement reaches 2 MiB. The extra selection comes from the cartridge wiring. Changing `AUDIN` leaves the page and counter in place. A strobe that does not decode that extra line can reach the same chip at either level.

## A serial EEPROM on the cartridge

An **electrically erasable programmable read-only memory**, or EEPROM, retains data without power. A small serial EEPROM can save a few values using very few connections. Unlike parallel RAM, it expects a command and an address sent one bit at a time. Writing takes longer than reading because the device must change the stored charge in its cells.

A common Lynx circuit uses a 93C-series memory. A **chip select** input, `CS`, tells the memory to listen. A **serial clock**, `CLK`, tells it when to take a bit. The memory has a data input `DI` and a data output `DO`. They share the cartridge's `AUDIN` connection, so one end must release the line when the other end takes over.

| Cartridge connection | EEPROM connection | How the program controls it |
|---|---|---|
| Counter bit 7, A7, contact 18 | `CS` | High selects the chip. Low ends the current command. |
| Counter bit 1, A1, contact 11 | `CLK` | A rising edge clocks one bit while selected. |
| `AUDIN`, contact 32 | `DI` and `DO` | Drive command and write bits through `IODAT` bit 4. Change to input to receive data or ready status. |
| Supply and ground | VCC and ground | Power and voltage reference |

The important economy is that the EEPROM needs no extra clock register. The cartridge counter already has two outputs that change at useful rates. A byte access to a cartridge port moves both signals according to the new counter value. The eight bits read from the port are incidental. The EEPROM data bit travels on `AUDIN`.

### Making a clock from four byte accesses

Pulse the address strobe high and then low to clear the counter. This also shifts a page bit, so the previous ROM position is lost. Now make 128 accesses to a cartridge port. A simple choice on a ROM bank is to read `RCART0` and discard the results. At count `$080`, bit 7 has risen and bit 1 is low. The chip is selected and ready for a command.

| Counter after access | A7, chip select | A1, clock | Event |
|---|---:|---:|---|
| `$07F` | 0 | 1 | Chip still deselected |
| `$080` | 1 | 0 | Chip selected |
| `$081` | 1 | 0 | Clock remains low |
| `$082` | 1 | 1 | First rising edge |
| `$083` | 1 | 1 | Clock remains high |
| `$084` | 1 | 0 | First full clock completed |
| `$085` | 1 | 0 | Clock remains low |
| `$086` | 1 | 1 | Second rising edge |

![Counter bit 7 goes high at $080. Bit 1 rises at $082 and $086.](figures/eeprom.svg)

*Figure 13.4. The EEPROM receives one clock per four cartridge accesses. Equal horizontal steps here count accesses, regardless of CPU delay.*

To **send one bit**, drive it on `AUDIN` before making four more port accesses. The second access raises the clock. The fourth lowers it. Keep the bit steady for the group. To **receive one bit**, make the same four accesses with `AUDIN` set to input, then read `IODAT` bit 4. Reading `IODAT` itself does not move the counter.

From `$080` through `$0FF`, the chip sees 32 rising edges. At `$100` it is deselected again. Even a 13-bit command followed by 16 data bits fits in this window. Usually the program ends the command earlier by pulsing the address strobe. A single unexpected cartridge access changes the clock phase for every remaining bit.

## Memory size and organization

A serial memory can be organized as eight-bit bytes or sixteen-bit words. Its address selects one complete unit. The same capacity has twice as many byte addresses as word addresses. In byte organization one more address bit is needed and the data field is eight bits shorter.

| Part | Capacity in bytes | Word organization | Word address bits | Byte organization | Byte address bits |
|---|---:|---|---:|---|---:|
| 93C46 | 128 | 64 × 16 | 6 | 128 × 8 | 7 |
| 93C56 | 256 | 128 × 16 | 7 | 256 × 8 | 8 |
| 93C66 | 512 | 256 × 16 | 8 | 512 × 8 | 9 |
| 93C76 | 1,024 | 512 × 16 | 9 | 1,024 × 8 | 10 |
| 93C86 | 2,048 | 1,024 × 16 | 10 | 2,048 × 8 | 11 |

These counts describe the bits that select a location. Use the command width required by the fitted part, including any leading unused address position it requires. A part can have its organization fixed internally or selected by a connection on the board. Changing the number of clocks in software cannot change that wiring.

## Sending a command

Begin with `CS` low. Select the EEPROM as described above. With `AUDIN` configured as an output, send a start bit of 1, two operation bits and the address field, all **most significant bit first**. Leading zero clocks before the start bit do not start a command. After the start bit, every clock has a position. A missing leading zero in the address shifts the boundary between the command and its data.

| Start | Operation | Address field | Following data | Action |
|---|---|---|---|---|
| 1 | `10` | Location | From the EEPROM | `READ` reads one location. |
| 1 | `01` | Location | To the EEPROM | `WRITE` programs one location. |
| 1 | `11` | Location | None | `ERASE` returns one location to all ones. |
| 1 | `00` | Begins with `00` | None | `EWDS` disables erase and write. |
| 1 | `00` | Begins with `11` | None | `EWEN` enables erase and write. |
| 1 | `00` | Begins with `01` | One data unit | `WRAL` is the write-all command on parts that support it. |
| 1 | `00` | Begins with `10` | None | `ERAL` is the erase-all command on parts that support it. |

For operation `00` the first two bits of the address field select the extended command. Supply the rest of the address field too, normally as zeros. Write permission is disabled at power-up. It remains enabled across separate commands after `EWEN` until `EWDS` or removal of power. An erased location reads as `$FF` in byte mode or `$FFFF` in word mode.

### Reading a word

Take a 93C46 organized as 64 words. Read word `$12`, decimal 18. The address occupies six bits, `010010`. The command takes nine clocks.

```text
start   READ   address
  1      10     010010
```

1. Reset the counter and lower the address strobe. With `AUDIN` still an input, set `IODAT = $08` to enable `REST` and hold page data low. Make 128 cartridge reads to select the EEPROM. Set `IODIR = $1A` for the command, assuming the only other outputs are page data and `REST`. Send a 0 with `IODAT = $08` and a 1 with `IODAT = $18`.
2. Send the nine command bits, four cartridge reads per bit. The counter moves from `$080` to `$0A4`.
3. Release `AUDIN` by clearing bit 4 of `IODIR`, giving `$0A` in this example. The device already presents a leading zero, called the dummy bit. Leave it out of the result without issuing an extra clock.
4. For each of 16 data bits, produce a full clock with four more reads and then sample `IODAT` bit 4. Shift the result left one place and insert the sampled bit at the low end.
5. The counter is now `$0E4`. Pulse the address strobe to deselect the EEPROM. Restore the normal I/O settings and reload the ROM page if needed.

If the returned bits are `1010 0101 0011 1100`, the word is `$A53C`. The most significant bit arrived first. To keep the word in ordinary CPU byte order, store `$3C` at the lower RAM address and `$A5` at the next address.

In byte organization the same 93C46 takes seven address bits. Reading byte `$12` uses `1 10 0010010`, then eight data clocks. The same numeric address selects a different amount of storage.

### Writing and checking a word

For the same word-organized 93C46, write `$A53C` to word `$12`. The complete transaction consists of several selections of the chip.

| Selection | Bits sent in time order | Purpose |
|---|---|---|
| 1 | `1 00 110000` | Enable writing. |
| 2 | `1 01 010010 1010010100111100` | Select the word and supply the sixteen data bits. |
| 3 | No command while polling | Release the data line and wait for ready. |
| 4 | `1 00 000000` | Disable writing. |
| 5 | `1 10 010010` | Read the word back and compare it with `$A53C`. |

End each command by taking `CS` low. For the write, send the data immediately after the address while the same selection remains active. After the final bit, deselect the device to let it complete programming. To check for completion, release the data line, select the device again and read `IODAT` bit 4 without clocking further command bits. Low means busy and high means ready. These polls need no cartridge port accesses once the chip is selected. When ready, take `CS` low again before selecting the chip for `EWDS`.

Use a time limit for the wait. The write takes a physical programming interval, so a fixed count of CPU instructions or status reads is a poor measure of completion. A high level from an absent or disconnected chip can look like ready. The readback establishes whether the requested data is actually there.

To erase just this word, use `1 11 010010` in the second selection with no data field. Keep the enable, completion check and disable steps. The expected readback is now `$FFFF`.

## Returning to the ROM stream

An EEPROM operation changes the page register, advances the cartridge counter many times and reverses the direction of a shared pin. Treat returning to the program data as a fresh cartridge selection.

1. Lower EEPROM chip select by resetting the cartridge counter and release the address strobe.
2. Restore the intended direction and value of `AUDIN` for the ROM or RAM bank.
3. Shift the required page number into the address register and leave the page data line low.
4. Discard bytes up to the saved offset, then resume the transfer through the correct port.

If a stream resumes at the wrong place, first check whether the error is a whole page, a repeated first byte or a small displacement. A whole-page error points to the shifted bits or bank selection. A repeated first byte suggests the strobe is still high. A small displacement often means another access advanced the shared counter.

---

[← The serial port and ComLynx](12-serial.md) · [Contents](README.md) · [Controls, pins and power →](14-board.md)
