# 12. The serial port and ComLynx

A Lynx can send a byte and receive the same byte, even with nothing plugged into the serial socket. Receiving a copy of one's own transmission is called an **echo**. The reason is visible in the wiring. The transmitter and receiver connect to the same data line. The receiver listens to the voltage on that line, including the voltage produced by its own transmitter.

Mikey contains a **universal asynchronous receiver/transmitter**, or UART. It takes a byte from the CPU, sends the bits one after another and assembles incoming bits into bytes. **Asynchronous** means there is no separate clock wire between machines. Each machine supplies its own timing. They must agree on the duration of a bit and on the arrangement of bits in a character.

## Three contacts and one data line

The ComLynx socket accepts a plug with a tip, ring and sleeve. Although the connector has the shape of an audio plug, its three contacts carry quite different signals.

| Contact | Signal | Purpose |
|---|---|---|
| Tip | VCC | Supply connection |
| Ring, the middle contact | Data | Both transmit and receive |
| Sleeve | Ground | Common voltage reference |

A separate switch in the socket senses the plug. Set bit 2 of `IODIR` at `$FD8A` to 0 for input. Read bit 2 of `IODAT` at `$FD8B`, called `NOEXP`. A 1 means no plug. A 0 means a plug is present. This tells the program nothing about how many other machines are attached, whether they have power or whether they are listening. A powered-off machine left connected can prevent every machine on the cable from communicating.

The data line has a **pull-up resistor** to +5 V. It rises to a logic 1 when no transmitter pulls it down. An **open-collector** output has two actions. It can switch on a transistor that pulls the line low, or switch the transistor off and let go. To send a 0, pull low. To send a 1, let go.

| Transmitter A | Transmitter B | Level seen by both receivers |
|---|---|---|
| Releases | Releases | 1 |
| Pulls low | Releases | 0 |
| Releases | Pulls low | 0 |
| Pulls low | Pulls low | 0 |

This is a wired AND. A zero from any machine wins. A machine releasing the line for a 1 can discover that another machine is holding it at 0. No second data path exists for a simultaneous reply.

**Set `TXOPEN` before using the cable.** At power-up the transmitter can actively drive the line high. That would put two output drivers in opposition when a second machine pulls low. Writing `$04` to `SERCTL` at `$FD8C` selects open-collector operation with interrupts off. Preserve bit 2 on subsequent control writes, including writes that clear errors.

## Eleven bit times on the wire

The line rests high. A low **start bit** marks the beginning of a character. The next eight positions carry the data, least significant bit first. One extra bit follows, then a high **stop bit**. The eleven positions together form a **frame**. In this chapter a frame on the wire carries one byte, independent of the display frame.

For example, `$53` is `01010011` when written with the most significant bit on the left. Writing `$05` to `SERCTL` fixes the ninth bit at 1. The line then carries the following levels in time order.

![Start low, data 1 1 0 0 1 0 1 0, ninth high, stop high.](figures/uart.svg)

*Figure 12.1. The data goes out low bit first. The ninth bit and the stop bit still occupy separate periods when the voltage stays high.*

Look at the first two data bits. Both are high, so there is no voltage transition between them. The receiver finds the second bit by elapsed time. The same applies to the run of high levels at the end. The next start bit can follow the stop bit immediately.

A frame always contains the ninth position. Mikey can use it for **parity**, a check based on the number of ones in the data, or send a fixed value chosen by the program. The `$04` setting above sends a fixed 0. Turning off automatic parity never shortens a character to ten bit times.

## Choosing the bit rate

One symbol on this binary line carries one bit, so a rate of 62,500 **baud** means 62,500 bits per second. During normal operation Timer 4 supplies pulses to a divide-by-eight circuit. Eight terminal borrows of Timer 4 advance the serial port by one bit time. Both directions use this clock.

For a reloading timer with source period `P` and backup `B`,

```text
bit time       = 8 × (B + 1) × P
baud           = 1 / (bit time in seconds)
character time = 11 × bit time
```

A 1 µs source and a backup of 1 give one borrow every 2 µs and a bit every 16 µs. A complete character occupies 176 µs. Each eleven-bit character delivers eight data bits, so continuous transmission can carry about 5,682 data bytes per second before any packet overhead or pauses.

| Desired baud | Timer 4 source | Backup, decimal | Bit time | Actual baud |
|---:|---:|---:|---:|---:|
| 62,500 | 1 µs | 1 | 16 µs | 62,500 |
| 31,250 | 1 µs | 3 | 32 µs | 31,250 |
| 15,625 | 1 µs | 7 | 64 µs | 15,625 |
| 9,600 | 1 µs | 12 | 104 µs | 9,615.38 |
| 2,400 | 1 µs | 51 | 416 µs | 2,403.85 |
| 1,200 | 1 µs | 103 | 832 µs | 1,201.92 |
| 300 | 2 µs | 207 | 3,328 µs | 300.48 |

To find a setting, divide the timer's input rate by eight times the requested baud, round to the nearest integer and subtract one. Then calculate the actual rate. The ordinary serial range uses backups from 1 through 255. The slowest setting, 255 with a 64 µs source, gives a bit every 131.072 ms, or about 7.63 baud. The ordinary timer rule allows a count of zero, but use at least 1 for the serial backup.

### Setting up Timer 4

| Address | Register | Role in serial timing |
|---|---|---|
| `$FD10` | `TIM4BKUP` | Reload value for later intervals |
| `$FD11` | `TIM4CTLA` | Clock selection, counting and reload |
| `$FD12` | `TIM4CNT` | Live count for the first interval |
| `$FD13` | `TIM4CTLB` | Borrow and completion status |

For 62,500 baud, wait for an idle transmitter and an idle link, then make the following writes.

| Order | Address | Value | Effect |
|---|---|---|---|
| 1 | `$FD8C` | `$04` | Select open collector and disable both UART interrupts. |
| 2 | `$FD11` | `$00` | Stop Timer 4. |
| 3 | `$FD13` | `$00` | Clear its status. |
| 4 | `$FD10` | `$01` | Set a two-clock reload interval. |
| 5 | `$FD12` | `$01` | Set the first count as well. |
| 6 | `$FD11` | `$18` | Enable count and reload on the 1 µs source. |
| 7 | `$FD8C` | `$0C` | Clear old receive errors with the line still open collector. |
| 8 | `$FD8C` | `$04` | Keep the operating controls without the clear command. |

Before starting a new conversation, read `SERCTL`. While bit 6, the receive-ready indication `RXRDY`, is set, read one byte from `SERDAT` at `$FD8D` and check `SERCTL` again. For the nominal 9,600 baud setting, replace both writes of `$01` with `$0C`.

Timer 4 follows the counting rules of Chapter 4. Selector 7 takes clocks from Timer 2, so the bit spacing would then depend on the display timing. Timer 4 has no ordinary timer interrupt. Its interrupt position belongs to the UART. Stopping Timer 4 during normal serial operation stops the progress of a frame, and changing its rate during a character changes the spacing of the remaining bits.

### The fast clock

Bit 4 of `MTEST0` at `$FD9C`, called `UARTTURBO`, selects a separate 1 MHz bit clock. A 1 bypasses Timer 4 and its divide-by-eight stage. A 0 restores normal serial timing. The register reads as `$FF`, so keep the intended write value in RAM and leave unrelated controls at their normal settings.

At 1,000,000 baud a bit takes 1 µs and a frame takes 11 µs, only 176 master ticks. The receiver and transmitter still use the same eleven positions. Both ends need the faster timing. A program that can handle one character every 176 µs can easily fall behind when it has just 11 µs. The electrical rise time of a released line also occupies a larger fraction of each bit.

## Two addresses, four jobs

`SERCTL` has different meanings on reads and writes. Keep a copy of the control byte in RAM. Reading the register, changing a bit and writing it back would turn status flags into commands.

| Bit | Mask | Write `SERCTL` at `$FD8C` | Read `SERCTL` at `$FD8C` |
|---|---|---|---|
| 7 | `$80` | `TXINTEN` enables an interrupt while the transmitter can accept a byte. | `TXRDY` means the transmit holding register is available. |
| 6 | `$40` | `RXINTEN` enables an interrupt while a byte is waiting. | `RXRDY` means received data is available. |
| 5 | `$20` | Reserved. Write 0. | `TXEMPTY` means the transmitter has finished and has nothing queued. |
| 4 | `$10` | `PAREN` selects calculated parity when set or a fixed ninth bit when clear. | `PARERR` indicates an unexpected ninth bit. |
| 3 | `$08` | `RESETERR` clears the receive error and break indications when written as 1. | `OVERRUN` indicates that unread data was lost. |
| 2 | `$04` | `TXOPEN` selects open-collector drive when set. | `FRAMERR` indicates a low level in the stop position. |
| 1 | `$02` | `TXBRK` holds the line low when set. | `RXBRK` indicates a received break. |
| 0 | `$01` | `PAREVEN` selects even or odd parity, or supplies the fixed ninth bit. | `PARBIT` gives the ninth bit received. |

At reset the transmitter is ready and empty, with no received byte or errors. That gives a status read of `$A0`. Writing `$A0` would enable the transmit interrupt and clear the open-collector setting.

All eight bits of `SERDAT` at `$FD8D` carry data. A write supplies the next outgoing byte. A read removes a received byte and updates `RXRDY`. The two sides are independent. If the receiver has nothing ready, reading `SERDAT` can return an old value. A second read of `SERCTL` tells whether another byte is waiting.

## The ninth bit

Even parity makes the total number of ones in the eight data bits and the ninth bit even. Odd parity makes that total odd. The start and stop bits stay outside the calculation.

| `PAREN` | `PAREVEN` | Ninth bit for an even number of data ones | Ninth bit for an odd number of data ones |
|---|---|---|---|
| 0 | 0 | 0 | 0 |
| 0 | 1 | 1 | 1 |
| 1 | 0 | 1 | 0 |
| 1 | 1 | 0 | 1 |

The byte `$53` contains four ones. For even parity, write `$15` to `SERCTL` and the ninth bit is 0. For odd parity, write `$14` and it is 1. The earlier example used `$05`, which forces the bit to 1 for every byte. All three settings keep the open collector enabled and interrupts off.

The receiver exposes the actual ninth bit in `PARBIT`. It evaluates that bit using its own controls. With calculated parity selected it checks the total number of ones. In fixed-bit mode it compares the received bit with `PAREVEN`. Software can use the bit as a tag, for example to distinguish an address from data. A tag different from the fixed value can also raise `PARERR`. Decide how the protocol will treat that indication.

A single changed bit among the nine changes calculated parity. Two changed bits can leave the count even or odd as before. Parity alone cannot establish that the received byte is correct.

The transmitter forms the ninth bit as a byte enters the outgoing shift register. Changing the controls affects subsequent frames, including a byte still being held during a break. It cannot change a bit already sent. For an orderly format change, let the transmitter finish, drain the receiver and agree with the other machines on the new setting.

## Following a byte through the transmitter

The **shift register** sends one bit at a time. A second register, the **holding register**, can wait with the next byte. This allows successive characters to touch on the wire without a CPU write at the exact boundary.

| `TXRDY` | `TXEMPTY` | What the program can do |
|---|---|---|
| 1 | 1 | Write the first byte of a transfer. |
| 1 | 0 | Queue another byte while transmission finishes. |
| 0 | 0 | Do not write another byte. If the line is being held low for a break, clear `TXBRK` to resume. |

Consider an idle transmitter and a line with no other sender.

1. Write `$11` to `SERDAT`. Both transmit flags fall.
2. At about the second bit clock after the write, `TXRDY` rises again. Most of the first frame is still ahead. Write `$22` now to fill the holding register. `TXRDY` falls again.
3. At the end of the first frame the receiver sees the echo of `$11`. The transmitter moves `$22` into the shift register, freeing the holding register. `TXRDY` rises and `TXEMPTY` stays low.
4. The next frame follows immediately. With no third byte, the transmitter finishes and becomes empty. The receiver has also had to handle the echo of `$22`.

Writing `$33` while `$22` is still in the full holding register replaces `$22`. The bytes on the line are then `$11` and `$33`. There is no transmit overrun flag to report the missing byte. The `OVERRUN` flag concerns the receiver.

### Measuring from the CPU write

A write to an idle transmitter can occur anywhere in a bit period. The start of the frame waits for the serial clock. Count successive bit clocks after the write to see the ordering for an isolated byte.

| Bit clock | Event |
|---|---|
| 1 | The transmitter prepares to start. |
| 2 | Start bit and `TXRDY` for the next byte |
| 3 through 10 | Data bits 0 through 7 |
| 11 | Ninth bit |
| 12 | Stop bit and `RXRDY` for the local echo |
| 13 | `TXEMPTY` if this was the only byte |

![For one byte sent from idle, readiness returns on clock 2, the echo arrives on 12 and the transmitter empties on 13.](figures/serialflags.svg)

*Figure 12.2. The numbers in the data cells identify bit positions. The receiver is left unread so its ready signal stays high.*

At 62,500 baud the interval from the write to the echo is therefore roughly 176 to 192 µs, plus any delay before the CPU notices the flag. The isolated byte's empty indication follows about 16 µs later. In a continuous burst there is no fresh startup delay per byte. Consecutive echoes are eleven bit times apart, and the final queued byte can report empty as it finishes. Use the flags directly instead of timing a delay from the write.

Use `TXRDY` to feed the transmitter. Use `TXEMPTY` to decide when to change the baud rate or hand the line to another sender. Neither flag says that the other machine understood the message.

## Receiving without losing bytes

Read `SERCTL` first and save its value. If `RXRDY` is set, read `SERDAT` once. The saved status contains the ninth bit and the indications that were visible for that byte. Reading the data can move another byte into view. Repeat the status check until `RXRDY` clears.

The spacing of local echoes matters. When two echoes arrive with the first still unread, the change from one retained byte to two occurs around 800 µs of separation. Treat this as an approximate transition. It does not give a guaranteed extra storage slot at a particular baud rate.

- At the nominal 9,600 baud setting, eleven bits take 1,144 µs. Two successive local echoes can be waiting without an overrun. A third unread echo causes a loss.
- At 62,500 baud, eleven bits take just 176 µs. Plan on only one unread local echo. A burst left unread can leave just the newest byte and an overrun indication.

The spacing rule above describes local echoes. For characters received from a peer, two unread bytes can be retained. If a third arrives with both still waiting, the first can survive while the newest replaces the second. Treat one character time as the service deadline in either case.

A subtle failure occurs if a sender checks for received data just once each time `TXRDY` rises. The first ready indication comes long before the first echo. Later indications keep pace with the earlier characters. At the end of the burst the program stops feeding the transmitter and waits for `TXEMPTY`. The last echo can replace the one still waiting. Service the receiver while waiting for either transmit flag, and check it again after the last byte.

### What the errors mean

- **Parity error** means the ninth bit disagreed with the receiver's setting. Check the format at both ends.
- **Framing error** means the line was low when the stop bit should have been high. A rate mismatch, overlapping transmissions or a line held low can cause it.
- **Overrun** means a new character arrived without room to preserve all unread data. A byte has already been lost. Clearing the flag cannot reconstruct the message.
- **Received break** identifies a sustained low line. A zero data byte with a missing stop bit is the characteristic pattern. A normally transmitted `$00` ends with a high stop bit and does not produce a break.

Reading data is separate from clearing errors. Record the status before consuming data, since a later character can bring different parity, framing and break indications into view. Overrun remains set until cleared. To clear the indications, write the saved control byte with bit 3 set. Keep the saved copy itself free of this command. Writing bit 3 as 0 leaves errors alone. Clearing errors leaves any waiting data in place.

## Sending a break

Set `TXBRK` while keeping `TXOPEN` set. With all other controls clear the byte is `$06`. The transmitter pulls the line low continuously. Normal frame progress pauses and both transmit flags read low. Every attached receiver sees a low level even if its own transmitter is releasing the line.

For a deliberate break, start with an empty transmitter and allow at least 24 bit times of low level. At 62,500 baud that is 384 µs. A receiver can encounter a missing stop bit before the whole interval has elapsed. Do not rely on a precise count of zero bytes from a break.

A byte written during break can wait in the holding register. The local UART does not produce an ordinary echo of that byte while break is asserted. Clear `TXBRK` to release the line. With a byte held and no earlier frame active, allow about three bit clocks for `TXRDY` to return. The pending byte uses the parity controls in effect when it begins. With nothing held or active, the transmitter can return directly to the ready and empty state.

After a break, discard incomplete messages, drain any unwanted receive data and clear error indications before accepting a new message.

## Interrupts that come back

The UART uses bit 4, mask `$10`, in the interrupt registers. There are two independent reasons for it to request service.

```text
transmit request = TXINTEN AND TXRDY
receive request  = RXINTEN AND RXRDY
serial request   = transmit request OR receive request
```

Both requests are **level-sensitive**. Enabling transmit interrupts on an idle UART can cause an immediate interrupt. A write of `$10` to `INTRST` at `$FD80` clears the pending bit, but Mikey sets it again if either enabled condition remains true. Reading `SERCTL` changes neither condition.

A useful service order is as follows.

1. Save status and drain received bytes, preserving their status. Include local echoes in this work.
2. If the transmitter is ready and a byte is waiting in RAM, write it to `SERDAT`. If the software queue is empty, clear `TXINTEN` in the control copy and write the new controls.
3. Handle any recorded errors. Clear the error flags when appropriate.
4. Write `$10` to `INTRST` after removing or disabling the live requests. Check for fresh work before leaving the handler.

The two enables share one interrupt mask. As long as either enable is set, bit 4 remains connected to the CPU interrupt line. For example, clearing `TXINTEN` while leaving `RXINTEN` set removes the live transmit request, but a pending bit 4 can still interrupt the CPU. The same applies with the directions reversed. Clearing both enables masks bit 4 without erasing it. Acknowledge the pending bit after removing the live reason for the request, even if both enables are now clear.

Acknowledging bit 4 does not read a received byte or make a ready transmitter busy. If a program uses only receive interrupts, `$44` enables them in fixed-zero mode while preserving open-collector operation.

## Sharing the cable

All consoles observe one stream. Suppose two machines start at the same instant, use the same fixed ninth bit and send `$F0` and `$CC`. The data part of the shared frame is `$F0 AND $CC = $C0`. The start, ninth and stop positions can all be valid. Neither receiver necessarily reports an error. If the two machines start at different times, a low data bit from one can also cover the other's stop bit.

Comparing a transmitted byte with its echo can reveal a collision. A matching echo gives less information. Two machines sending the same byte together produce exactly the levels that one sender would produce. Even with different bytes, one sender may already be pulling low at every position the other pulls low.

A reliable exchange gives one machine permission to talk at a time. For example, a controller sends a request containing an address. Only the addressed machine replies. The controller checks the reply length and contents and sets a time limit for the answer. A missing reply then has a defined recovery path. Cable presence alone cannot provide this information.

### A packet example

The RedEye protocol illustrates what software adds above the UART. A **packet** groups several characters into one message. During sign-on the consoles claim player numbers, listen for conflicting claims and retry after different delays. Once they agree on the group, player 0 starts a round. The others transmit in order. A message with no new game data can still tell the group that its sender has kept up.

| Field | Size | Meaning |
|---|---|---|
| Length | 1 byte | Number of bytes in the header and payload together, from 1 through 129 |
| Header | 1 byte | Bit 7 is the sequence bit, bits 6–3 the player field and bits 2–0 the message type. |
| Payload | 0 through 128 bytes | Data whose meaning depends on the message type |
| Checksum | 1 byte | Chosen so the low byte of the sum of the entire packet is `$FF` |

The player field can represent sixteen numbers. Message type 0 announces a claim, 2 coordinates the start, 3 carries data, 4 requests a missing message and 5 carries a resend request to the coordinator. The player field in a request can name its target. The alternating sequence bit distinguishes successive rounds.

For example, player 2 sends two data bytes, `$40` and `$01`, with sequence bit 0. Shifting 2 left three positions gives `$10`. Adding the data message type gives header `$13`. The header and two data bytes give length 3. The first four bytes sum to `$57`, leaving `$A8` for the checksum.

```text
$03  $13  $40  $01  $A8
```

At 62,500 baud this five-byte packet occupies 880 µs. Four machines sending one such packet each need at least 3.52 ms per round. Gaps between senders, retries and CPU delays add to that minimum. These costs explain why a game can benefit from sending a few control bytes and computing the next picture locally on every machine.

---

[← Sound](11-sound.md) · [Contents](README.md) · [Cartridges and saved data →](13-cartridges.md)
