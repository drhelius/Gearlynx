# 1. Inside the Lynx

Imagine a bright ball crossing a dark screen. What has to happen for it to move one picture element, or **pixel**, to the right?

The display shows a rectangular array of colors. In memory, each point in that array is a number. The numbers for one picture occupy a region called a **framebuffer**. To move the ball, the machine must put the background back where the ball used to be and write the ball at its new position. A display circuit then reads the numbers in order and turns them into light on the screen.

This distinction between **drawing** the picture and **reading it out** explains much of the Lynx. The two jobs have different deadlines. Drawing can take as long as the program allows. Once a line is under way, the display circuit has to keep feeding the screen on time.

![Three views of a moving ball. The old picture, the memory locations that change, and the new picture.](figures/ball.svg)

*Figure 1.1. Only the leading and trailing edges change in this one-color example. An outlined ball, a textured surface or a moving background would require more work.*

## The two chips

The Lynx divides the work between two large integrated circuits. **Mikey** contains the central processor, or CPU. The CPU runs the program and decides what belongs in the picture. **Suzy** can draw a small picture called a **sprite** into memory. The ball could be one sprite. The program tells Suzy where to find its shape, how large to make it and where to put it.

Mikey also contains the circuit that reads out the finished picture. It drives a liquid crystal display (LCD) through a set of driver circuits. It keeps reading the picture even if the program makes no changes. Once per pass down the screen, it has displayed a **frame**. A game can leave one picture in place for several frames.

Neither chip owns a private bank of video memory. Both connect to the same 64 KiB of dynamic random access memory (DRAM). This holds code, variables, pictures and the instructions that tell Suzy what to draw. Here 1 KiB means 1,024 bytes, with eight bits per byte. The shared set of connections to memory is called the **system bus**. Mikey asks for control of these connections with a request signal. Suzy answers with a grant signal when the connections are free.

The chips also handle time, sound, communications and the controls.

- Mikey has eight timers that count regular events. Two of them usually set the rhythm of the display. Four sound channels turn timed changes in a number into an audio signal. A serial port sends and receives data over the ComLynx cable.
- Suzy reads the game controls and provides the data path to the cartridge. Mikey helps select the cartridge address. The program reads bytes through a port and places what it needs in RAM. The CPU then runs the program from RAM.
- A small read-only memory (ROM) inside Mikey contains the first instructions executed when power comes on. These instructions start the transfer from the cartridge.
- Suzy can also multiply and divide numbers. For example, the program might calculate the apparent size of the ball from its distance before asking Suzy to draw it.

![Mikey and Suzy share a data path to RAM. Mikey connects to display, sound and serial circuits. Suzy reads buttons and cartridge data. Both participate in cartridge addressing and access.](figures/architecture.svg)

*Figure 1.2. Functional paths through the console. The two RAM chips each supply four bits of the same byte. The arrows show the main flow of information, with electrical details left out.*

## What fits in memory?

The screen has 160 pixels across and 102 down. A stored pixel takes four bits. Its value, called a **pen**, selects one of 16 entries in a small color table called the **palette**. A palette entry specifies the amounts of red, green and blue. Two neighboring pixels therefore share one byte.

```text
160 pixels ÷ 2 pixels per byte = 80 bytes per row
80 bytes × 102 rows            = 8,160 bytes per picture
```

The program can keep two pictures in memory. Mikey reads the **front buffer** while the program prepares the **back buffer**. When the second picture is complete, the program tells Mikey to read from it on a later pass. The two areas exchange jobs without copying a single pixel. This is **double buffering**.

Suzy can maintain a third array of the same shape. Each position in this **collision buffer** holds a small number identifying an object. When the ball covers another object, Suzy can report the number that was already there. A blue ball and a blue wall can have different identities even though they have the same color.

| Allocation | Bytes used | Bytes left out of 65,536 |
|---|---:|---:|
| One picture | 8,160 | 57,376 |
| Two pictures | 16,320 | 49,216 |
| Two pictures and one collision buffer | 24,480 | 41,056 |

These are storage costs. The CPU also needs room for its stack, variables and instructions. Some addresses can select a chip register in place of RAM. Chapter 2 explains how to reach the memory behind those addresses.

## A clock for the whole machine

A crystal supplies the 16 MHz time reference for the digital system. In this book a **tick** means one period of that clock, or 62.5 ns. A microsecond contains 16 ticks. A **CPU cycle** is one step in executing an instruction. Its duration depends on the work done in that step.

For example, the CPU can fetch a byte of code in four ticks under favorable conditions. An ordinary RAM access takes five. A peripheral can keep the CPU waiting longer. This is why a description of a 4 MHz CPU gives a useful peak rate but cannot tell us how many instructions fit on a line.

![Sixteen master clock periods span one microsecond. Four ticks take 250 ns and five take 312.5 ns.](figures/clock.svg)

*Figure 1.3. The lower bars compare two possible cycle lengths from a common starting point. Each vertical division spans one master tick.*

The system bus carries addresses, data and control signals. The circuit in control of a transfer is the **bus master**. Only one master can use the shared RAM bus at a time. When the display circuit reads a group of bytes without CPU instructions, it performs **direct memory access** (DMA). Besides the CPU, Suzy and the display circuit, a fourth user periodically restores the charge that leaks from the memory cells. This process is called **refresh**.

Consider a moment when Suzy needs to write the ball and Mikey needs the next screen data. Mikey asks for the bus. Suzy reaches a point where it can let go, and Mikey reads a short block. Suzy can then continue. No picture data travels directly from Suzy to the LCD. If the read happened before the write, the display has the old value for this pass.

## How to read the examples

An address or number beginning with `$` is hexadecimal. One digit represents four bits, with A through F standing for 10 through 15. Bit 0 is the least significant bit. A range such as `$2000–$2003` includes both ends. Coordinates start at `(0,0)` in the upper left of an upright picture, with x increasing to the right and y increasing downward.

A **register** is a location in a chip that a program can use to control the hardware or inspect its state. Many are memory mapped. A CPU store to the right address operates a circuit instead of changing a RAM byte. Read and write can have quite different meanings even at the same address. Keep a RAM copy of a control byte when the chip cannot read it back.

Both versions of the console, Lynx I and Lynx II, share this architecture. The later design adds stereo controls, revises some CPU instructions and changes the behavior of a few registers.

The next two chapters follow the CPU from one address to the next. Then we can put a time on each access and see what happens when two parts of the machine want memory together.

---

[Contents](README.md) · [Memory and bus timing →](02-memory.md)
