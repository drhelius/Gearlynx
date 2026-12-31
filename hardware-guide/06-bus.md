# 6. Lending the bus to Suzy

When the CPU asks Suzy to draw a picture, it gives up something that its own program needs. The next instruction is in RAM. Suzy needs that same RAM to read drawing instructions and change pixels. A CPU loop that keeps fetching instructions to see whether drawing has finished can keep drawing from starting.

## A request and a grant

Mikey brings together the requests from the display, memory refresh and CPU. Suzy controls when it can safely release the bus. The two chips exchange a **request**, from Mikey, and a **grant**, from Suzy. A grant means Mikey can drive the bus. It need not mean that Suzy has finished the picture.

The order of priority is display, refresh, CPU, then Suzy. Priority decides which request wins when the bus can change hands. It cannot cut a transfer in half. If Mikey needs the bus during drawing, Suzy first reaches a safe stopping point. Allow up to 40 ticks (2.5 µs) for the request to reach a grant. This is a handoff allowance, separate from the duration of the transfer that follows.

During a display burst Mikey can read RAM while Suzy continues working on data it already has. At the point where Suzy needs a new source byte or a destination write, it must wait. When the burst ends, Suzy can resume without the CPU having executed a single instruction.

![Time runs to the right. A display request causes a temporary grant. A later interrupt returns the bus to the CPU until it asks to sleep again. Drawing then finishes.](figures/handoff.svg)

*Figure 6.1. Bus ownership during a drawing job. Only the interrupt and completion wake the CPU in this example. The intervals show event order, with widths chosen for clarity.*

## Three separate controls

A **sprite list** is a series of records in RAM. Each record describes a picture to draw and points to the next record. Suzy keeps the address of the next record in `SCBNEXT` at `$FC10–$FC11`. We can discuss the handoff with a complete list already in memory. A pointer with a zero high byte terminates the list. Chapters 8 and 9 construct the records and set up the drawing area.

| Address | Register | Role |
|---|---|---|
| `$FC90` | `SUZYBUSEN` | Write bit 0 high to permit Suzy to take the bus |
| `$FC91` | `SPRGO` | Write bit 0 high to start a list. A normal start uses `$01` |
| `$FD91` | `CPUSLEEP` | Write zero to release the CPU's claim on the bus if the conditions allow it |

Permission, work and opportunity are independent. Giving permission with no job queued leaves Suzy idle. Starting a job with permission off can leave Suzy busy and waiting. Starting with permission on still leaves the higher-priority CPU in control until it offers the bus. Revoking permission can suspend access without clearing the job.

A fourth address handles completion. When Suzy finishes, Mikey records a **completion pending** condition and wakes the CPU. Writing any byte to `SDONEACK` at `$FD90` acknowledges that condition. Start with an acknowledgment even before the first list. A later start does not clear an old completion. Repeated sleep writes do not clear it either. An acknowledgment after the start but before sleep can also clear the old condition. Acknowledging before launch keeps the sequence simple.

These four control addresses are write-only. For progress, read `SPRSYS` at `$FC92`. Bit 0 is high while sprite work is outstanding. Bit 7 is high during a math operation. They have separate meanings. Math can progress with the CPU running. A sprite list needs the bus.

## When sleep takes effect

A zero write to `CPUSLEEP` can leave the CPU stopped when all four conditions hold.

1. Suzy has sprite work pending.
2. Suzy has permission to use the bus.
3. Mikey has no unacknowledged Suzy completion.
4. Mikey has no enabled pending interrupt.

With no drawing work, the CPU continues. An idle sleep write cannot serve as a wait for the next frame. The CPU's `SEI` instruction only prevents entry to an IRQ handler. An enabled pending request in Mikey still blocks sleep or wakes the CPU.

Once the CPU is sleeping, two events can bring it back. A completed list clears the busy indication and execution continues after the sleep store. An enabled interrupt can wake the CPU partway through the list. If the CPU accepts the IRQ, the handler runs and returns. In either case software must look at bit 0 before treating the work as complete. If both events arrive together, the completion condition survives interrupt service.

### A handoff that can survive an interrupt

Assume a valid list at `$4000`, drawing registers prepared with Suzy idle, both chips visible and CPU interrupts enabled. The handlers must service every enabled source, preserve registers they use and leave Suzy's drawing state alone.

```asm
    lda #$01
    sta $FC90
    stz $FC10
    lda #$40
    sta $FC11
    stz $FD90
    lda #$01
    sta $FC91
lend_bus:
    stz $FD91
    lda $FC92
    and #$01
    bne lend_bus
    stz $FD90
```

The first acknowledgment removes an old completion. The second leaves the machine ready for another job. A timer interrupt in the middle can return to the busy check and cause another sleep. That second sleep continues the same list. Writing `$01` to `SPRGO` again would launch a new job at the current `SCBNEXT`. This pointer may already have moved on.

If the program deliberately keeps CPU interrupts masked, the loop above needs a way to handle enabled pending requests. Either remove the unwanted enables and acknowledge stale requests before launch, or service the intended sources by polling on each wake. A serial transmitter asking continuously for another byte can otherwise keep the loop awake indefinitely.

### Stopping at a boundary

Writing `SPRSYS` bit 1 requests a stop at the end of the current sprite. Preserve all the other desired write settings in a RAM copy. Continue lending the bus until the busy bit clears. The next list can then start with a new `SPRGO` write, which clears the stop request. Clearing `SPRGO` bit 0 instead ends active work without this orderly boundary. A partially drawn picture or collision array can remain in RAM.

## Why status has its own address

Several of Suzy's registers hold intermediate results. The sprite engine and arithmetic unit share some of that storage. An access to the working area `$FC00–$FC83` while either unit is active can interfere with the job. A read can be unsafe as well as a write. Read the status register itself when checking for completion.

Bit 2 of `SPRSYS` records an unsafe access. Write a one in bit 2 to clear the indication. The write also sets other controls, so form it from the write shadow. Treat this bit as a diagnostic indication. It cannot establish that an earlier result is correct. Clear it between unrelated operations to make it useful for finding mistakes.

## Where the ticks go

At the standard display setting a visible line has 2,544 ticks. Ten regular bursts at about 28 ticks of RAM ownership each occupy roughly 280 ticks. That is about 11% of the line. It is also about 14.6% of the 1,920-tick active transfer. Both percentages describe bus use. Neither directly predicts the increase in drawing time.

Consider two rows of the same width. For the first row Suzy has already read enough source data to generate several more pixels. Part of a display burst can overlap that work. For the second row Suzy needs the existing destination byte to preserve a neighboring pixel. Progress on that write stops until RAM returns. At a handoff with no useful work available, roughly ten ticks of control overhead can also become visible. Budget by whole rows and whole lists. Adding a fixed penalty to every pixel misses both effects.

Refresh needs no separate budget on a visible line. Each burst already includes two refresh accesses in its 28 ticks. In vertical blank Mikey requests a separate four-tick refresh every 256 ticks. The counter behind it runs freely, and a new line does not restart it. These requests start at tick 610 of the first blank line and stop at the same point of the third. The window is two lines long and holds about 20 refreshes, or 80 ticks per frame. The rest of the third blank line has neither refresh nor display traffic. With video DMA off, assume one refresh every 256 ticks all the time. That case has not been measured.

## Distinguishing three stalls

| Observation | First thing to establish | Reason |
|---|---|---|
| The instruction after sleep runs immediately and busy is clear | Check the first list pointer and start bit | No work, a terminal pointer or an already completed list can give this result |
| Sleep returns repeatedly with busy set | Check bus permission, completion acknowledgment and enabled pending IRQs | Suzy wants the bus and cannot keep it |
| Drawing completes, but takes different times on successive frames | Compare line position at launch, display transfers and IRQ work | Identical lists can meet different bus traffic |

A program can divide its work cleanly at this boundary. It prepares the next list and supplies the bus. Suzy changes the back buffer. Only after completion does the program make that buffer eligible for display. A frame interrupt is an opportunity to show a finished picture. It says nothing about whether drawing has finished.

---

[← From a byte in RAM to light on the screen](05-display.md) · [Contents](README.md) · [Arithmetic in Suzy →](07-arithmetic.md)
