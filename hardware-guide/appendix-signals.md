# Appendix C. Signals and board connections

A label such as A9 has meaning only at a particular interface. On the CPU it would name bit 9 of a 16-bit address. At the RAM package even a full 16-bit address travels over eight address pins in two steps. On a cartridge A9 may come from a counter or a shift register. This appendix follows the signals from one circuit to another.

## The main board

Mikey receives a 16 MHz crystal reference and supplies the system clock to Suzy. A reset line holds both chips in their initial state while the supply stabilizes. The shared RAM connects to both chips. On a board using two 64K × 4 memories, each package receives the same address and strobes. One holds the bits of one nibble, the other the remaining nibble. A bad bit on the RAM data path can therefore affect code, sound data and pixels. A faulty display data line acts after the RAM read and can leave the program running correctly.

| Signal group | Physical role | Visible consequence |
|---|---|---|
| Eight multiplexed address lines | Select a DRAM row and then a column | A row can stay selected for several column cycles |
| Eight data lines | Transfer a byte between the owner and memory | Two screen pens can travel together |
| RAS and CAS | Active-low row and column strobes | Repeated CAS pulses let page-mode transfers share row setup |
| Write enable | Select a write during a memory cycle | A transfer can replace a full byte even when one pen changes |
| Bus request and bus grant | Let Mikey and Suzy exchange ownership | The display can interrupt a list without ending it |
| Transfer acknowledgment | Indicate when a device access can finish | A CPU read can take extra ticks without extra instruction bytes |

### Following the bus between the packages

On the Lynx II Hayato board, U1 is the later Mikey and U2 is Suzy. Pin numbers in the table follow signal order. For instance, D0 runs between pins 47 and 14. The D wires carry system data. The separate DL wires below carry intensities to the LCD. Keeping these two groups distinct matters when tracing a color from RAM to the panel.

| Signal | U1 | U2 |
|---|---|---|
| System clock | 58 | 3 |
| System reset, active low | 57 | 4 |
| D0 through D7 | 47 down to 40 | 14 through 21 |
| A0 through A7 | 38, 37, 36, 35, 34, 33, 32, 30 | 24 through 31 |
| Row indication, RAS | 53, 51 | 8, 10 |
| Column indication, CAS | 54, 52 | 7, 9 |
| Write enable | 50 | 11 |
| Bus request | 56 | 5 |
| Bus grant | 55 | 6 |

An address appearing on external wires alone does not establish that the RAM has been read. The corresponding memory strobes must occur. The identical address on two successive bus activities need not identify the same destination either. The CPU map and the identity of the bus master matter.

## The cartridge edge

The following numbering puts contact 1 at the right with the cartridge label facing the reader and the contact edge down. The diagram is a signal key. The card socket presents the mating view. Count from the marked end when relating the two.

![Cartridge contacts seen from the label side, with data, page, offset, power and control groups distinguished.](figures/edge.svg)

*Figure C.1. Numbers run from 34 at the left to 1 at the right in this view. The eight page outputs and eleven offset outputs have separate sources.*

Let D mean a bidirectional data bit, P a page bit from the serial-in, parallel-out 74HC164 and O an offset bit from the 74HC4040. The latter is a 12-stage ripple counter. Eleven of its outputs reach the cartridge. The two enables are active low.

| Contact | Signal | Contact | Signal |
|---:|---|---:|---|
| 1 | Logic ground | 18 | O7 |
| 2 | D3 | 19 | P4 |
| 3 | D2 | 20 | P5 |
| 4 | D4 | 21 | P6 |
| 5 | D1 | 22 | P7 |
| 6 | D5 | 23 | P3 |
| 7 | D0 | 24 | P2 |
| 8 | D6 | 25 | P1 |
| 9 | D7 | 26 | P0 |
| 10 | Enable 0, `$FCB2` | 27 | Enable 1, `$FCB3` |
| 11 | O1 | 28 | O8 |
| 12 | O2 | 29 | O9 |
| 13 | O3 | 30 | O10 |
| 14 | O6 | 31 | Supply to the power-control logic |
| 15 | O4 | 32 | AUDIN |
| 16 | O5 | 33 | Logic supply |
| 17 | O0 | 34 | Switched cartridge supply |

The offset wires are sometimes labeled A0–A10 and the page wires A12–A19 on the connector. There is no separate offset wire A11. A 512 KiB memory chip still needs its own A11. Connect P0 to that chip input and P7 to A18. With a 128 KiB chip, P0 instead supplies A9 and P7 supplies A16. This is the physical reason for the different page sizes in [Chapter 13](13-cartridges.md).

On Suzy, the eight cartridge data bits D0 through D7 use pins 42, 40, 38, 37, 39, 41, 43 and 44 in that order. The same lines lead through resistors to A, B, Option 2, Option 1, Right, Left, Down and Up. Pause has a separate path at pin 36. This is why a game can read the direction pad between cartridge transfers without changing the address counter.

A common card ties contacts 31 and 33 together to complete the path supplying the power-control logic. The switched supply on 34 is independent of that connection. A card can keep the power latch operating while the program switches its ROM supply.

## Display connections

It helps to separate three groups of wiring. The first carries **what** to display, the second marks **when** to accept it, and the third supplies the voltages needed to drive the glass. The reference here is the Lynx II Hayato circuit with the 26-contact JP3 ribbon. Component and connector numbering can differ between board assemblies.

| Mikey signal | Package pin or pins in signal order | Destination |
|---|---|---|
| `DL0, DL1, DL2, DL3` | 4, 2, 5, 3 | Four component intensity bits to the panel |
| `CLK1, CLK2, CLK3` | 13, 15, 16 | Left, middle and right driver timing |
| `P1, P2, P3, P4/H` | 68, 66, 64, 67 | Panel timing, with horizontal timing on P4 |

The clock copies at the ribbon have opposite polarities. They are two phases of each driver clock. They carry the same timing information. The driver active at a given moment accepts one four-bit component at a time. The three clock pairs serve the left, middle and right parts of the display. Each region receives all three colors.

| Ribbon contacts | Function |
|---|---|
| 1, 2 | Logic supply |
| 3 | Display blanking signal, `DBL` |
| 4, 5, 6, 7 | P3, P2, P4/H, P1 |
| 8 | Midpoint bias, `VM` |
| 9 | Line timing, `CL2` |
| 10 | Panel drive voltage, `VD2` |
| 11, 12 | First complementary clock pair, B1 then A1 |
| 13, 14 | Second complementary clock pair, B2 then A2 |
| 15, 16 | Third complementary clock pair, B3 then A3 |
| 17, 18, 19, 20 | Four display data lines, `DL1`, `DL3`, `DL0`, `DL2` |
| 21 | Panel reset or rest timing |
| 22, 23, 24 | Panel drive connections `LCD VDD`, `TPR` and `LCD VSS` |
| 25 | Ground on the Hayato C104247 revision 1 circuit. Do not assume this assignment on other panel assemblies |
| 26 | Logic ground |

A line boundary recognized at the ribbon, an edge of P4/H and the start of the first column clock serve distinct purposes. A scope trace labeled horizontal sync needs a probe location before its edges can be compared with the tick counts in [Chapter 5](05-display.md). In particular, changing `PBKUP` can move P4/H without changing the period of the row.

## The controls and audio connectors

On a Lynx II the flexible button membrane brings switch contacts to the main board. The following assignments group the 14 contacts by function.

| Contacts | Signals in order |
|---|---|
| 1 | Power indicator cathode |
| 2, 3, 4, 5 | Left, Up, Down, Right |
| 6, 7 | Power control contacts |
| 8 | Backlight switch |
| 9, 10, 11 | Option 1, Pause, Option 2 |
| 12, 13 | B, A |
| 14 | Switch and indicator supply |

The direction and game switches connect to a common supply when pressed. The power contacts belong to the latch circuit. The two groups share the membrane without sharing the same software interface. Suzy also reuses some switch lines for cartridge data. Series resistors let an enabled memory output establish the data level while a switch is closed.

The four output contributions on the stereo circuit leave U1 at pins 24 and 17 for left low and high, and 11 and 10 for right low and high. The expansion transmitter and receiver leave U1 at pins 22 and 23 and meet on the board. The common line reaches the socket through filtering and series resistance. The pull-up in this circuit is 18 kΩ. Connecting more consoles puts their pull-ups in parallel. For two equal units the effective resistance is 9 kΩ. A transmitter holding the wire low must then sink twice the pull-up current. Cable capacitance and the rise time of a released line also limit the rate and length of a practical link.

The headphone jack and expansion jack both have three main contacts. On the stereo audio path the tip and ring carry left and right signals and the sleeve is the return. On ComLynx the tip carries supply, the ring carries the shared serial data and the sleeve is ground. Socket switches can perform additional jobs independently of the three contacts. The headphone socket disconnects the speaker and the link socket signals plug presence.

## Diagnostic and unused functions

Some addresses have names even though a retail handheld lacks the matching external circuit. Distinguish a bit assignment from an available device.

### Magnetic inputs

The two magnetic input channels have assignments on the odd timers. Timers 1 and 3 form the first pair and 5 and 7 the second. Bit 5 of control A is the mode position. In this arrangement a change on the input would provide an edge indication in bit 7 of `MAGRDY0` or `MAGRDY1`, cleared by reading. The cartridge console has no tape transport, and its normal boot sequence does not select this mode. The ready bytes ordinarily read zero. Keep the mode bit clear when using the timers.

### Parallel interface addresses

The production handheld has no parallel cable port. The allocated addresses describe a separate development interface. Treat them as unused on a handheld, even if a read returns all ones.

| Address | Assignment on equipment with that interface |
|---|---|
| `$FCC0` | Eight indicator outputs, active low |
| `$FCC1` | Reserved |
| `$FCC2` | Parallel direction, handshake and status |
| `$FCC3` | One parallel data byte |
| `$FCC4` | Diagnostic notification |

The parallel status write selects input with bit 7 clear and output with bit 7 set. Bit 6 drives an auxiliary signal toward the other end. On a read, bit 6 senses the remote busy line. In input mode, bit 7 marks an unread byte and clears on a data read. In output mode it marks a byte awaiting acceptance and clears on remote acknowledgment. Changing direction clears that pending indication. An active-low select input can request a nonmaskable interrupt. None of these signals supplies a second serial link on the console.

### Mikey diagnostic controls

The three write-only bytes below group internal controls. The names identify the circuit a field belongs to. They do not specify a complete operating sequence or a reliable alternate video mode. The fast serial clock in [Chapter 12](12-serial.md) is the useful exception for communication. Keep the other fields clear in ordinary operation.

| Bit | `$FD9C`, `MTEST0` | `$FD9D`, `MTEST1` | `$FD9E`, `MTEST2` |
|---:|---|---|---|
| 7 | `ATcnt16`, audio and timer count | Unused | Unused |
| 6 | `ATtest`, audio and timer logic | `Pcnt16`, panel count | Unused |
| 5 | `XCLKENB`, clock control | `REFcnt16`, refresh count | Unused |
| 4 | `UARTTURBO`, 1 MHz serial clock | `VIDtrig`, video trigger | `Vstrobe`, vertical strobe |
| 3 | `ROMsel`, ROM selection | `REFtrig`, refresh trigger | `Vzero`, vertical zero |
| 2 | `ROMtest`, ROM logic | `VIDdmaDIS`, video DMA inhibit | `H120`, horizontal count |
| 1 | `Mtest`, internal logic | `REFfast`, refresh rate | `Hzero`, horizontal zero |
| 0 | `CPUtest`, processor logic | `REFdis`, refresh inhibit | `Vblankef`, vertical blank effect |

In particular, use the normal display latch to change pictures. A control bearing a vertical blank name is insufficient reason to assume that it can safely reload the running address at any pixel. Use `MAPCTL` for CPU memory selection and `DISPCTL` for normal display control.

---

[← Register atlas](appendix-registers.md) · [Contents](README.md)
