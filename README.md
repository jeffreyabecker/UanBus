# peer-serial

peer-serial is a small RS-485 peer bus library with a deliberately narrow API surface.

The library centers around a single owned frame type, a polling-oriented transport engine, and an optional callback facade for foreground dispatch. The repository also contains board examples, including a CH32M007 WS2812 network interface example.

The intended deployment model is a UART plus a cheap external RS-485 transceiver. In practice that keeps the extra hardware small and inexpensive, often around USD 0.25 in typical JLCPCB BOM pricing. For very short runs and controlled environments, a shared single-wire arrangement can also work, but RS-485 transceivers are the primary design target.

## What The Library Provides

- A compact wire format with byte stuffing and CRC-16 protection.
- A fixed-address 8-bit peer bus with broadcast support.
- Carrier-sense style channel access with randomized retry/backoff.
- A high-level polling API for normal foreground applications.
- A low-level byte-ingest API for interrupt-driven receive paths.
- A small discovery helper protocol for enumeration and announcements.

## Repository Layout

- `src/`: core library headers.
- `examples/`: board-specific examples for Arduino and ch32fun targets.
- `platformio/`: PlatformIO environment configuration.
- `test/test_uanbus_native/`: native behavioral tests for framing, transport, discovery, and callback dispatch.

## Public API Layers

There are two main ways to use the library.

### High-Level Facade

Most applications should use the facade layer exposed through `UanBus.h` on Arduino or `UanBusCallbackFacadeT` / `UanBusFacadeT` on custom targets.

The normal workflow is:

1. Construct a bus with a serial object and GPIO adapter.
2. Call `poll()` regularly.
3. Either inspect frames manually with `available()` and `receive()` or register a foreground callback with `onReceive()`.
4. Send payloads with `send(destination, payload, payload_length)`.

### Low-Level Engine

Applications that receive bytes in an ISR can use `UanBusT` directly.

The low-level engine exposes:

- `ingestReceivedByte(byte)`
- `ingestReceivedByteFromIsr(byte, timestamp_us)`
- `receive(frame)`
- `send(...)`
- `poll()`

This path is useful when the serial peripheral or HAL delivers bytes one-at-a-time in an interrupt handler and the application wants to control timestamping and buffering explicitly.

## Examples

- `examples/esp32/esp32.ino`: Arduino polling/callback usage on ESP32.
- `examples/esp8266/esp8266.ino`: Arduino example for ESP8266.
- `examples/rpipico/rpipico.ino`: Arduino example for RP2040 Pico.
- `examples/ch32v203/ch32v203.ino`: Arduino example for CH32V203.
- `examples/ch32m007e8u6/ch32m007e8u6.cpp`: ch32fun example exposing a WS2812 network endpoint over the peer bus.

The RP2040 Pico is a particularly practical fit because PIO-based RS-485 patterns are already well known and widely documented, which makes low-level direction and timing control straightforward when a project wants a software-defined serial path.

## Documentation

- `docs/README.md`: documentation index.
- `docs/wire-protocol.md`: exact frame format, escaping, CRC, and discovery payloads.
- `docs/design-notes.md`: technical specifications and design rationale.
- `docs/hardware-configuration.md`: supported RS-485 wiring models and software implications.
- `docs/polling-api.md`: high-level polling and callback usage.
- `docs/interrupt-api.md`: low-level interrupt-driven receive usage.

## Discovery

The built-in discovery helper is intentionally small.

- Enumeration request: broadcast discovery probe.
- Connection announcement: broadcast or directed presence advertisement.

The helper does not maintain a peer table or session layer. Applications can respond to discovery frames however they want.

## Transport Defaults

The current defaults are compiled into `UanBusT`.

- Baud rate: template parameter, typically `2500000` for board examples and `115200` in native tests.
- Interframe idle window: 4 character times.
- Receive timeout: 8 character times.
- Channel access timeout: 128 character times.
- Maximum retries: 4.
- Maximum randomized backoff window: 16 slots.

## Current Assumptions

- Nodes use 8-bit addresses.
- `255` is reserved for broadcast.
- Frames from the local node ID are ignored on receive.
- The library expects a half-duplex style transport abstraction.
- A GPIO adapter must provide direction control, timekeeping, delay, and pseudo-random services.

## Build And Test

Typical checks in this repository:

```powershell
platformio test -e native
platformio run -e esp32dev
platformio run -e ch32m007e8u6
```

## License

This project is licensed under the MIT License. See `LICENSE`.

## Status

This codebase is intentionally small and explicit. The design favors a constrained transport layer over a broad feature set.