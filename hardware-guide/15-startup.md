# 15. From reset to the cartridge loader

The CPU cannot fetch instructions directly from the cartridge. At power-up the display has no picture to read, RAM has no reliable contents and the cartridge port has no inherent knowledge of a program's load address. How can the machine start?

Mikey contains just enough code to solve that first problem. This code is the **bootstrap ROM**. It finds a small program at the beginning of the cartridge and places it at a fixed address in RAM. The small program, called a **loader**, can then find the rest of the application.

## Three different starting states

The instant reset ends, the instant the bootstrap finishes and the instant the main program starts are three different events. A timer running at application entry says nothing about whether it ran during reset. A black screen at application entry need not be the color selected by the bootstrap.

| Part | At hardware reset | What can change before the main program |
|---|---|---|
| CPU | IRQ entry disabled, decimal mode clear, PC loaded from the reset vector | ROM and loader use registers, stack and zero page |
| CPU map | `MAPCTL` set to `$00`, both chips and ROM visible | Bootstrap temporarily hides the two register pages. The loader can also replace ROM and vectors |
| RAM | No useful initial data pattern | Bootstrap clears memory and uses scratch space. The loader writes code and data |
| Suzy | Bus permission off, drawing and math idle | Loader can initialize Suzy and build a title picture |
| Mikey timing | Counters stopped, IRQ enables clear, video DMA off | Bootstrap sets up line and frame timing and a visible buffer |
| Serial port | Transmitter ready and empty, receiver empty, open-collector mode off | Software must select open-collector operation for the link |
| Mikey I/O pins | Direction bits clear, power hold on, address strobe low | Bootstrap changes direction and shifts a cartridge address |

Do not infer the contents of A, X, Y, the stack pointer or ordinary RAM from reset. Establish the initial stack pointer before using subroutines in a self-contained startup routine. Replacing the stack pointer inside a routine expected to return would discard the caller's stack position.

## The first two reads

Reset makes the vector window select ROM. The low and high bytes at `$FFFC` and `$FFFD` form `$FF80` in the standard boot ROM. The CPU fetches its first opcode there. The ROM interrupt vector at `$FFFE` also leads to `$FF80`. An early IRQ with that map can restart the bootstrap. The separate ROM NMI vector points to `$3000`.

The first hardware check reads Suzy's revision at `$FC88`. The usual nonzero value leads into initialization. A zero selects a diagnostic path to `$0000`. Four `PLA` instructions provide RAM cycles while their data is discarded. The ROM then writes `$02` to `IODAT` and `$03` to `IODIR`, putting both low pins into output mode. It writes `$03` to `MAPCTL`.

Why hide Mikey while running code inside it? Bit 1 removes the **register page** at `$FD00`. Bit 2 independently controls the **ROM** at `$FE00` and above. Code fetched from ROM can now clear the RAM at `$FC00` and `$FD00` without executing accidental commands. Stores behind the ROM go to RAM as well. A store of zero to `$FFF9` on the last page restores the original map. The clear has already passed both register pages when that happens.

The clear uses the first two zero-page bytes as a pointer. Its first indexed pass begins at offset 3, leaving `$0002` outside that clear. A program should clear its own data areas and preserve the parts of RAM from which it is executing.

## A display before there is a game

The bootstrap establishes a usable display for progress or an error indication. These values also explain why a small loader can inherit a running screen with very little code.

| Function | Ordinary bootstrap settings |
|---|---|
| Line timing | Timer 0 backup `$9E`, control A `$18` |
| Frame timing | Timer 2 backup `$68`, control A `$1F` |
| LCD timing and mode | `PBKUP = $29`, `DISPCTL = $0D` |
| Display RAM | `DISPADR = $2000`, spanning `$2000–$3FDF` |
| Pen 0 | Green `$00`, blue/red `$00`, black |
| Pen 15 | Green `$0E`, blue/red `$3E`, yellow |

The two timers generate a picture without generating ordinary line or frame IRQs. There is no need to run an interrupt handler to keep the picture visible. The CPU can spend its time reading the cartridge. Changing a palette entry to black can hide a previous picture without clearing 8,160 bytes. Restoring the color brings the unchanged pens back.

## What the bootstrap reads

The first page of the cartridge starts with a **boot frame**, a group of protected records that the ROM processes together. This use of *frame* refers to a data format. Each record occupies 51 bytes in the cartridge stream and contributes 50 bytes to the loader in RAM. One leading byte gives the negative of the record count in eight-bit arithmetic.

| First byte | Records | Cartridge bytes including count | Bytes delivered to RAM | Last address starting at `$0200` |
|---|---:|---:|---:|---|
| `$FF` | 1 | 52 | 50 | `$0231` |
| `$FE` | 2 | 103 | 100 | `$0263` |
| `$FD` | 3 | 154 | 150 | `$0295` |
| `$FC` | 4 | 205 | 200 | `$02C7` |
| `$FB` | 5 | 256 | 250 | `$02F9` |

For example, the three-record case consumes `1 + 3 × 51 = 154` reads. On a cartridge with 512-byte pages, the next offset is 154 (`$009A`). The 150 bytes in RAM start immediately after the stack page. This separation lets the CPU call routines and save registers without overwriting the first loader instructions.

The bootstrap copies 256 bytes of its own code and data to `$5000–$50FF`. It calls the routine at `$5000` while processing the protected records. The copy lets the routine change the address bytes in its own instructions as it moves between scratch areas. Thus the CPU already executes some ROM-supplied code in RAM before it jumps to the first cartridge-supplied instruction at `$0200`. The ROM sets the cartridge address data line high before this jump, so restore the required power level for a card that uses switched power.

An invalid initial frame takes the error path. The bootstrap sets up a sprite for the **INSERT GAME** message, writes `CPUSLEEP` to allow drawing, acknowledges completion and tries again. A retry counter eventually releases the power hold if attempts keep failing. At the point where a message appears, the CPU, RAM, display timing and part of the drawing path have all been active. Failure to reach the application and failure to power up are different observations.

![Reset reads a vector to $FF80. The bootstrap transfers the first cartridge frame to RAM at $0200. Loader instructions then move the chosen application to its destination.](figures/boot.svg)

*Figure 15.1. The upper path follows execution from reset into the application. The bootstrap also calls its working copy in RAM before handing control to the loader.*

## What belongs to the loader

Once the CPU is running at `$0200`, continued reads from `RCART0` take bytes from the current stream position. A short loader can copy a larger second stage to a free area and jump there. A second stage can also select a fresh page, read a directory and place several independent files. There is no hardware requirement for a particular file directory, title picture or second stage.

Suppose a loader copies 151 bytes to `$FB68`. The last byte lands at `$FBFE`. This small routine can use the space just below Suzy while it fills lower RAM with the main program. If the main program also extends into the still-running routine, the copy can overwrite its own next instruction. Plan each load with both its destination **and the remaining lifetime of its loader** in mind.

A title picture can be built by loading a palette and drawing a list of sprites. The display then runs from its framebuffer while the loader continues to replace other RAM. A transfer that overwrites that framebuffer can show a rolling band of program bytes. Keep the picture outside the destination or first select a different picture and wait for the display address latch.

## Taking control cleanly

A standalone program can take over in this order.

1. Mask CPU interrupts and clear decimal mode. Establish the stack if the loader has transferred control permanently.
2. Select a known CPU map while executing in an unaffected region. Keep both register pages visible. Set the serial output to open collector before using the cable.
3. Establish output shadows and pin directions. Keep REST available. Finish any live cartridge operation before changing its pins.
4. Stop unrelated interrupt sources and service any active serial conditions. Acknowledge pending IRQs. Finish any old Suzy job before reusing its buffers. If some sources must stay enabled, poll and service them on each wake while CPU interrupt entry is masked.
5. Decide whether to retain the running display. If changing it, prepare the new buffer, palette and timing as in Chapter 5. Avoid using the displayed memory as temporary storage.
6. Stop unused timers and sound channels. Zero the output of each unused channel because a stopped counter holds its old level. Clear stale timer completion. Place valid vectors in RAM before switching to them.
7. Once at least 100 ms has elapsed since power-up, write `$F3` to `SPRINIT`, set the drawing and collision bases and acknowledge completion before the first list.
8. Enable the required sources in Mikey, then allow CPU interrupt entry when the handler can run safely.

This ordering also helps with a software restart. A jump to the beginning of the program leaves the display, timers, serial state, pending requests and cartridge position as they were. A physical reset reestablishes the boot map and starts the ROM again.

---

[← Controls, pins and power](14-board.md) · [Contents](README.md) · [One complete frame →](16-frame.md)
