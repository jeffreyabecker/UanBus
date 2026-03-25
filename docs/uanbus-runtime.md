# UanBus Runtime Notes

This note documents the current runtime contract for `UanBusT`, especially when mixing foreground polling with ISR-fed receive capture.

## Call Patterns

### Polling-Only Integration

Use this mode when the serial adapter is only read from foreground code.

- Construct `UanBusT` normally.
- Call `poll()` regularly from the foreground loop.
- Read inbound packets with `available()` and `receive(...)`.
- Send immediately with `send(...)`.

In this mode, `poll()` is responsible for draining `serial_`, progressing receive framing, and handling receive timeout expiry.

### ISR-Fed Receive Integration

Use this mode when an interrupt handler or equivalent byte callback receives the incoming UART bytes.

- Call `ingestReceivedByteFromIsr(byte, timestamp_us)` for each captured byte.
- Continue calling foreground `poll()` regularly.
- Continue using `available()` and `receive(...)` from foreground code only.

Foreground `poll()` is still needed to:

- expire an incomplete frame when the receive timeout elapses
- drain foreground-owned serial input when polling is the active receive path

### Important Restriction: Do Not Double-Feed Receive Bytes

When ISR-fed capture is enabled, the same UART byte stream must not also remain readable through `serial_` for foreground polling.

That means the platform integration must choose one receive source for each byte:

- either foreground `poll()` drains the serial adapter
- or ISR/context code feeds bytes through `ingestReceivedByte...`

Using both paths for the same physical bytes will duplicate input and corrupt framing state.

## Receive Buffer Behavior

The receive side uses a single internal raw-frame buffer.

The same storage serves two roles:

- assembling the current inbound frame
- retaining one completed frame until foreground code consumes it with `receive(...)`

Current admission behavior is intentionally strict:

- if no packet is pending, a new frame delimiter starts a fresh receive attempt
- once one completed frame is pending, later frame starts are ignored until foreground code drains the buffer with `receive(...)`

Practical consequence:

- the transport retains at most one completed inbound packet at a time

### Receive Failure Modes

- Oversize raw frame: dropped
- Declared payload length greater than `MaxPayloadSize`: dropped
- CRC failure: dropped during packet decode
- Wrong destination: dropped during packet decode
- Self-echo frame: dropped during packet decode
- Timeout on incomplete frame: dropped
- Pending packet not yet drained: later frames are dropped until foreground code calls `receive(...)`

### Receive API Notes

- `available()` returns the next decoded payload length, or `0` when no packet is ready
- `receive(packet, buffer, capacity)` returns `true` when a packet is available
- if `capacity < packet.length`, `receive(...)` copies only the prefix that fits
- `packet.length` remains the full decoded payload length even when the caller buffer is smaller
- `packet.sequence == UanBusT::NoSequence` means no application sequence number was assigned

## Direct Transmit Behavior

There is no internal transmit queue.

- `send(...)` attempts carrier-sense, backoff, and frame transmission immediately.
- `send(PacketView)` copies the caller-provided packet view into a temporary owned packet before encoding.

### Carrier Sense, Idle Window, Backoff, And Retry

Direct transmit uses:

- idle-window detection
- randomized backoff
- retry across interrupted backoff attempts
- immediate failure if the channel never becomes idle within the configured timeout

### Transmit Failure Modes

- `send(...)` returns `false` if packet construction fails
- `send(...)` returns `false` if the channel never becomes idle within the configured timeout
- `send(...)` returns `false` if a retry attempt is interrupted often enough to exhaust the retry budget
- a partial serial write is treated as a failed transmission and the driver-enable pin is released before returning

## Sizing Guidance

This simplified transport has one fixed-capacity inbound buffer sized by `MTU`.

- If the application must tolerate bursts while foreground code is busy, it now has to drain more aggressively or add buffering above `UanBusT`.
- The simplification reduces per-instance memory use, but it also removes the ability to retain multiple completed inbound frames or staged outbound work.

Public defaults:

- unset sequence byte: `0`

## Concurrency Summary

- Foreground code owns serial polling, `send(...)`, `available()`, and `receive(...)`.
- ISR-facing code may call `ingestReceivedByteFromIsr(...)`.
- Shared RX state and direct transmit entry points are serialized through the configured lock guard.
- The default lock is a no-op; platforms with true ISR/foreground concurrency should provide a real lock strategy.