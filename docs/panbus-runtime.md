# PanBus Runtime Notes

This note documents the current runtime contract for `PanBusT`, especially when mixing foreground polling with ISR-fed receive capture.

## Call Patterns

### Polling-Only Integration

Use this mode when the serial adapter is only read from foreground code.

- Construct `PanBusT` normally.
- Call `poll()` regularly from the foreground loop.
- Read inbound packets with `available()` and `receive(...)`.
- Send immediately with `send(...)` or queue outbound packets with `queueSend(...)` plus `flushQueuedSend()`.

In this mode, `poll()` is responsible for draining `serial_`, progressing receive framing, and handling receive timeout expiry.

### ISR-Fed Receive Integration

Use this mode when an interrupt handler or equivalent byte callback receives the incoming UART bytes.

- Call `ingestReceivedByteFromIsr(byte, timestamp_us)` for each captured byte.
- Continue calling foreground `poll()` regularly.
- Continue using `available()` and `receive(...)` from foreground code only.

Foreground `poll()` is still needed to:

- expire an incomplete frame when the receive timeout elapses
- close the current receive admission window after queued packets become pending
- continue normal queued transmit progression and carrier-sense behavior

### Important Restriction: Do Not Double-Feed Receive Bytes

When ISR-fed capture is enabled, the same UART byte stream must not also remain readable through `serial_` for foreground polling.

That means the platform integration must choose one receive source for each byte:

- either foreground `poll()` drains the serial adapter
- or ISR/context code feeds bytes through `ingestReceivedByte...`

Using both paths for the same physical bytes will duplicate input and corrupt framing state.

## Receive Queue Behavior

The receive side stores completed raw frames in an internal queue of depth `ReceiveQueueDepth`.

Default:

- `ReceiveQueueDepth = 2`

Current admission behavior is intentionally conservative:

- a new admission window opens only when the receive queue is empty
- during one active drain/burst, up to `ReceiveQueueDepth` frames may be admitted
- once at least one completed frame is pending, later frame starts are rejected until foreground code drains the queue back to empty

Practical consequence:

- the queue is sized for short bursts, not indefinite background accumulation

### Receive Failure Modes

- Oversize raw frame: dropped
- Declared payload length greater than `MaxPayloadSize`: dropped
- CRC failure: dropped during packet decode
- Wrong destination: dropped during packet decode
- Self-echo frame: dropped during packet decode
- Timeout on incomplete frame: dropped
- Receive queue saturation: additional frames beyond the current admission window are dropped

### Receive API Notes

- `available()` returns the next decoded payload length, or `0` when no packet is ready
- `receive(packet, buffer, capacity)` returns `true` when a packet is available
- if `capacity < packet.length`, `receive(...)` copies only the prefix that fits
- `packet.length` remains the full decoded payload length even when the caller buffer is smaller
- `packet.sequence == PanBusT::NoSequence` means no application sequence number was assigned

## Transmit Queue Behavior

The transmit side stores outbound `Packet` objects in an internal queue of depth `TransmitQueueDepth`.

Default:

- `TransmitQueueDepth = 2`

`queueSend(...)` only stages outbound work. `flushQueuedSend()` attempts to transmit the current queue head.

### Transmit Ordering

- queued frames are flushed in FIFO order
- a queued tail remains pending until earlier queued frames are flushed or discarded

### Carrier Sense, Idle Window, Backoff, And Retry

Queued flush uses the same channel-access logic as direct `send(...)`:

- idle-window detection
- randomized backoff
- retry across interrupted backoff attempts
- immediate failure if the channel never becomes idle within the configured timeout

### Transmit Failure Modes

- `queueSend(...)` returns `false` if packet construction fails
- `queueSend(...)` returns `false` when the queue is full under the default fail-immediately policy
- alternate queue-full policies can be supplied via the `TTxQueueFullPolicy` template parameter
- `flushQueuedSend()` returns `false` when the queue is empty
- `flushQueuedSend()` returns `false` when the attempted transmission fails
- on a failed queued flush, the current queue head is discarded and the next queued packet, if any, remains pending
- a partial serial write is treated as a failed transmission and the driver-enable pin is released before returning

## Sizing Guidance

When choosing queue depths, size for the worst burst you intend to tolerate without immediate foreground service.

- Increase `ReceiveQueueDepth` when short inbound bursts may legitimately arrive before the foreground loop can drain them.
- Increase `TransmitQueueDepth` when multiple producers may enqueue work before the application gets a chance to flush.
- Keep in mind that deeper queues increase per-instance memory usage because both RX and TX queues store fixed-capacity packet/frame objects.

For the default template parameters:

- RX queue depth: `2`
- TX queue depth: `2`
- unset sequence byte: `0`

## Concurrency Summary

- Foreground code owns serial polling, `send(...)`, `queueSend(...)`, `flushQueuedSend()`, `available()`, and `receive(...)`.
- ISR-facing code may call `ingestReceivedByteFromIsr(...)`.
- Shared RX state and queued TX mutation are serialized through the configured lock guard.
- The default lock is a no-op; platforms with true ISR/foreground concurrency should provide a real lock strategy.