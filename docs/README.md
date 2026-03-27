# Documentation Index

This directory documents the public behavior of the peer bus library and the assumptions behind its transport model.

## Guides

- `wire-protocol.md`: on-wire frame layout, escaping, CRC, discovery payloads, and receive acceptance rules.
- `design-notes.md`: transport constraints, timing constants, and design tradeoffs.
- `hardware-configuration.md`: RS-485 transceiver wiring modes and the software requirements for each one.
- `polling-api.md`: normal foreground API usage with `poll()`, `available()`, `receive()`, and `onReceive()`.
- `interrupt-api.md`: direct `UanBusT` usage when receive bytes arrive from an ISR.

## Intended Audience

- Application authors integrating the high-level bus API.
- Firmware authors adapting the library to a new MCU or HAL.
- Tooling or host authors implementing compatible packet generation.

## Scope

These documents describe the current implementation in `src/` and the supported usage patterns demonstrated by the repository examples and tests.