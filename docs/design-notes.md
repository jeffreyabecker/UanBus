# Technical Specifications And Design Notes

This document explains the current transport behavior and why the implementation is shaped the way it is.

## Design Goals

The codebase is optimizing for a narrow problem:

- small embedded nodes
- explicit half-duplex direction control
- fixed-size stack and buffer budgeting
- predictable API surface
- low ceremony for ordinary payload send/receive

The library is not trying to be a full session protocol, routing layer, or message schema framework.

## External Hardware Expectations

The library is designed with ordinary RS-485 transceivers in mind.

That is an intentional practical choice:

- the external hardware requirement is minimal
- the parts are common and inexpensive
- the direction-control model maps well onto the transport engine

For many small embedded designs, this means the bus can be added with one low-cost transceiver per node, often around USD 0.25 in typical JLCPCB BOM pricing.

The transport can also be made to work over a shared single wire for short enough distances and benign electrical conditions, but that is a convenience case rather than the primary design center. The protocol and examples should be read as RS-485-first.

## Public Model

The public API is built around one frame type:

```cpp
struct Frame {
    uint8_t source;
    uint8_t destination;
    size_t length;
    uint8_t payload[MaxPayloadSize];
};
```

That keeps receive and advanced send operations symmetric without surfacing additional transport metadata that normal callers do not need.

## Transport Timing

`UanBusT` derives its timing constants from the configured baud rate.

Current constants:

- Character time: `ceil(10 bits / baud)`
- Turnaround time: 1 character time
- Interframe gap: 4 character times
- Slot time: 4 character times
- Receive timeout: 8 character times
- Channel access timeout: 128 character times
- Maximum retry attempts: 4
- Maximum backoff window: 16 slots

Implications:

- A sender waits for a quiet bus before transmitting.
- If the bus becomes active during backoff, the sender abandons that attempt and retries.
- Truncated frames eventually time out without blocking the receiver forever.

## Channel Access Strategy

The bus uses a lightweight carrier-sense plus randomized backoff scheme.

The algorithm is:

1. Wait for an idle window.
2. Pick a backoff slot count from a bounded contention window.
3. Wait that backoff time while continuing to detect activity.
4. If the line stays quiet, transmit.
5. If activity appears during backoff, retry.

This is intentionally simpler than a strict MAC protocol. The goal is to reduce repeated collisions on a small peer network, not to guarantee fairness under all loads.

## Why The Header Is Minimal

The frame header only contains:

- source
- destination
- payload length

Earlier iterations considered a generic control field, but the current implementation intentionally keeps higher-level semantics inside the payload.

Reasons:

- Most applications only need addressing and payload delivery.
- The transport layer should not become an application metadata bag.
- Fewer header fields make framing easier to document, test, and interoperate with.

## Why Receive Drops Self-Originated Frames

The framing layer rejects frames whose `source` matches the local node ID.

That choice keeps the normal receive model simple for shared-bus half-duplex designs:

- applications do not need to filter their own traffic manually
- broadcast does not loop back into the sender as an ordinary inbound message
- examples can treat receive as peer traffic, not echo traffic

This also matches the native simulator assumptions used by the repository tests.

## Polling First, Interrupt Optional

The library is built around polling because that maps cleanly to many MCU foreground loops and avoids forcing ISR design decisions on every integration.

At the same time, the engine accepts ISR-fed bytes because many UART peripherals naturally deliver data one byte at a time through receive interrupts.

The split is intentional:

- Polling API: default, easiest to use, good for most applications.
- ISR ingest API: available when a platform demands it.

The code does not attempt to hide the difference between those two models.

## Direction Control Requirements

`UanBusT` requires a GPIO adapter with:

- `setTxState(bool)`
- `setRxState(bool)`
- `micros()`
- `delayMicroseconds(uint32_t)`
- `randomSeed(unsigned long)`
- `random(long)`

That requirement is enforced at compile time by `IsValidUanBusConfig`.

The engine does not hardcode Arduino or any specific MCU HAL. Instead, it depends on a small contract that is easy to adapt.

This is also why RP2040 Pico-class targets fit naturally: there are already well-known PIO-based RS-485 examples and patterns in the broader ecosystem, so the required direction and timing behavior is straightforward to implement without changing the transport model itself.

## Copying Behavior

Receive operations copy payload bytes into an owned frame object.

Benefits:

- callers can keep a frame after `receive()` returns
- callback dispatch can pass a stable frame reference
- the wire buffer does not leak into the public API

Tradeoff:

- payload bytes are copied rather than exposed through a zero-copy view

For the intended MTU sizes in this repository, that tradeoff is acceptable and keeps the API easier to reason about.

## Discovery Is Intentionally Small

The `uan::Discovery` helper only defines payloads and encode/decode helpers for two message types.

It does not manage:

- peer lists
- timeouts
- conflict resolution
- master election
- configuration distribution

That keeps discovery useful without forcing a higher-level policy onto applications.

## Practical Limits

The transport makes a few assumptions you should keep in mind:

- Node IDs are 8-bit.
- There is no fragmentation or reassembly layer.
- The configured MTU is a compile-time limit.
- The engine expects deterministic microsecond timing from the GPIO adapter.
- ISR usage still requires foreground polling to handle stalled partial frames and normal send/receive processing.

## What The Tests Emphasize

The native test suite focuses on behavior rather than platform implementation details.

Covered areas include:

- frame acceptance and CRC rejection
- escape/unescape round-trip behavior
- discovery payload behavior
- callback dispatch semantics
- contention and retry behavior
- collision behavior in the simulator

That test coverage is a good guide to the intended contract for future ports.