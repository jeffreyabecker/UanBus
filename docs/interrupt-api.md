# Low-Level Interrupt API Usage

This guide covers the low-level receive path intended for systems where UART bytes arrive inside an interrupt handler.

## When To Use This API

Use the low-level engine directly when:

- your platform delivers RX bytes from an ISR
- you want to timestamp bytes at interrupt time
- you are adapting the library to a custom HAL rather than using the Arduino facade

If you do not need that control, the polling API is simpler and should be preferred.

## Relevant Methods

`UanBusT` exposes two direct ingest calls:

- `ingestReceivedByte(uint8_t byte)`
- `ingestReceivedByteFromIsr(uint8_t byte, uint32_t timestamp_us)`

The second form is the important one for ISR integrations because it lets the caller provide the timestamp associated with byte arrival.

## Minimal ISR-Driven Pattern

The engine still needs a serial object and a GPIO adapter, but receive bytes can bypass `serial_.available()` and `serial_.readBytes()` entirely.

Conceptually:

```cpp
using Bus = uan::UanBusT<2500000, MySerial, MyGpio, 512>;

Bus bus(node_id, serial, gpio);

extern "C" void USARTx_IRQHandler(void) {
  const uint8_t byte = read_uart_byte();
  const uint32_t timestamp_us = fastMicros();
  bus.ingestReceivedByteFromIsr(byte, timestamp_us);
}

void loop() {
  bus.poll();

  Bus::Frame frame = {};
  while (bus.receive(frame)) {
    handleFrame(frame);
  }
}
```

## Why Foreground Polling Is Still Required

Even when every RX byte is delivered via ISR, foreground code should still call `poll()`.

Reasons:

1. `poll()` expires partially received frames that have stalled past the receive timeout.
2. `poll()` is still the normal path for send-side transport service.
3. Keeping one foreground service point avoids splitting transport state management across ISR and main loop code.

Without periodic polling, a truncated frame may remain pending longer than intended.

## Timestamping Guidance

`ingestReceivedByteFromIsr(byte, timestamp_us)` uses the provided timestamp for timeout logic.

Best practice:

- use a monotonic microsecond timer
- keep timestamp reads cheap
- use the same clock source for ISR timestamps and the adapter `micros()` implementation

Mixing unrelated clocks can break timeout and idle-gap behavior.

## Adapter Requirements Still Apply

Even in ISR mode, the engine still depends on the GPIO adapter contract.

Required methods:

- `setTxState(bool)`
- `setRxState(bool)`
- `micros()`
- `delayMicroseconds(uint32_t)`
- `randomSeed(unsigned long)`
- `random(long)`

The ISR ingest path only replaces how receive bytes enter the framing engine. It does not remove the need for direction control or timing.

## Interaction With `receive()` And `available()`

When ISR code feeds bytes directly into the engine:

- `available()` still works and reports the pending payload length.
- `receive(frame)` still copies the next accepted frame into the caller-provided object.
- `poll()` will not necessarily read any bytes from the serial object, but it still services timeout state.

That means foreground code can continue using the normal receive API even though ingress is interrupt-driven.

## Callback Facade Considerations

If you want callback-style delivery on top of ISR-fed bytes, you can still use `UanBusCallbackFacadeT`.

Important detail:

- callbacks are dispatched from `poll()`, not from the ISR

This is deliberate. The callback facade is a foreground dispatch layer, not an ISR callback mechanism.

That separation helps keep ISR work short and deterministic.

## Practical ISR Rules

- Keep the ISR small: read the byte, capture the timestamp, feed the engine, exit.
- Do not do heavy parsing or application logic in the ISR.
- Do not call high-level `send()` from the RX ISR.
- If the platform requires synchronization between ISR and foreground code, handle that in the integration layer.

## Typical Integration Patterns

### Pattern 1: ISR Receive, Foreground Parse

- ISR calls `ingestReceivedByteFromIsr(...)`
- main loop calls `poll()` and `receive(frame)`

This is the most direct low-level usage model.

### Pattern 2: ISR Receive, Foreground Callback Dispatch

- ISR calls `ingestReceivedByteFromIsr(...)`
- main loop calls facade `poll()`
- facade dispatches registered receive callback(s)

This preserves callback convenience while keeping ISR work minimal.

### Pattern 3: Mixed HAL Compatibility Layer

If a platform still buffers bytes in a serial object but also offers RX interrupts, choose one receive path and use it consistently. Avoid double-feeding the same bytes via both ISR ingest and serial draining.

## What This API Does Not Provide

The low-level API does not provide:

- lock-free multi-producer receive queues
- reentrant send/receive guarantees
- ISR-safe callback dispatch
- automatic DMA ring-buffer integration

Those behaviors need explicit integration code if a target requires them.