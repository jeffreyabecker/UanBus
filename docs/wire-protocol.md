# Wire Protocol

This document describes the encoded frame format used on the bus.

## Overview

The wire protocol is a compact framed byte stream for half-duplex serial links.

Each encoded frame contains:

1. A frame delimiter byte.
2. A fixed header.
3. A variable-length payload.
4. A CRC-16 over the unescaped header and payload bytes.

The encoded stream uses byte stuffing so the delimiter can never appear unescaped inside a frame body.

## Unescaped Frame Body

Before escaping is applied, the frame body is laid out as:

```text
+--------+-------------+--------+------------+
| source | destination | length |  payload   |
+--------+-------------+--------+------------+
  1 byte    1 byte       2 bytes   N bytes

followed by

+------+
| crc  |
+------+
 2 bytes, little-endian
```

Notes:

- `source` is the sender node ID.
- `destination` is either a peer node ID or broadcast `0xFF`.
- `length` is a 16-bit little-endian payload length.
- `payload` is raw application data.
- `crc` is a 16-bit CRC computed over `source`, `destination`, `length`, and `payload`.

## Encoded Frame Layout

On the wire, an encoded frame starts with a single delimiter byte:

```text
0x7E <escaped frame body>
```

There is no trailing delimiter. A new delimiter always starts a new frame.

If a delimiter arrives while a frame is already being received, the current partial frame is discarded and a new frame starts immediately.

## Escaping Rules

Two byte values are reserved:

- Frame delimiter: `0x7E`
- Escape byte: `0x7D`

When either reserved byte appears in the frame body, it is escaped as:

```text
0x7D, original_byte XOR 0x20
```

Examples:

- `0x7E` becomes `0x7D 0x5E`
- `0x7D` becomes `0x7D 0x5D`

All other bytes are emitted as-is.

## CRC

The implementation uses CRC-16 with these parameters:

- Polynomial: `0x1021`
- Initial value: `0xFFFF`
- Width: 16 bits
- Output: low byte first, then high byte

The CRC covers the unescaped frame body up to, but not including, the CRC field itself.

## Receive Acceptance Rules

A completed frame is accepted only if all of these conditions hold:

1. The frame contains at least the minimum header plus CRC.
2. The decoded payload length does not exceed the configured maximum payload size.
3. The CRC matches.
4. `source` is not equal to the local node ID.
5. `destination` matches the local node ID or broadcast `0xFF`.

Frames that fail any of those checks are discarded.

## Receive Timeout

The decoder tracks a partially received frame. If no additional byte arrives within the configured receive timeout, the partial frame is abandoned.

This is important for ISR-driven systems: foreground code still needs to call `poll()` often enough to expire stalled frames.

## Maximum Payload And MTU

The library parameterizes the framing engine with an `MTU` value.

The maximum payload is:

```text
MaxPayloadSize = MTU - (1 + 1 + 2 + 2)
```

That subtracts:

- 1 byte source
- 1 byte destination
- 2 byte payload length
- 2 byte CRC

For the common `MTU = 512` configuration used by the Arduino facade, the maximum payload is `506` bytes.

## Broadcast Addressing

The broadcast ID is always `0xFF`.

Broadcast frames are received by all peers except the sender, because self-originated frames are filtered by source ID during receive acceptance.

## Discovery Payloads

The built-in discovery helper reserves a 4-byte payload format:

```text
'P' 'D' 0x01 type
```

Fields:

- Signature byte 0: `0x50` (`'P'`)
- Signature byte 1: `0x44` (`'D'`)
- Version: `0x01`
- Type:
  - `0x01` = enumeration request
  - `0x02` = connection announcement

The discovery helper only constructs and decodes these payloads. It does not add state tracking, lease times, or any routing behavior.

## Example Encoded Flow

If node `1` sends the ASCII payload `ping` to node `2`, the logical body is:

```text
01 02 04 00 70 69 6E 67 <crc_lo> <crc_hi>
```

The actual encoded wire stream begins with `0x7E` and escapes any reserved bytes if they appear in the body.

## Why The Protocol Looks Like This

The design intentionally stays simple:

- 8-bit IDs keep headers small.
- A single leading delimiter makes resynchronization easy after corruption.
- Byte stuffing works over ordinary UART links without extra framing hardware.
- CRC-16 is strong enough for small embedded frames while remaining cheap to compute.
- The transport header is limited to only what the bus actually needs.