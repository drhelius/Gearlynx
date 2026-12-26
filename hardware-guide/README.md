# The Atari Lynx Hardware Guide

[Download the complete guide (PDF)](Atari-Lynx-Hardware-Guide.pdf)

A ball moves one pixel to the right. Which bytes change? When does the display see them? If the ball hits a wall, where does the machine leave the answer?

This book follows those questions from the buttons on the case to the circuits inside, then back to the light and sound that reach the player. It covers the Lynx I and Lynx II. The chapters build on one another. Each introduces a mechanism, follows it through a worked example and then examines the limits that matter when several parts of the machine are active at once.

![Front of a Lynx II showing the direction pad, screen, two sets of action buttons, power and light controls, options and Pause.](figures/console.svg)

*The Lynx II in its normal playing position. The second pair of action buttons lets the player turn the whole console around. The drawing enlarges the pixels of the ball to show their shape.*

[Start with Chapter 1](01-architecture.md)

## Part I. The machine and its clock

| Chapter | What you will learn |
|---|---|
| [1. Inside the Lynx](01-architecture.md) | How two chips share the work of running a program and drawing its pictures. |
| [2. Memory and bus timing](02-memory.md) | Why a read and a write at the same address can reach different devices, and how long each transfer takes. |
| [3. The processor inside Mikey](03-processor.md) | Follow instructions through registers, arithmetic, branches, the stack and interrupt entry. |
| [4. Counting time and requesting service](04-timers.md) | Set a delay, link counters, and separate a completed count from a request for CPU attention. |

## Part II. Making a picture

| Chapter | What you will learn |
|---|---|
| [5. From a byte in RAM to light on the screen](05-display.md) | Trace one pixel through memory, the color table and the panel clocks. |
| [6. Lending the bus to Suzy](06-bus.md) | Start a drawing job and let it continue after an interrupt. |
| [7. Arithmetic in Suzy](07-arithmetic.md) | Multiply, accumulate and divide, including signed inputs and the limits of the result flags. |
| [8. Sprite lists and image data](08-sprite-data.md) | Encode an image bit by bit and build the records that tell the drawing circuit how to use it. |
| [9. Drawing with Suzy](09-drawing.md) | Predict the position of each output pixel as an image grows, shrinks, tilts or crosses an edge. |
| [10. Collisions and special pens](10-collisions.md) | Discover what a moving object covered and why a visible pixel can leave no trace in collision memory. |

## Part III. Sound and connections

| Chapter | What you will learn |
|---|---|
| [11. Sound](11-sound.md) | Build a tone from a repeating bit pattern, play stored samples and follow the stereo mix. |
| [12. The serial port and ComLynx](12-serial.md) | Send a byte, receive its echo and share a single data wire with other consoles. |
| [13. Cartridges and saved data](13-cartridges.md) | Select a page, cross its boundary and use the same address circuitry to clock a save memory. |
| [14. Controls, pins and power](14-board.md) | Read the switches and trace the power, audio, backlight and display circuits on the board. |

## Part IV. Putting the machine to work

| Chapter | What you will learn |
|---|---|
| [15. From reset to the cartridge loader](15-startup.md) | Follow the first instructions and distinguish the hardware reset state from the state inherited by a game. |
| [16. One complete frame](16-frame.md) | Build the ball and wall in memory, trace their contact and switch pictures without showing an unfinished frame. |

## Reference

- [Appendix A. CPU opcodes and cycles](appendix-opcodes.md) covers every opcode on both models, with lengths, timing and flags.
- [Appendix B. Register atlas](appendix-registers.md) maps addresses to registers and highlights accesses with side effects.
- [Appendix C. Signals and board connections](appendix-signals.md) relates address bits, cartridge contacts, panel wiring, switch connections and diagnostic assignments.

## Following the examples

Hexadecimal numbers begin with `$`. Times given in ticks use the 16 MHz system clock. Timing diagrams run from left to right. When the drawing shows event order alone, the caption says so. A nominal time is useful for estimating a budget. A range or a phase-dependent value calls for margin.

The assembly fragments illustrate individual operations. Each one assumes the state described in its chapter. The last chapter brings the drawing examples together and gives the actual bytes of a complete scene. If you already know the machine, use the register atlas to find a circuit or the opcode tables to check an instruction.

---

[Inside the Lynx →](01-architecture.md)
