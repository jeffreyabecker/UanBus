# Hardware Configuration Modes

This library targets half-duplex shared serial links, typically over RS-485 transceivers.

The software does not assume one exact transceiver wiring. Instead, it expects a GPIO adapter with separate transmit-enable and receive-enable controls. Adapters may choose to ignore one or both controls depending on hardware.

The intended hardware footprint is intentionally small. In the normal case, each node needs a UART-capable MCU and one inexpensive RS-485 transceiver. Those parts are commonly available and are often around USD 0.25 in typical JLCPCB BOM pricing.

It is technically possible to run the protocol over a shared single wire over short enough distances, low enough speeds, and controlled enough wiring, but that should be treated as a constrained shortcut rather than the default recommendation. The documentation and examples assume RS-485-style signaling and direction control.

## Core Assumptions

The engine expects these abstract operations:

- enable or disable transmit drive
- enable or disable receive path
- read a microsecond timestamp
- wait a specific microsecond duration
- provide pseudo-random numbers for backoff

On Arduino, this is wrapped by `ArduinoGpio`. On the CH32M007 example, it is wrapped by `Ch32Rs485Gpio`.

## Supported Wiring Models

### Mode 1: Full DE Plus /RE Control

This is the most explicit and the preferred configuration.

Typical transceiver signals:

- `DE`: active high transmit enable
- `/RE`: active low receive enable

Software behavior:

- `setTxState(true)` drives `DE` high.
- `setRxState(true)` drives `/RE` low.
- During transmit, the engine disables receive, enables transmit, sends the encoded frame, then restores receive.

Use this mode when the transceiver exposes both pins independently.

### Mode 2: DE-Only Control With Receiver Always Enabled

Some hardware keeps the receiver enabled at all times and only gates the driver.

Software behavior:

- `setTxState(...)` controls `DE`.
- `setRxState(...)` becomes a no-op in the adapter.

On Arduino-style integrations, this can be modeled by passing a negative receiver-enable pin and writing the adapter so ignored pins do nothing.

Important limitation:

- this mode is only a good fit when local transmit bytes do not get echoed back into the MCU's RX path, or when the platform integration can safely absorb and discard that echo continuously

The current transport logic disables RX during transmit in the normal design. While the framing layer will reject complete self-originated frames, raw self-echo can still interfere with UART buffering, idle detection, and high-baud-rate behavior if it is allowed to accumulate in the receive path during transmit.

Use this mode only when the transceiver permanently enables the receiver and the actual electrical/UART behavior has been validated for the target hardware.

### Mode 3: USART RX/TX Function Switching

Some MCUs let firmware change the function or mux mode of the UART pins directly.

In that model, direction control is not handled by a separate RS-485 transceiver enable pin. Instead, the software uses the hardware's pin-function selection primitives to connect or disconnect the USART TX and RX functions at the pad level.

Typical behavior:

- `setTxState(true)` switches the TX pin into its USART alternate-function mode.
- `setTxState(false)` returns the TX pin to an inactive GPIO or input state.
- `setRxState(true)` switches the RX pin into its USART receive function.
- `setRxState(false)` returns the RX pin to an inactive GPIO or input state.

This is most useful on targets with flexible pin muxing or function-select hardware where toggling pad ownership is cheaper or more reliable than driving external DE and /RE lines.

Even in this mode, the adapter must still provide timing and random functions because the transport relies on them for contention handling.

Use this mode only if the target can switch those functions cleanly and predictably at the selected baud rate, and only after validating turn-around timing on real hardware.

## Custom Platform Adapters

This is not a separate hardware wiring mode.

It is the integration escape hatch for platforms that do not use the built-in Arduino wrapper or the ch32fun example adapter.

Non-Arduino and non-ch32fun ports should provide their own adapter type satisfying the `UanBusT` contract.

Minimum required methods:

```cpp
void setTxState(bool enabled);
void setRxState(bool enabled);
uint32_t micros() const;
void delayMicroseconds(uint32_t duration_us) const;
void randomSeed(unsigned long seed) const;
long random(long upper_bound) const;
```

The adapter must be copyable because the bus stores it by value.

## Software Requirements By Wiring Model

### For Full DE Plus /RE Control

- Configure both GPIOs as outputs before bus construction or early in startup.
- Ensure the idle state is transmitter disabled and receiver enabled.
- Respect transceiver polarity. The repository examples assume `DE` active high and `/RE` active low.

### For DE-Only Control

- Hardwire receiver enable appropriately.
- Ensure local TX bytes are not echoed back into the UART RX path, or prove that the integration can discard that echo safely under load.
- Remember that the current transport is not designed around continuous self-echo during transmit.
- Keep the adapter no-op behavior explicit instead of leaving floating control logic.

### For USART RX/TX Function Switching

- Implement `setTxState(...)` and `setRxState(...)` in terms of the target's pin mux or function-selection primitives.
- Make sure the disabled state really disconnects the UART function instead of leaving the pin actively driven.
- Verify that function switching latency does not violate the required turnaround and interframe-gap assumptions.
- Test collision and contention behavior at the real baud rate, not just in a simulator.

## Integration Requirements

### For Custom Platform Adapters

- Implement the full `UanBusT` adapter contract, not just direction control.
- Keep the timing source used by `micros()` consistent with any timestamps supplied from ISR-driven receive paths.
- Make the adapter semantics explicit when a control path is intentionally a no-op.
- Validate send/receive behavior on real hardware after adapting a new HAL or serial stack.

### For ISR-Driven Receivers

- If UART RX is interrupt-driven, feed bytes into `ingestReceivedByteFromIsr(...)`.
- Continue calling `poll()` in foreground code to handle receive timeouts and normal transport service.

## Repository Example Configurations

### Arduino Examples

The Arduino examples use the high-level `UanBus` facade and explicit control pins.

Common pattern:

```cpp
UanBus bus(node_id, Serial1, receiver_enable_pin, driver_enable_pin);
```

Examples include:

- ESP32: serial pins selected explicitly for `Serial2`
- RP2040 Pico: hardware serial plus DE and /RE GPIOs
- CH32V203: hardware serial plus DE and /RE GPIOs

The RP2040 Pico deserves a special mention because PIO-backed RS-485 examples are already well known in the community. That makes it a good target when a project wants to synthesize or tightly control the serial side in software while still keeping the peer-serial transport model unchanged.

### CH32M007 WS2812 Network Example

The ch32fun example combines the peer bus with a WS2812 DMA/SPI output path.

Current pins in that example:

- USART2 TX: `PA3`
- USART2 RX: `PA2`
- RS-485 `/RE`: `PC0`
- RS-485 `DE`: `PC1`
- WS2812 data: `PC6`
- WS2812 power enable: `PD4`
- Status LED: `PD0`

The example also derives its node ID from the MCU unique ID at startup.

## Electrical And Timing Guidance

The software can only do so much. Hardware still matters.

Recommended practices:

- Use proper RS-485 termination where appropriate for the network topology.
- Bias the bus to a known idle state if the transceiver and network require it.
- Keep DE and /RE polarity consistent with the adapter implementation.
- Validate 2.5 Mbaud operation on real wiring before deploying it as a default.
- If experimenting with shared single-wire operation, keep distances short and validate signal integrity on the actual wiring rather than assuming RS-485-level margin.
- If a node drives external loads, such as WS2812 strips, consider power-domain switching and startup ordering separately from the bus transceiver.

## What The Library Does Not Abstract

The library does not automatically solve:

- transceiver fail-safe biasing
- termination selection
- galvanic isolation
- hot-plug protection
- bus power distribution
- DMA or interrupt conflicts with unrelated peripherals

Those choices remain board- and product-specific.