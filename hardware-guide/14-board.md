# 14. Controls, pins and power

Turning the console upside down changes three things. The LCD must show the picture in reverse order, the direction pad must make sense to the player, and the player needs a comfortable pair of action buttons. The Lynx solves the first problem in Mikey, the second in Suzy and the third with two pairs of switches wired together.

## Reading the controls

A pressed game switch produces a one in its position. Suzy packs eight signals into `JOYSTICK` at `$FCB0`. It returns Pause separately in `SWITCHES` at `$FCB1`. Both registers are read-only. The following table names physical directions with the console upright and the pad on the left. The two columns describe the same physical contacts at the two settings of the direction reversal bit, `SPRSYS` bit 3.

| Bit | Mask | Direction reversal clear | Direction reversal set |
|---:|---|---|---|
| 7 | `$80` | Up | Down |
| 6 | `$40` | Down | Up |
| 5 | `$20` | Left | Right |
| 4 | `$10` | Right | Left |
| 3 | `$08` | Option 1 | Option 1 |
| 2 | `$04` | Option 2 | Option 2 |
| 1 | `$02` | B | B |
| 0 | `$01` | A | A |

Pressing up and right together gives `$90` with reversal clear. Holding A as well gives `$91`. The two A contacts are electrically equivalent. The same holds for B. A program cannot tell which pair the player is using.

In `SWITCHES`, isolate bit 0 for Pause. Bits 1 and 2 are assigned to the inactive indications for cartridge strobes 0 and 1, with one denoting inactive. They are outside the game switch field. Ignore them and bits 7–3 when checking Pause. The power and backlight controls have separate board circuits.

![Normal and inverted holds. The same screen motion uses opposite physical direction contacts. Two action pairs feed two logical signals.](figures/controls.svg)

*Figure 14.1. Rotate the unit by half a turn and a previously downward contact is now uppermost. The direction reversal bit compensates for this change.*

Use the write shadow of `SPRSYS` to change bit 3. Reading that address and writing back the result can change arithmetic and collision controls. Independently change `DISPCTL` bit 1 and the display start address as described in Chapter 5. Arrange both display changes around a frame boundary. Changing just the direction bit reverses movement while leaving the picture upright. Changing just the display makes controls feel backward.

For portrait play, the program lays out its drawing sideways within the same 160 × 102 memory rectangle. With the unit rotated clockwise as viewed from the front, the physical left contact now points up. With it rotated counterclockwise, the right contact points up. A 90° turn needs a software mapping of both axes. Scan reversal alone can only turn the picture through 180°.

### From a level to a press

A switch reading is a level, so a held button appears in many successive reads. To make one action per press, keep the previous byte in RAM. Compute these masks separately for each register, after discarding its unused bits.

```text
changed  = previous XOR current
pressed  = changed AND current
released = changed AND previous
previous = current
```

If `previous = $81` and `current = $90`, then `changed = $11`, `pressed = $10` and `released = $01`. Up remained held, Right went down and A came up. Pause and an option button can form a command because the program combines two samples. Suzy has no automatic pause command. The two register reads occur at different times. Read both close together and use the same pair of samples throughout an update.

## Five shared signals on Mikey

`IODIR` at `$FD8A` sets the direction of each pin. A one selects output and a zero selects input. Write the output levels through `IODAT` at `$FD8B`. A read of `IODAT` samples the port. The value can depend on the direction, the output latch, an internal timing signal and an attached device.

| Bit | Signal | Ordinary use | Meaning |
|---:|---|---|---|
| 0 | External power | Input | A high indication denotes external power present. The jack switches the battery path |
| 1 | Cartridge address data | Output | Bit shifted into the page register. A low level also enables switched cartridge power |
| 2 | No expansion | Input | High with no ComLynx plug, low with a plug inserted |
| 3 | REST | Output | One passes the display timing signal. Zero holds the output low |
| 4 | AUDIN | Either | Cartridge data or control. An undriven input normally reads high |
| 7–5 | Unassigned | Input | Ignore on reads and keep clear on writes |

The direction register cannot be read back. Keep separate shadows for direction and output. A common starting point for an ordinary read-only cartridge is `IODIR = $0A` and `IODAT = $08`. Bits 1 and 3 are outputs. Cartridge power is enabled, REST can pass, and the other pins are inputs. Change bit 4 only as the cartridge requires. When taking control of a pin, establish the desired output value before enabling its driver.

### A read that can blank the picture

With bit 3 configured for output, its read value is the logical AND of the stored data bit and the current REST timing level. In the interval shown in Figure 5.2, a stored one reads as zero during the two later blank lines and the first visible line. Suppose software reads the port then, changes only the cartridge bit in that copy and writes the byte back. The program has accidentally forced REST low for the rest of the frame.

On Lynx I, keeping the output low for an entire frame can blank the display. A Lynx II with the Hayato revision continues to display under the same condition. Leaving the pin as an input can allow a picture on both. These observations do not establish the response of every board revision or the effect of a very short low pulse. Use output mode with a stored one for normal operation. This keeps software independent of those differences.

The same problem can occur in reverse with AUDIN. A high level read while a cartridge releases the line can turn into an actively driven high when the program changes direction. Build every new control value from the intended outputs. If interrupts can access the same port, keep a shadow update and the corresponding store together.

### Other ways to reach the pins

`SYSCTL1` at `$FD87` controls the main power hold in bit 1 and the cartridge address strobe in bit 0. Keep bit 1 high throughout cartridge access, giving the pair `$02` and `$03`. Writing zero as a convenient way to lower the strobe also removes the power hold. Treat this register as write-only.

The separate `AUDIN` address at `$FD86` assigns bit 7 to an input comparator, a circuit that turns an analog level into a binary value. A high reading can appear as `$80`. Use `IODAT` bit 4 for the direction-controlled cartridge interface. The name shared by the two locations does not make them interchangeable.

## Power paths

Six AA cells in series provide a nominal 9 V from alkaline cells. An external DC plug opens the battery connection. The external-power input gives software a way to choose a power-down policy. It cannot say whether a plug leads to a wall supply or a separate battery pack, or how much charge remains. The startup ROM sets the sense pin to output. Restore input mode before using it.

The on and off switches control a power latch. Pressing On starts the supply. Once the digital circuit is running, Mikey can maintain the on state or release it under software control. The cartridge participates in this path. Ordinary cards connect the supply to a return contact that feeds the power-control logic. A missing cartridge can therefore prevent the supply from latching at all. A card with a working power connection but unreadable data can allow the CPU to start and show a boot error.

![Battery or external input to the power latch and regulator. Digital logic and the panel bias have distinct paths from the backlight inverter. The cartridge closes the power-control path.](figures/power.svg)

*Figure 14.2. Functional power paths. The software power hold, switched cartridge supply and lamp control have different jobs.*

The original switching supply regulates the voltage **between** the logic rails. On boards with regulation in the return path the logic ground sits above battery negative. For example, with 9 V across the source and 5 V across the logic, the two reference points can differ by about 4 V. The label 5 V on a logic rail describes a voltage relative to the circuit's own ground. A ground symbol on the digital side and the battery negative terminal need not be the same node.

A switching transistor controls the current through an inductor in the return path. On the Hayato board, the switch is Q12 and the 100 µH inductor is L15. A diode provides a path for continuing inductor current when the switch changes state. The reservoir capacitors smooth the result. On that board, diode D13 provides a 4.3 V reference. Together with the sensing transistor Q8 it sets a threshold near 5 V. The control circuit changes the drive to Q12 as the rail voltage crosses that threshold. A reset circuit holds the digital system in a known state while its supply rises.

### The display needs more than logic power

Liquid crystal cells control how much light passes through them. A polarizer passes light with a particular orientation of its electric field. One polarizer selects the incoming light. The liquid crystal layer changes its polarization according to the voltage across each cell. A second polarizer, the analyzer, then passes more or less light. Color filters give adjacent cells their red, green and blue roles. Their drivers need a set of bias voltages as well as digital data. The row and column voltages give each selected cell an effective voltage difference. The drive alternates polarity to limit the sustained DC component across the cell. The contrast control changes the electrical operating point of the panel. This changes the apparent contrast and useful viewing angle without rewriting a palette entry.

![Light passes through a polarizer, a liquid crystal layer, color filters and an analyzer.](figures/lcd.svg)

*Figure 14.3. Simplified optical path. Two polarizers convert the voltage-dependent change in polarization into a change in transmitted light.*

A separate inverter drives the fluorescent backlight through a transformer. The lamp provides light behind the liquid crystal cells. A Lynx II can switch the lamp off while the program, sound and display timing continue. A dark lamp, a panel driven with the wrong timing and a picture filled with black pens can look similar to the player. They arise in three different circuits.

### The audio path on the board

The original Lynx has a mono listening path. In the stereo Lynx II circuit each side receives separate pulse trains for the high and low parts of the output code. They represent coarse and fine steps in amplitude. The board buffers and combines them with different resistor weights. Filtering removes much of the switching energy before the signal reaches the volume control. The two sections of the volume control move together.

On the Hayato board a two-channel NJM2073 stage drives the headphones. A resistor network combines left and right for an LM386 stage driving the single 16 Ω speaker. Contacts in the headphone socket disconnect the speaker when a plug is inserted. Equal signals of opposite polarity can therefore remain distinct in headphones and largely cancel in the speaker mix. Pan a sound hard to one side and it can still be heard through the speaker.

## Identifying the hardware

The two chips have independent revision bytes. `SUZYHREV` at `$FC88` reads `$01` on both ordinary models. `MIKEYHREV` at `$FD88` distinguishes the original `$01` behavior from the later `$02` behavior. Use the chip capability that matters to the program. A shell style alone cannot identify every board variation. The neighboring software revision addresses `$FC89` and `$FD89` provide no usable version storage.

| Feature | Lynx I | Lynx II with later Mikey |
|---|---|---|
| Screen data and drawing geometry | 160 × 102, four-bit pens | Same geometry |
| Direction and action switch registers | `$FCB0`, `$FCB1` | Same addresses |
| Headphone path | Mono | Stereo with per-channel routing |
| Backlight | Normally on during play | Separate lamp control |
| Map control readback | Written byte | High middle bits and inverted speed bit |
| Sustained forced-low REST | Picture can blank | Picture continues on the Hayato board |

The CPU chapters describe instruction differences separately. For a program meant to run on both models, the common instruction set, explicit initialization and RAM copies of write-only control bytes avoid most dependencies on reset state or revision.

---

[← Cartridges and saved data](13-cartridges.md) · [Contents](README.md) · [From reset to the cartridge loader →](15-startup.md)
