# PanBus Packet Sequence Byte

PanBus packets carry a single-byte `sequence` field in the wire header.

The transport preserves this byte end-to-end, but does not interpret it. Sequence values are application metadata that higher-level code may use for request tracking, duplicate suppression, or gap detection.

## Current Contract

- `0` means "no sequence number".
- `PanBusT::NoSequence` is the public named constant for that unset value.
- `PanBusT::DefaultSequence` is the default transmit value and is currently `0`.
- Values `1..255` are available for application-defined sequencing.
- PanBus does not currently provide retransmit, acknowledgement, ordering, or duplicate rejection based on this field.

## Current Usage

- Discovery messages currently send with `NoSequence`.
- Application payloads may opt in to sequencing by passing a non-zero value to `send(...)` or `queueSend(...)`, or by setting `Packet::sequence` or `PacketView::sequence`.

## API Surface

The sequence byte is exposed through:

- `PanBusT::Packet::sequence`
- `PanBusT::PacketView::sequence`
- `PanBusT::NoSequence`
- `PanBusT::DefaultSequence`

## Notes

- The sequence byte is always present on the wire, even when set to `NoSequence`.
- Wraparound handling is left to higher-level protocols.
- If a protocol uses sequence numbers, it should define whether numbers are per-peer, per-channel, per-message-type, or global.