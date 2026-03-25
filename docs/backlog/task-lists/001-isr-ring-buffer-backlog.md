# ISR And Ring Buffer Backlog

This backlog covers the groundwork needed before `PanBusT` can support interrupt-driven receive handling. The first milestone is an internal ring-buffer layer for queued transmit and receive bytes or packets, followed by refactoring the transport so ISR-facing code and foreground parsing have a clean ownership boundary.

## Ring Buffer Foundation

- [x] Define the internal queue boundary: packet queue for RX and frame queue for TX
- [x] Add a fixed-capacity internal ring buffer with explicit overflow behavior and no dynamic allocation
- [x] Define full, empty, push, pop, wraparound, and reset semantics for the ring buffer API
- [x] Decide which ring-buffer state must be atomic or guarded when shared across ISR and foreground code: only the RX queue state shared between ISR and foreground needs guarding; if a platform uses DMA for TX, DMA synchronization remains the platform adapter's responsibility
- [ ] Defer expanded ring-buffer wraparound, overflow, underflow, and concurrent-ownership coverage to the Native Test Environment phase so those tests can grow with the RX/TX queue refactors

## Receive Queue Refactor

- [x] Separate byte ingestion from serial polling so the parser can accept a single received byte from an external caller
- [x] Move raw byte staging behind the internal RX ring buffer instead of reading directly from `serial_.readBytes()`
- [x] Keep frame assembly state machine logic independent from how bytes arrive
- [x] Define whether completed packets remain double-buffered or move onto a packet-level receive queue: use a packet-level receive queue internally while preserving the current foreground API
- [ ] Preserve current semantics for self-echo rejection, destination filtering, truncation reporting, and timeout recovery
- [ ] Add tests that verify foreground parsing still behaves correctly when bytes are drained from an intermediate queue instead of directly from serial

## Transmit Queue Refactor

- [x] Decide whether TX queueing should store raw payload requests or fully encoded wire frames: queue fully encoded wire frames internally
- [x] Add an internal TX ring buffer for queued outbound work with explicit capacity limits
- [x] Define how queued-send full behavior is handled: make TX queue-full behavior template/strategy based, with fail-immediately as the default policy and alternate policies such as drop-oldest available per instantiation
- [x] Split frame construction from actual wire transmission so queued work can be emitted later by foreground code
- [ ] Preserve current carrier-sense, idle-window, backoff, and retry behavior when transmit requests are queued
- [ ] Add tests for queued send ordering, queue saturation, partial write handling, and retry behavior across queued frames

## ISR Receive Path

- [x] Add an ISR-friendly entry point that accepts a received byte without touching the generic serial polling API
- [x] Define whether the ISR path stores only bytes into the RX ring buffer or also advances framing state: allow bounded framing-state advancement in the ISR path so newly captured bytes can continue parsing past the current frame boundary, while deferring CRC validation, packet copies, and final frame commit work to foreground code
- [x] Keep ISR work bounded and avoid CRC validation, packet copies, or other long-running frame commit work inside the handler
- [x] Record enough timestamp information to preserve receive timeout handling after moving byte capture into interrupt context
- [x] Define how ISR-fed receive interacts with echo-capable self-feedback and collision-corrupted bytes
- [x] Add tests or simulator hooks that model byte arrival through the ISR entry point rather than only through `poll()`

## Concurrency And Ownership

- [x] Audit every shared `PanBusT` field and classify it as ISR-owned, foreground-owned, or synchronized: no current member remains ISR-owned; ISR entry points only touch synchronized RX state while serial, GPIO, and TX-only scratch state remain foreground-owned
- Ownership audit:
	- `serial_`, `gpio_`, `driver_enable_pin_`, and `node_id_` are foreground-owned configuration and transport endpoints; they are not touched from ISR-facing entry points
	- `tx_staged_frame_queue_` and `tx_raw_buffer_` are foreground TX staging state; they participate in queued and immediate transmit work, but only while the shared lock guard reports `acquired()`
	- `lock_` is the synchronization primitive that gates shared receive-side access and is intentionally shared across ISR and foreground entry points
	- `rx_byte_queue_`, `rx_staged_frame_queue_`, `rx_packet_queue_`, `receiving_`, `escaping_`, `raw_length_`, `expected_length_`, `last_rx_byte_us_`, and `rx_raw_buffer_` are synchronized state; they can be observed or advanced from both ISR-facing ingest and foreground receive progression, but only while the lock guard reports `acquired()`
- [x] Add the minimal synchronization needed for queue indices, ready flags, and timeout bookkeeping: inject an RAII lock-guard strategy into `PanBusT`, default it to a no-op guard, and instantiate it directly around shared RX state access points
- [x] Remove assumptions that `pumpReceive()` is the sole owner of receive-state progression
- [x] Ensure `available()` and `receive()` cannot race with ISR-driven queue updates or packet promotion: hold the shared lock across `pollLocked()`, packet queue inspection, and packet pop/copy so ISR-fed byte promotion and foreground reads observe one consistent RX state
- [x] Ensure queued TX state cannot race with DE pin transitions or in-flight send completion: hold the shared lock across queue mutation, idle sensing, backoff, DE transitions, and serial writes so queued TX bookkeeping and wire ownership stay serialized

## API Shape And Compatibility

- [x] Keep the current polling API working for existing callers that do not use interrupts
- [x] Decide whether interrupt integration should be exposed as optional helper methods on `PanBusT` or as a separate adapter layer: expose ISR byte-ingest as optional helper methods on `PanBusT` while keeping the polling path intact
- [ ] Document the expected call pattern when both ISR byte capture and foreground `poll()` are enabled
- [ ] Document queue capacities and failure modes so higher layers can size buffers intentionally

## Native Test Environment

- [x] Extend the native test harness to inject bytes through an ISR-like entry point one byte at a time
- [x] Add deterministic tests for receive timeout when byte capture happens asynchronously but timeout expiry is handled in foreground code
- [ ] Expand ring-buffer tests to cover wraparound, overflow, underflow, and concurrent ownership assumptions alongside the later RX/TX queue work
- [ ] Add tests for ring-buffer overflow on RX and TX paths
- [ ] Add tests for queued TX plus echo-capable local feedback while another frame is still pending
- [ ] Add tests for queue behavior during collisions, malformed frames, and self-echo traffic

## Implementation Order

- [x] Implement and test the internal ring-buffer primitive first
- [x] Move RX byte capture onto the ring buffer second while keeping foreground parsing unchanged
- [x] Add TX queueing third
- [x] Introduce the ISR byte-ingest API fourth
- [x] Add synchronization and timeout refactors fifth
- [ ] Expand simulator and unit coverage last to lock in the concurrency semantics