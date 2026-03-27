# CH32M007E8U6 WS2812 Network Interface Example

This example turns a CH32M007 running ch32fun into a small RS-485 controlled WS2812B endpoint.

The firmware exposes a peer-serial node that:

- derives its node ID from the MCU unique ID
- accepts a compact command set over the bus
- keeps a preallocated 600-pixel framebuffer in RAM
- clocks the current pixel buffer out over SPI1 plus DMA to a WS2812 strip
- controls strip power separately through a dedicated GPIO

This README is specific to the example in this folder. For the general bus design and transport details, see the repository-level documentation.

## Files In This Example

- `ch32m007e8u6.cpp`: minimal entrypoint with a static app instance.
- `ch32m007e8u6_demo.h`: application logic, command decoding, node ID derivation, and strip control.
- `ch32m007e8u6_bus.h`: board-specific serial, RS-485 GPIO, timing helpers, and pin definitions.
- `ch32m007e8u6_ws2812.h`: templated SPI/DMA WS2812 driver.
- `funconfig.h`: ch32fun configuration for this example.

## Hardware Summary

Current pin usage:

- Status LED: `PD0`
- RS-485 `/RE`: `PC0`
- RS-485 `DE`: `PC1`
- UART RX: `PA2`
- UART TX: `PA3`
- WS2812 data output: `PC6`
- WS2812 power enable: `PD4`

Behavioral assumptions:

- RS-485 driver-enable is active high.
- RS-485 receiver-enable is active low.
- WS2812 strip power-enable is active high.
- WS2812 data is driven from SPI1 MOSI on `PC6`.

## Build

Build the example with:

```powershell
platformio run -e ch32m007e8u6
```

## Boot Behavior

At startup the example:

1. Initializes the board GPIOs.
2. Initializes USART2 for the peer bus.
3. Initializes the WS2812 SPI/DMA engine.
4. Clears the strip framebuffer.
5. Powers the strip off by default.
6. Derives a stable node ID by hashing the MCU unique ID.
7. Starts discovery announcements on the peer bus.

On boot it prints the derived node ID and the three raw UID words.

## Node ID Derivation

The node ID is not fixed in source.

The firmware hashes `ESIG->UNIID1`, `ESIG->UNIID2`, and `ESIG->UNIID3`, then maps the result into the valid peer range `1..254`.

That gives a stable per-chip address while still avoiding `0` and the broadcast address `255`.

## Strip Model

The example keeps a framebuffer for `600` pixels at all times.

Each stored pixel uses 3 bytes of color data, expressed through the command interface as `R`, `G`, `B`. Internally the WS2812 driver repacks that into the order needed on the wire.

Runtime strip length is separate from buffer capacity:

- minimum logical length: `4`
- maximum logical length: `600`
- default logical length at boot: `8`

Only the currently configured logical length is clocked out when `Show Pixels` is requested.

## Command Protocol

This example treats ordinary non-discovery payloads as strip-control commands.

The first byte of the payload is the command ID.

### Command 1: Set State

Payload format:

```text
[0] command = 0x01
[1] state
```

State values:

- `0`: power off the strip using `PD4`
- `1`: power on the strip using `PD4`

Notes:

- This does not clear the framebuffer.
- It only toggles the external strip power control pin.

Example payload:

```text
01 01
```

That powers the strip on.

### Command 2: Set Strip Length

Payload format:

```text
[0] command = 0x02
[1] length low byte
[2] length high byte
```

Length is a 16-bit little-endian value.

Valid range:

- minimum: `4`
- maximum: `600`

Example payload:

```text
02 3C 00
```

That sets the active logical strip length to `60` pixels.

### Command 3: Set Pixels

Payload format:

```text
[0] command = 0x03
[1] startIndex low byte
[2] startIndex high byte
[3] pixelCount
[4...] pixel data as RGB triples
```

Pixel data layout:

```text
R0 G0 B0 R1 G1 B1 ...
```

Rules:

- `startIndex` is 16-bit little-endian.
- `pixelCount` is 8-bit.
- Total payload length must be exactly `4 + 3 * pixelCount`.
- The written range must stay within the fixed `0..599` framebuffer.

The command updates the stored framebuffer only. It does not automatically transmit the strip.

Example payload for three pixels starting at index `10`:

```text
03 0A 00 03 FF 00 00 00 FF 00 00 00 FF
```

That writes:

- pixel 10 = red
- pixel 11 = green
- pixel 12 = blue

### Command 4: Show Pixels

Payload format:

```text
[0] command = 0x04
```

This starts a DMA-driven WS2812 update using the current logical strip length.

Example payload:

```text
04
```

If the driver is already busy transmitting a previous update, the command is rejected and the firmware prints `show pixels busy`.

## Maximum Pixels Per SetPixels Command

This example runs on the standard peer bus framing used by the library.

With the common `MTU = 512` configuration, the maximum payload size is `506` bytes.

`Set Pixels` uses 4 bytes of command header inside that payload, leaving:

$$506 - 4 = 502$$

Each pixel consumes 3 bytes, so the maximum pixel count in one `Set Pixels` payload is:

$$\left\lfloor \frac{502}{3} \right\rfloor = 167$$

That is already below the `uint8_t` field limit, so the practical per-command maximum is `167` pixels.

Longer strips must be updated in multiple `Set Pixels` commands before issuing `Show Pixels`.

## Recommended Host Update Sequence

A typical host-side update flow is:

1. Power the strip on with `Set State`.
2. Set the active logical strip length with `Set Strip Length`.
3. Send one or more `Set Pixels` commands to fill the framebuffer.
4. Send `Show Pixels` once to push the buffered frame out.

This split is intentional:

- pixel uploads can be chunked across multiple packets
- the host decides when the new frame becomes visible
- strip power and strip contents are controlled independently

## Host-Side Packet Examples

These examples show only the application payload bytes, not the full peer-serial frame encoding.

### Power On

```text
01 01
```

### Set Strip Length To 150

```text
02 96 00
```

### Write First Four Pixels

```text
03 00 00 04
FF 00 00
00 FF 00
00 00 FF
20 20 20
```

### Latch The Current Buffer To The Strip

```text
04
```

## Example Host Pseudocode

```cpp
sendPayload(node_id, {0x01, 0x01});                 // power on
sendPayload(node_id, {0x02, 0x3C, 0x00});           // length = 60

std::vector<uint8_t> pixels = {
    0x03, 0x00, 0x00, 0x03,
    0xFF, 0x00, 0x00,
    0x00, 0xFF, 0x00,
    0x00, 0x00, 0xFF,
};

sendPayload(node_id, pixels);
sendPayload(node_id, {0x04});                       // show
```

The host transport layer is responsible for putting those payloads inside normal peer-serial frames addressed to the node.

## Logging And Bring-Up Notes

The firmware prints simple status lines for:

- discovery traffic
- invalid command lengths
- out-of-range strip lengths
- out-of-range pixel writes
- show-start versus show-busy status

Those logs are useful during bring-up when validating packet construction.

## Current Limitations

- There is no explicit acknowledgement frame for success or failure.
- Invalid commands are only reported over the local debug log.
- `Set Pixels` writes to the full 600-pixel buffer range, not just the current logical strip length.
- Power state and visible state are intentionally separate.

## Design Notes Specific To This Example

The example uses a full 600-pixel preallocation on purpose.

Reasons:

- it keeps the runtime command handling simple
- it avoids dynamic allocation on the MCU
- it lets the logical strip length change without reallocating or moving data

The command set is intentionally small and push-based. The node behaves like a framebuffer target rather than an animation engine.