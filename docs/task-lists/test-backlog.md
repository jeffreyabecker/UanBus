# Test Backlog

This backlog is focused on fully vetting `PanBusT`, with extra attention on collision handling and data corruption.

## Existing Coverage

- [x] Available reports queued payload size
- [x] Receive copies payload and metadata
- [x] Receive reports truncation when caller buffer is too small

## Collision And Channel Access

- [x] Idle-window timeout: `send()` fails when the bus never remains idle for a full interframe gap
- [x] Backoff interruption: a node abandons its current backoff attempt when traffic appears during the slot wait
- [x] Retry path: `send()` retries after a disrupted backoff and succeeds on a later attempt
- [x] Retry exhaustion: `send()` returns failure after repeated channel interference exceeds the retry budget
- [x] Deterministic backoff growth: contention window grows by attempt, clamps at `MaxBackoffSlots`, and uses scripted RNG values predictably
- [x] Forced wire overlap: direct simultaneous writes corrupt the contended prefix of the shared bus bytes instead of yielding two clean frames, while any uncontended tail remains visible
- [x] Offset wire overlap: a later writer corrupts only the shared overlap while preserving already-sent prefix bytes and any uncontended tail
- [x] Collided valid frames: forced overlap of two valid encoded packets does not decode into a delivered packet
- [x] Two-node simultaneous transmit: true overlapping transmit attempts result in one node deferring and only one frame being accepted at a time
- [x] Multi-node contention: three or more nodes competing eventually serialize fairly without duplicate delivery
- [x] Busy receiver during transmit: inbound traffic seen while backing off prevents immediate transmit
- [x] Partial transmit failure: short serial write returns failure and driver-enable timing still unwinds correctly

## Corruption And Malformed Frames

- [x] CRC corruption: a single flipped bit in payload is rejected
- [x] Header corruption: a flipped bit in source, destination, sequence, or length is rejected by CRC
- [x] Protocol version mismatch: frame is discarded
- [x] Escaped delimiter corruption: corrupted escape sequence does not produce a delivered packet
- [x] Truncated frame: receiver timeout drops an incomplete frame without surfacing a packet
- [x] Overlong length field: declared payload length larger than `MaxPayloadSize` is rejected
- [x] Overlong raw frame: receive path resets when raw bytes exceed `MTU`
- [x] Invalid encoded framing: stray escape byte at end of frame is dropped
- [x] Delimiter injection inside payload: escaped delimiter survives encode/decode and is delivered intact
- [x] Escape-byte payload round-trip: escaped escape byte survives encode/decode and is delivered intact

## Addressing And Queue Semantics

- [x] Wrong destination: frame addressed to another node is ignored
- [x] Broadcast delivery: broadcast frame is accepted by non-source nodes
- [x] Self echo rejection: a node drops frames whose source matches its own node ID
- [x] Single-packet queue guard: a new valid frame is ignored while an older packet is still pending
- [x] Queue clears after receive: once read, the next valid packet can be accepted

## Receive State Machine

- [x] Poll-only receive progression: partial byte arrival across multiple `poll()` calls still completes correctly without requiring a full serial drain in one pass
- [x] Multiple frames in one serial drain: receiver accepts the first frame, then the next after queue is cleared
- [x] Delimiter recovery after collision: a corrupted overlapping frame does not block decoding of the next valid frame delimiter
- [x] Timeout reset recovery: after an incomplete frame times out, the next valid frame is accepted cleanly
- [x] Zero-length payload frame: valid empty payload is delivered correctly
- [x] Maximum payload frame: `MaxPayloadSize` payload is transmitted and received correctly

## Serialization And Format

- [x] Little-endian identifier serialization for multi-byte identifier types
- [x] Little-endian CRC serialization for multi-byte CRC types
- [x] Alternate CRC widths: verify behavior with 8-bit, 16-bit, and 32-bit CRC template parameters, including serialization and validation
- [x] Alternate identifier widths: verify behavior with `uint16_t` and `uint32_t` node IDs, including serialization and addressing semantics

## Test Support Environment

The current fake serial pair is enough for basic point-to-point happy-path tests, but it is not enough to fully cover collisions and corruption. We should add the following support classes before implementing the harder backlog items.

- [x] Shared simulated bus
  - Connect multiple serial endpoints to one half-duplex medium
  - Track which endpoint is transmitting and when bytes become visible to listeners
  - Allow contention scenarios where multiple nodes attempt to transmit during overlapping time windows
- [x] Scriptable clock and RNG GPIO adapter
  - Control `micros()` and `delayMicroseconds()` deterministically
  - Script `random()` results so backoff behavior is reproducible
  - Expose observed DE pin transitions for timing assertions
- [x] Fault-injecting serial adapter
  - Flip, drop, duplicate, or truncate bytes in flight
  - Inject corruption at exact byte positions to target CRC, header, and escape handling
  - Simulate partial writes from `write()`
- [x] Test fixture helpers
  - Build nodes connected to the same simulated bus with readable setup code
  - Step time forward explicitly between assertions
  - Drain and inspect delivered wire bytes when needed for format-level assertions

## Recommended Order

- [x] Build the scriptable clock and RNG adapter first
- [x] Build the shared simulated bus second
- [x] Build the fault injector third
- [x] Then implement collision tests before expanding corruption permutations