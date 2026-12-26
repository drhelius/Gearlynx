# Appendix B. Register atlas

Use this appendix when the address is known. The chapter links lead back to the circuit and its operation. An address always refers to the CPU view with the corresponding chip visible. Display and sprite transfers at these same numerical addresses reach physical RAM.

**R** means read, **W** means write and **R/W** means both. **Split** means the two directions have different functions. A value returned by a read from a write-only port gives no reliable information about the last write. For the holes in the map, use only the behavior explicitly described. A spare address makes a poor place to store a variable.

## Suzy, page `$FC`

### Working words

All the words below are R/W when idle. Each row gives the low byte address, the high byte address and the low byte of the corresponding alias. A low-byte write clears the matching high byte. Work through the first two columns for [drawing](09-drawing.md). In the alias column, only the rows with lettered operands or results have defined uses for [arithmetic](07-arithmetic.md). In either range, wait for both busy bits to clear.

| Low | High | Alias low | Name | Role |
|---|---|---|---|---|
| `$FC00` | `$FC01` | `$FC40` | `TMPADR` | Temporary address |
| `$FC02` | `$FC03` | `$FC42` | `TILTACUM` | Tilt accumulator |
| `$FC04` | `$FC05` | `$FC44` | `HOFF` | Horizontal window origin |
| `$FC06` | `$FC07` | `$FC46` | `VOFF` | Vertical window origin |
| `$FC08` | `$FC09` | `$FC48` | `VIDBAS` | Destination picture base |
| `$FC0A` | `$FC0B` | `$FC4A` | `COLLBAS` | Collision array base |
| `$FC0C` | `$FC0D` | `$FC4C` | `VIDADR` | Working picture address |
| `$FC0E` | `$FC0F` | `$FC4E` | `COLLADR` | Working collision address |
| `$FC10` | `$FC11` | `$FC50` | `SCBNEXT` | Next list entry |
| `$FC12` | `$FC13` | `$FC52` | `SPRDLINE` | Row pointer, aliases D and C |
| `$FC14` | `$FC15` | `$FC54` | `HPOSSTRT` | Starting x, aliases B and A |
| `$FC16` | `$FC17` | `$FC56` | `VPOSSTRT` | Starting y, aliases P and N |
| `$FC18` | `$FC19` | `$FC58` | `SPRHSIZ` | Horizontal size |
| `$FC1A` | `$FC1B` | `$FC5A` | `SPRVSIZ` | Vertical size |
| `$FC1C` | `$FC1D` | `$FC5C` | `STRETCH` | Size change |
| `$FC1E` | `$FC1F` | `$FC5E` | `TILT` | Horizontal shift per row |
| `$FC20` | `$FC21` | `$FC60` | `SPRDOFF` | Row offset, aliases H and G |
| `$FC22` | `$FC23` | `$FC62` | `SPRVPOS` | Working y, aliases F and E |
| `$FC24` | `$FC25` | `$FC64` | `COLLOFF` | Offset of the [result byte](10-collisions.md) |
| `$FC26` | `$FC27` | `$FC66` | `VSIZACUM` | Vertical accumulator |
| `$FC28` | `$FC29` | `$FC68` | `HSIZOFF` | Initial horizontal fraction |
| `$FC2A` | `$FC2B` | `$FC6A` | `VSIZOFF` | Initial vertical fraction |
| `$FC2C` | `$FC2D` | `$FC6C` | `SCBADR` | Current list entry, aliases M and L |
| `$FC2E` | `$FC2F` | `$FC6E` | `PROCADR` | Processing address, aliases K and J |

The intervening holes `$FC30–$FC3F` and `$FC70–$FC7F` read as `$FF`. An alias gives the same stored bits on a read. On a write, `$FC53` and `$FC55` can capture signs, `$FC55` starts multiplication, `$FC63` starts division and `$FC6C` clears the arithmetic warning. Writing the corresponding lower address has no such arithmetic command.

### Control, status and ports

| Address | Access | Register | Meaning |
|---|---|---|---|
| `$FC80` | W | `SPRCTL0` | Source depth, flips and drawing type, [SCB byte 0](08-sprite-data.md) |
| `$FC81` | W | `SPRCTL1` | Format, reload, map, skip and starting directions, SCB byte 1 |
| `$FC82` | W | `SPRCOLL` | Local collision disable and number, SCB byte 2 |
| `$FC83` | W | `SPRINIT` | Initialization value `$F3` at least 100 ms after power-up |
| `$FC88` | R | `SUZYHREV` | Hardware revision `$01` |
| `$FC89` | — | `SUZYSREV` | Reserved revision location |
| `$FC90` | W | `SUZYBUSEN` | Bit 0 allows [bus ownership](06-bus.md) |
| `$FC91` | W | `SPRGO` | Bit 0 starts work, bit 2 enables Everon |
| `$FC92` | Split | `SPRSYS` | Busy and status on read, commands and modes on write |
| `$FCB0` | R | `JOYSTICK` | [Directions, options and action buttons](14-board.md) |
| `$FCB1` | R | `SWITCHES` | Pause in bit 0, inactive strobe indications in bits 1 and 2 |
| `$FCB2` | R/W | `RCART0` | [Cartridge transfer](13-cartridges.md) using strobe 0 |
| `$FCB3` | R/W | `RCART1` | Cartridge transfer using strobe 1 |

The busy restrictions extend through the four write-only ports at `$FC80–$FC83`. All other locations on the page above `$FC83` are reserved or unused on the handheld. The assignments at `$FCC0–$FCC4` are discussed in [Appendix C](appendix-signals.md). Reads of unused Suzy locations normally give `$FF`. Never use a read of `RCART0` or `RCART1` to insert a delay unless the resulting change of cartridge position is intended.

The status byte deserves a separate entry because three mode bits become flags on read.

| Bit | Read `$FC92` | Write `$FC92` |
|---:|---|---|
| 7 | Math busy | Signed multiply |
| 6 | Arithmetic warning | Accumulate |
| 5 | Last arithmetic carry | Disable collision processing |
| 4 | Vertical stretch enabled | Enable vertical stretch |
| 3 | Directions reversed | Reverse directions |
| 2 | Unsafe access indication | Write one to clear unsafe |
| 1 | Stop request | Request stop at sprite boundary |
| 0 | Sprite busy | Leave clear |

## Mikey, page `$FD`

### Timers and sound

Read across a row for all four addresses of a [timer](04-timers.md). They are R/W.

| Timer | `BKUP` | `CTLA` | `CNT` | `CTLB` | IRQ mask |
|---:|---|---|---|---|---|
| 0 | `$FD00` | `$FD01` | `$FD02` | `$FD03` | `$01` |
| 1 | `$FD04` | `$FD05` | `$FD06` | `$FD07` | `$02` |
| 2 | `$FD08` | `$FD09` | `$FD0A` | `$FD0B` | `$04` |
| 3 | `$FD0C` | `$FD0D` | `$FD0E` | `$FD0F` | `$08` |
| 4 | `$FD10` | `$FD11` | `$FD12` | `$FD13` | `$10` belongs to the UART |
| 5 | `$FD14` | `$FD15` | `$FD16` | `$FD17` | `$20` |
| 6 | `$FD18` | `$FD19` | `$FD1A` | `$FD1B` | `$40` |
| 7 | `$FD1C` | `$FD1D` | `$FD1E` | `$FD1F` | `$80` |

Each [sound channel](11-sound.md) has eight R/W bytes. The channel number increases down the table. The order of the four timing bytes matches the ordinary timer layout.

| Channel | `VOL` | `SHFTFB` | `OUTVAL` | `L8SHFT` | `TBACK` | `CTL` | `COUNT` | `MISC` |
|---:|---|---|---|---|---|---|---|---|
| 0 | `$FD20` | `$FD21` | `$FD22` | `$FD23` | `$FD24` | `$FD25` | `$FD26` | `$FD27` |
| 1 | `$FD28` | `$FD29` | `$FD2A` | `$FD2B` | `$FD2C` | `$FD2D` | `$FD2E` | `$FD2F` |
| 2 | `$FD30` | `$FD31` | `$FD32` | `$FD33` | `$FD34` | `$FD35` | `$FD36` | `$FD37` |
| 3 | `$FD38` | `$FD39` | `$FD3A` | `$FD3B` | `$FD3C` | `$FD3D` | `$FD3E` | `$FD3F` |

At `$FD40–$FD43`, the Lynx II provides four R/W gain bytes, `ATTEN_A` through `ATTEN_D`. `MPAN` at `$FD44` selects attenuated paths. `MSTEREO` at `$FD50` disconnects paths. Both are R/W. On Lynx I the stereo range reads as `$FD` and ignores writes. `$FD45–$FD4F` and `$FD51–$FD7F` contain no other channel controls.

### Interrupts, I/O and display

| Address | Access | Register | Meaning |
|---|---|---|---|
| `$FD80` | Split | `INTRST` | Read pending IRQs, write ones to acknowledge |
| `$FD81` | Split | `INTSET` | Read pending IRQs, write ones to request |
| `$FD84–$FD85` | R | `MAGRDY0–1` | Unused magnetic inputs, normally zero |
| `$FD86` | R | `AUDIN` | Comparator in bit 7, ordinarily high |
| `$FD87` | W | `SYSCTL1` | Power hold in bit 1 and cartridge strobe in bit 0 |
| `$FD88` | R | `MIKEYHREV` | Hardware revision |
| `$FD89` | — | `MIKEYSREV` | Reserved revision location |
| `$FD8A` | W | `IODIR` | [Pin direction](14-board.md), one for output |
| `$FD8B` | Split | `IODAT` | Read pin state, write output levels |
| `$FD8C` | Split | `SERCTL` | Read [UART status](12-serial.md), write serial controls |
| `$FD8D` | Split | `SERDAT` | Read a received byte, write a byte to send |
| `$FD90` | W | `SDONEACK` | Acknowledge Suzy completion |
| `$FD91` | W | `CPUSLEEP` | Write zero to offer the bus |
| `$FD92` | W | `DISPCTL` | [Display](05-display.md) format, direction and DMA |
| `$FD93` | W | `PBKUP` | LCD timing count |
| `$FD94–$FD95` | W | `DISPADR` | Low bits 7–2 at `$FD94`, high byte at `$FD95`. Latched together |
| `$FD9C–$FD9E` | W | `MTEST0–2` | [Diagnostic fields](appendix-signals.md), including the fast serial clock |
| `$FDA0–$FDAF` | R/W | `GREEN0–F` | Green in the low nibble |
| `$FDB0–$FDBF` | R/W | `BLUERED0–F` | Blue in the high nibble and red in the low nibble |

The remaining addresses on this page are unassigned for ordinary software. Reads of the write-only display controls give `$FF`, as do reads of `IODIR`, `SDONEACK` and `CPUSLEEP`. `SYSCTL1` can read as `$80` and an unused address at `$FD98` can read as `$FD`. These values cannot recover a control setting.

## Top of the address space

| Address | CPU use |
|---|---|
| `$FE00–$FFF7` | [Boot ROM](15-startup.md) or RAM on read, RAM on write |
| `$FFF8` | RAM |
| `$FFF9` | [MAPCTL](02-memory.md). Bits 0–3 remove the Suzy, Mikey, ROM and vector overlays respectively. Write bit 7 high to disable fast instruction fetches |
| `$FFFA–$FFFB` | NMI vector |
| `$FFFC–$FFFD` | Reset vector |
| `$FFFE–$FFFF` | IRQ and software break vector |

All vector writes reach RAM. Bit 3 selects the read source of all six vector bytes together. On Lynx II the read value of `MAPCTL` inverts bit 7 and forces bits 6–4 high. See Chapter 2 before saving and restoring a map.

---

[← CPU opcodes and cycles](appendix-opcodes.md) · [Contents](README.md) · [Signals and board connections →](appendix-signals.md)
