# Appendix A. CPU opcodes and cycles

Look up the first byte of an instruction in the section with the same high hexadecimal digit. Each entry gives the assembly form, total length including the opcode, CPU cycles and flags the instruction can change. One row applies to both Lynx models unless it names a model.

For example, the bytes `$BD $F0 $21` give `LDA $21F0,X`. The operand bytes are low byte first. The instruction uses three bytes and four CPU cycles, and the loaded byte sets the negative and zero flags. With the instruction stream already running, all three bytes eligible for fast reads and the data in RAM, the instruction takes `4 × 5 − 3 = 17` ticks before bus pauses.

## Reading the notation

| Form | Meaning |
|---|---|
| No operand | Implied operation, including stack operations |
| `A` | Operate on the accumulator |
| `#n` | Use the next byte as a literal |
| `z` | One-byte address in zero page |
| `z,X`, `z,Y` | Add the index to the zero-page address and keep eight bits |
| `a` | Two-byte absolute address |
| `a,X`, `a,Y` | Add the index to the full address and keep 16 bits |
| `(z)` | Read a two-byte pointer in zero page |
| `(z,X)` | Add X in zero page before reading the pointer |
| `(z),Y` | Read the pointer in zero page, then add Y to it |
| `(a)` | Jump through a pointer at a full address |
| `(a,X)` | Add X to the full address before reading the jump pointer |
| `r` | Signed byte displacement from the address following the instruction |
| `z,r` | Zero-page address followed by a signed branch displacement |
| `BRK s` | Break with a following signature byte, skipped on return |
| `NOP*` | Reserved encoding with the indicated length and cycle count |

The flags are `N` negative, `V` overflow, `D` decimal, `I` interrupt mask, `Z` zero and `C` carry. A dash means all six remain unchanged. A digit after a flag gives its new value. The word “restore” means the CPU takes the six flags from the stack. The break indication and bit 5 in a stacked status byte are described in Chapter 3.

### Variable timing

- For a conditional branch, the three counts in order mean fall through, take the branch within the same 256-byte page, and take it across a page boundary. Compare the destination with the address immediately after the complete instruction.
- `BRA` is always taken. Its two counts mean same page and different page. A zero displacement still takes the branch.
- For `ADC` and `SBC`, the two counts mean binary and decimal arithmetic. Decimal mode adds one CPU cycle in every addressing mode.
- For a read with `a,X`, `a,Y` or `(z),Y`, add one cycle if the index moves the address to another 256-byte page. `ASL`, `LSR`, `ROL` and `ROR` with `a,X` follow the same rule. Stores, `INC` and `DEC` do not. The 16-byte instruction fetch rule affects ticks independently of the CPU cycle count.
- An accepted hardware interrupt adds seven CPU cycles. The seven cycles shown for `BRK` already include entry. Neither count includes the handler's first instruction.

For elapsed time, allow five ticks per CPU cycle and subtract one per eligible instruction stream cycle as described in Chapter 2. Add device waits and bus pauses. For a break or reserved instruction, count only the opcode as a candidate for a short fetch. For a bit branch, the zero-page read interrupts the sequence before the displacement fetch. Instruction length alone cannot tell you the number of short cycles.

### Model differences and reserved bytes

The 32 opcodes ending in hexadecimal `7` or `F` each have two entries. Use the row for the target machine. On Lynx I the next byte is another opcode. On Lynx II the next byte is a zero-page address, and for a bit branch a displacement follows it.

The ordinary `NOP` is `$EA` and takes two cycles. The one-cycle reserved forms do not accept a pending interrupt at their end. This includes `$CB` and `$DB`. Neither waits for an interrupt nor stops the Lynx CPU. The lengths of the longer reserved forms matter when finding the next instruction.

| Reserved bytes on both models | Bytes per instruction | Cycles |
|---|---:|---:|
| All opcodes ending in `3` or `B` | 1 | 1 |
| `$02`, `$22`, `$42`, `$62`, `$82`, `$C2`, `$E2` | 2 | 2 |
| `$44` | 2 | 3 |
| `$54`, `$D4`, `$F4` | 2 | 4 |
| `$5C` | 3 | 8 |
| `$DC`, `$FC` | 3 | 4 |

## `$00`–`$0F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$00` | `BRK s` | 2 | 7 | D0 I1 |
| `$01` | `ORA (z,X)` | 2 | 6 | N Z |
| `$02` | `NOP*` | 2 | 2 | — |
| `$03` | `NOP*` | 1 | 1 | — |
| `$04` | `TSB z` | 2 | 5 | Z |
| `$05` | `ORA z` | 2 | 3 | N Z |
| `$06` | `ASL z` | 2 | 5 | N Z C |
| `$07` Lynx I | `NOP*` | 1 | 1 | — |
| `$07` Lynx II | `RMB0 z` | 2 | 5 | — |
| `$08` | `PHP` | 1 | 3 | — |
| `$09` | `ORA #n` | 2 | 2 | N Z |
| `$0A` | `ASL A` | 1 | 2 | N Z C |
| `$0B` | `NOP*` | 1 | 1 | — |
| `$0C` | `TSB a` | 3 | 6 | Z |
| `$0D` | `ORA a` | 3 | 4 | N Z |
| `$0E` | `ASL a` | 3 | 6 | N Z C |
| `$0F` Lynx I | `NOP*` | 1 | 1 | — |
| `$0F` Lynx II | `BBR0 z,r` | 3 | 5 / 6 / 7 | — |

## `$10`–`$1F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$10` | `BPL r` | 2 | 2 / 3 / 4 | — |
| `$11` | `ORA (z),Y` | 2 | 5 | N Z |
| `$12` | `ORA (z)` | 2 | 5 | N Z |
| `$13` | `NOP*` | 1 | 1 | — |
| `$14` | `TRB z` | 2 | 5 | Z |
| `$15` | `ORA z,X` | 2 | 4 | N Z |
| `$16` | `ASL z,X` | 2 | 6 | N Z C |
| `$17` Lynx I | `NOP*` | 1 | 1 | — |
| `$17` Lynx II | `RMB1 z` | 2 | 5 | — |
| `$18` | `CLC` | 1 | 2 | C0 |
| `$19` | `ORA a,Y` | 3 | 4 | N Z |
| `$1A` | `INC A` | 1 | 2 | N Z |
| `$1B` | `NOP*` | 1 | 1 | — |
| `$1C` | `TRB a` | 3 | 6 | Z |
| `$1D` | `ORA a,X` | 3 | 4 | N Z |
| `$1E` | `ASL a,X` | 3 | 6 | N Z C |
| `$1F` Lynx I | `NOP*` | 1 | 1 | — |
| `$1F` Lynx II | `BBR1 z,r` | 3 | 5 / 6 / 7 | — |

## `$20`–`$2F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$20` | `JSR a` | 3 | 6 | — |
| `$21` | `AND (z,X)` | 2 | 6 | N Z |
| `$22` | `NOP*` | 2 | 2 | — |
| `$23` | `NOP*` | 1 | 1 | — |
| `$24` | `BIT z` | 2 | 3 | N V Z |
| `$25` | `AND z` | 2 | 3 | N Z |
| `$26` | `ROL z` | 2 | 5 | N Z C |
| `$27` Lynx I | `NOP*` | 1 | 1 | — |
| `$27` Lynx II | `RMB2 z` | 2 | 5 | — |
| `$28` | `PLP` | 1 | 4 | restore |
| `$29` | `AND #n` | 2 | 2 | N Z |
| `$2A` | `ROL A` | 1 | 2 | N Z C |
| `$2B` | `NOP*` | 1 | 1 | — |
| `$2C` | `BIT a` | 3 | 4 | N V Z |
| `$2D` | `AND a` | 3 | 4 | N Z |
| `$2E` | `ROL a` | 3 | 6 | N Z C |
| `$2F` Lynx I | `NOP*` | 1 | 1 | — |
| `$2F` Lynx II | `BBR2 z,r` | 3 | 5 / 6 / 7 | — |

## `$30`–`$3F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$30` | `BMI r` | 2 | 2 / 3 / 4 | — |
| `$31` | `AND (z),Y` | 2 | 5 | N Z |
| `$32` | `AND (z)` | 2 | 5 | N Z |
| `$33` | `NOP*` | 1 | 1 | — |
| `$34` | `BIT z,X` | 2 | 4 | N V Z |
| `$35` | `AND z,X` | 2 | 4 | N Z |
| `$36` | `ROL z,X` | 2 | 6 | N Z C |
| `$37` Lynx I | `NOP*` | 1 | 1 | — |
| `$37` Lynx II | `RMB3 z` | 2 | 5 | — |
| `$38` | `SEC` | 1 | 2 | C1 |
| `$39` | `AND a,Y` | 3 | 4 | N Z |
| `$3A` | `DEC A` | 1 | 2 | N Z |
| `$3B` | `NOP*` | 1 | 1 | — |
| `$3C` | `BIT a,X` | 3 | 4 | N V Z |
| `$3D` | `AND a,X` | 3 | 4 | N Z |
| `$3E` | `ROL a,X` | 3 | 6 | N Z C |
| `$3F` Lynx I | `NOP*` | 1 | 1 | — |
| `$3F` Lynx II | `BBR3 z,r` | 3 | 5 / 6 / 7 | — |

## `$40`–`$4F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$40` | `RTI` | 1 | 6 | restore |
| `$41` | `EOR (z,X)` | 2 | 6 | N Z |
| `$42` | `NOP*` | 2 | 2 | — |
| `$43` | `NOP*` | 1 | 1 | — |
| `$44` | `NOP*` | 2 | 3 | — |
| `$45` | `EOR z` | 2 | 3 | N Z |
| `$46` | `LSR z` | 2 | 5 | N Z C |
| `$47` Lynx I | `NOP*` | 1 | 1 | — |
| `$47` Lynx II | `RMB4 z` | 2 | 5 | — |
| `$48` | `PHA` | 1 | 3 | — |
| `$49` | `EOR #n` | 2 | 2 | N Z |
| `$4A` | `LSR A` | 1 | 2 | N Z C |
| `$4B` | `NOP*` | 1 | 1 | — |
| `$4C` | `JMP a` | 3 | 3 | — |
| `$4D` | `EOR a` | 3 | 4 | N Z |
| `$4E` | `LSR a` | 3 | 6 | N Z C |
| `$4F` Lynx I | `NOP*` | 1 | 1 | — |
| `$4F` Lynx II | `BBR4 z,r` | 3 | 5 / 6 / 7 | — |

## `$50`–`$5F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$50` | `BVC r` | 2 | 2 / 3 / 4 | — |
| `$51` | `EOR (z),Y` | 2 | 5 | N Z |
| `$52` | `EOR (z)` | 2 | 5 | N Z |
| `$53` | `NOP*` | 1 | 1 | — |
| `$54` | `NOP*` | 2 | 4 | — |
| `$55` | `EOR z,X` | 2 | 4 | N Z |
| `$56` | `LSR z,X` | 2 | 6 | N Z C |
| `$57` Lynx I | `NOP*` | 1 | 1 | — |
| `$57` Lynx II | `RMB5 z` | 2 | 5 | — |
| `$58` | `CLI` | 1 | 2 | I0 |
| `$59` | `EOR a,Y` | 3 | 4 | N Z |
| `$5A` | `PHY` | 1 | 3 | — |
| `$5B` | `NOP*` | 1 | 1 | — |
| `$5C` | `NOP*` | 3 | 8 | — |
| `$5D` | `EOR a,X` | 3 | 4 | N Z |
| `$5E` | `LSR a,X` | 3 | 6 | N Z C |
| `$5F` Lynx I | `NOP*` | 1 | 1 | — |
| `$5F` Lynx II | `BBR5 z,r` | 3 | 5 / 6 / 7 | — |

## `$60`–`$6F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$60` | `RTS` | 1 | 6 | — |
| `$61` | `ADC (z,X)` | 2 | 6 / 7 | N V Z C |
| `$62` | `NOP*` | 2 | 2 | — |
| `$63` | `NOP*` | 1 | 1 | — |
| `$64` | `STZ z` | 2 | 3 | — |
| `$65` | `ADC z` | 2 | 3 / 4 | N V Z C |
| `$66` | `ROR z` | 2 | 5 | N Z C |
| `$67` Lynx I | `NOP*` | 1 | 1 | — |
| `$67` Lynx II | `RMB6 z` | 2 | 5 | — |
| `$68` | `PLA` | 1 | 4 | N Z |
| `$69` | `ADC #n` | 2 | 2 / 3 | N V Z C |
| `$6A` | `ROR A` | 1 | 2 | N Z C |
| `$6B` | `NOP*` | 1 | 1 | — |
| `$6C` | `JMP (a)` | 3 | 6 | — |
| `$6D` | `ADC a` | 3 | 4 / 5 | N V Z C |
| `$6E` | `ROR a` | 3 | 6 | N Z C |
| `$6F` Lynx I | `NOP*` | 1 | 1 | — |
| `$6F` Lynx II | `BBR6 z,r` | 3 | 5 / 6 / 7 | — |

## `$70`–`$7F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$70` | `BVS r` | 2 | 2 / 3 / 4 | — |
| `$71` | `ADC (z),Y` | 2 | 5 / 6 | N V Z C |
| `$72` | `ADC (z)` | 2 | 5 / 6 | N V Z C |
| `$73` | `NOP*` | 1 | 1 | — |
| `$74` | `STZ z,X` | 2 | 4 | — |
| `$75` | `ADC z,X` | 2 | 4 / 5 | N V Z C |
| `$76` | `ROR z,X` | 2 | 6 | N Z C |
| `$77` Lynx I | `NOP*` | 1 | 1 | — |
| `$77` Lynx II | `RMB7 z` | 2 | 5 | — |
| `$78` | `SEI` | 1 | 2 | I1 |
| `$79` | `ADC a,Y` | 3 | 4 / 5 | N V Z C |
| `$7A` | `PLY` | 1 | 4 | N Z |
| `$7B` | `NOP*` | 1 | 1 | — |
| `$7C` | `JMP (a,X)` | 3 | 6 | — |
| `$7D` | `ADC a,X` | 3 | 4 / 5 | N V Z C |
| `$7E` | `ROR a,X` | 3 | 6 | N Z C |
| `$7F` Lynx I | `NOP*` | 1 | 1 | — |
| `$7F` Lynx II | `BBR7 z,r` | 3 | 5 / 6 / 7 | — |

## `$80`–`$8F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$80` | `BRA r` | 2 | 3 / 4 | — |
| `$81` | `STA (z,X)` | 2 | 6 | — |
| `$82` | `NOP*` | 2 | 2 | — |
| `$83` | `NOP*` | 1 | 1 | — |
| `$84` | `STY z` | 2 | 3 | — |
| `$85` | `STA z` | 2 | 3 | — |
| `$86` | `STX z` | 2 | 3 | — |
| `$87` Lynx I | `NOP*` | 1 | 1 | — |
| `$87` Lynx II | `SMB0 z` | 2 | 5 | — |
| `$88` | `DEY` | 1 | 2 | N Z |
| `$89` | `BIT #n` | 2 | 2 | Z |
| `$8A` | `TXA` | 1 | 2 | N Z |
| `$8B` | `NOP*` | 1 | 1 | — |
| `$8C` | `STY a` | 3 | 4 | — |
| `$8D` | `STA a` | 3 | 4 | — |
| `$8E` | `STX a` | 3 | 4 | — |
| `$8F` Lynx I | `NOP*` | 1 | 1 | — |
| `$8F` Lynx II | `BBS0 z,r` | 3 | 5 / 6 / 7 | — |

## `$90`–`$9F`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$90` | `BCC r` | 2 | 2 / 3 / 4 | — |
| `$91` | `STA (z),Y` | 2 | 6 | — |
| `$92` | `STA (z)` | 2 | 5 | — |
| `$93` | `NOP*` | 1 | 1 | — |
| `$94` | `STY z,X` | 2 | 4 | — |
| `$95` | `STA z,X` | 2 | 4 | — |
| `$96` | `STX z,Y` | 2 | 4 | — |
| `$97` Lynx I | `NOP*` | 1 | 1 | — |
| `$97` Lynx II | `SMB1 z` | 2 | 5 | — |
| `$98` | `TYA` | 1 | 2 | N Z |
| `$99` | `STA a,Y` | 3 | 5 | — |
| `$9A` | `TXS` | 1 | 2 | — |
| `$9B` | `NOP*` | 1 | 1 | — |
| `$9C` | `STZ a` | 3 | 4 | — |
| `$9D` | `STA a,X` | 3 | 5 | — |
| `$9E` | `STZ a,X` | 3 | 5 | — |
| `$9F` Lynx I | `NOP*` | 1 | 1 | — |
| `$9F` Lynx II | `BBS1 z,r` | 3 | 5 / 6 / 7 | — |

## `$A0`–`$AF`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$A0` | `LDY #n` | 2 | 2 | N Z |
| `$A1` | `LDA (z,X)` | 2 | 6 | N Z |
| `$A2` | `LDX #n` | 2 | 2 | N Z |
| `$A3` | `NOP*` | 1 | 1 | — |
| `$A4` | `LDY z` | 2 | 3 | N Z |
| `$A5` | `LDA z` | 2 | 3 | N Z |
| `$A6` | `LDX z` | 2 | 3 | N Z |
| `$A7` Lynx I | `NOP*` | 1 | 1 | — |
| `$A7` Lynx II | `SMB2 z` | 2 | 5 | — |
| `$A8` | `TAY` | 1 | 2 | N Z |
| `$A9` | `LDA #n` | 2 | 2 | N Z |
| `$AA` | `TAX` | 1 | 2 | N Z |
| `$AB` | `NOP*` | 1 | 1 | — |
| `$AC` | `LDY a` | 3 | 4 | N Z |
| `$AD` | `LDA a` | 3 | 4 | N Z |
| `$AE` | `LDX a` | 3 | 4 | N Z |
| `$AF` Lynx I | `NOP*` | 1 | 1 | — |
| `$AF` Lynx II | `BBS2 z,r` | 3 | 5 / 6 / 7 | — |

## `$B0`–`$BF`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$B0` | `BCS r` | 2 | 2 / 3 / 4 | — |
| `$B1` | `LDA (z),Y` | 2 | 5 | N Z |
| `$B2` | `LDA (z)` | 2 | 5 | N Z |
| `$B3` | `NOP*` | 1 | 1 | — |
| `$B4` | `LDY z,X` | 2 | 4 | N Z |
| `$B5` | `LDA z,X` | 2 | 4 | N Z |
| `$B6` | `LDX z,Y` | 2 | 4 | N Z |
| `$B7` Lynx I | `NOP*` | 1 | 1 | — |
| `$B7` Lynx II | `SMB3 z` | 2 | 5 | — |
| `$B8` | `CLV` | 1 | 2 | V0 |
| `$B9` | `LDA a,Y` | 3 | 4 | N Z |
| `$BA` | `TSX` | 1 | 2 | N Z |
| `$BB` | `NOP*` | 1 | 1 | — |
| `$BC` | `LDY a,X` | 3 | 4 | N Z |
| `$BD` | `LDA a,X` | 3 | 4 | N Z |
| `$BE` | `LDX a,Y` | 3 | 4 | N Z |
| `$BF` Lynx I | `NOP*` | 1 | 1 | — |
| `$BF` Lynx II | `BBS3 z,r` | 3 | 5 / 6 / 7 | — |

## `$C0`–`$CF`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$C0` | `CPY #n` | 2 | 2 | N Z C |
| `$C1` | `CMP (z,X)` | 2 | 6 | N Z C |
| `$C2` | `NOP*` | 2 | 2 | — |
| `$C3` | `NOP*` | 1 | 1 | — |
| `$C4` | `CPY z` | 2 | 3 | N Z C |
| `$C5` | `CMP z` | 2 | 3 | N Z C |
| `$C6` | `DEC z` | 2 | 5 | N Z |
| `$C7` Lynx I | `NOP*` | 1 | 1 | — |
| `$C7` Lynx II | `SMB4 z` | 2 | 5 | — |
| `$C8` | `INY` | 1 | 2 | N Z |
| `$C9` | `CMP #n` | 2 | 2 | N Z C |
| `$CA` | `DEX` | 1 | 2 | N Z |
| `$CB` | `NOP*` | 1 | 1 | — |
| `$CC` | `CPY a` | 3 | 4 | N Z C |
| `$CD` | `CMP a` | 3 | 4 | N Z C |
| `$CE` | `DEC a` | 3 | 6 | N Z |
| `$CF` Lynx I | `NOP*` | 1 | 1 | — |
| `$CF` Lynx II | `BBS4 z,r` | 3 | 5 / 6 / 7 | — |

## `$D0`–`$DF`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$D0` | `BNE r` | 2 | 2 / 3 / 4 | — |
| `$D1` | `CMP (z),Y` | 2 | 5 | N Z C |
| `$D2` | `CMP (z)` | 2 | 5 | N Z C |
| `$D3` | `NOP*` | 1 | 1 | — |
| `$D4` | `NOP*` | 2 | 4 | — |
| `$D5` | `CMP z,X` | 2 | 4 | N Z C |
| `$D6` | `DEC z,X` | 2 | 6 | N Z |
| `$D7` Lynx I | `NOP*` | 1 | 1 | — |
| `$D7` Lynx II | `SMB5 z` | 2 | 5 | — |
| `$D8` | `CLD` | 1 | 2 | D0 |
| `$D9` | `CMP a,Y` | 3 | 4 | N Z C |
| `$DA` | `PHX` | 1 | 3 | — |
| `$DB` | `NOP*` | 1 | 1 | — |
| `$DC` | `NOP*` | 3 | 4 | — |
| `$DD` | `CMP a,X` | 3 | 4 | N Z C |
| `$DE` | `DEC a,X` | 3 | 7 | N Z |
| `$DF` Lynx I | `NOP*` | 1 | 1 | — |
| `$DF` Lynx II | `BBS5 z,r` | 3 | 5 / 6 / 7 | — |

## `$E0`–`$EF`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$E0` | `CPX #n` | 2 | 2 | N Z C |
| `$E1` | `SBC (z,X)` | 2 | 6 / 7 | N V Z C |
| `$E2` | `NOP*` | 2 | 2 | — |
| `$E3` | `NOP*` | 1 | 1 | — |
| `$E4` | `CPX z` | 2 | 3 | N Z C |
| `$E5` | `SBC z` | 2 | 3 / 4 | N V Z C |
| `$E6` | `INC z` | 2 | 5 | N Z |
| `$E7` Lynx I | `NOP*` | 1 | 1 | — |
| `$E7` Lynx II | `SMB6 z` | 2 | 5 | — |
| `$E8` | `INX` | 1 | 2 | N Z |
| `$E9` | `SBC #n` | 2 | 2 / 3 | N V Z C |
| `$EA` | `NOP` | 1 | 2 | — |
| `$EB` | `NOP*` | 1 | 1 | — |
| `$EC` | `CPX a` | 3 | 4 | N Z C |
| `$ED` | `SBC a` | 3 | 4 / 5 | N V Z C |
| `$EE` | `INC a` | 3 | 6 | N Z |
| `$EF` Lynx I | `NOP*` | 1 | 1 | — |
| `$EF` Lynx II | `BBS6 z,r` | 3 | 5 / 6 / 7 | — |

## `$F0`–`$FF`

| Opcode | Instruction | Bytes | Cycles | Flags |
|---|---|---:|---:|---|
| `$F0` | `BEQ r` | 2 | 2 / 3 / 4 | — |
| `$F1` | `SBC (z),Y` | 2 | 5 / 6 | N V Z C |
| `$F2` | `SBC (z)` | 2 | 5 / 6 | N V Z C |
| `$F3` | `NOP*` | 1 | 1 | — |
| `$F4` | `NOP*` | 2 | 4 | — |
| `$F5` | `SBC z,X` | 2 | 4 / 5 | N V Z C |
| `$F6` | `INC z,X` | 2 | 6 | N Z |
| `$F7` Lynx I | `NOP*` | 1 | 1 | — |
| `$F7` Lynx II | `SMB7 z` | 2 | 5 | — |
| `$F8` | `SED` | 1 | 2 | D1 |
| `$F9` | `SBC a,Y` | 3 | 4 / 5 | N V Z C |
| `$FA` | `PLX` | 1 | 4 | N Z |
| `$FB` | `NOP*` | 1 | 1 | — |
| `$FC` | `NOP*` | 3 | 4 | — |
| `$FD` | `SBC a,X` | 3 | 4 / 5 | N V Z C |
| `$FE` | `INC a,X` | 3 | 7 | N Z |
| `$FF` Lynx I | `NOP*` | 1 | 1 | — |
| `$FF` Lynx II | `BBS7 z,r` | 3 | 5 / 6 / 7 | — |

---

[← One complete frame](16-frame.md) · [Contents](README.md) · [Register atlas →](appendix-registers.md)
