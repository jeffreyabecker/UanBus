# High-Level Polling API Usage

This guide covers the normal foreground usage model.

## When To Use This API

Use the polling path when:

- your main loop already runs frequently
- your UART HAL exposes `write`, `readBytes`, and `available`
- you do not need to parse bytes directly inside an ISR
- you want the smallest application-side integration burden

For most applications in this repository, this is the intended default.

## Main Types

The common Arduino-facing type is `UanBus`, defined in `UanBus.h`.

It exposes:

- `setNodeId(uint8_t)`
- `nodeId()`
- `poll()`
- `available()`
- `receive(Frame &)`
- `send(destination, payload, payload_length)`
- `send(frame)`
- `onReceive(callback, context)` on the callback facade

## Normal Foreground Pattern

Typical setup:

```cpp
#include <Arduino.h>
#include "UanBus.h"

constexpr uint8_t kNodeId = 1;
constexpr int kReceiverEnablePin = 2;
constexpr int kDriverEnablePin = 3;

UanBus bus(kNodeId, Serial1, kReceiverEnablePin, kDriverEnablePin);

void setup() {
  pinMode(kReceiverEnablePin, OUTPUT);
  pinMode(kDriverEnablePin, OUTPUT);
  digitalWrite(kReceiverEnablePin, LOW);
  digitalWrite(kDriverEnablePin, LOW);
  Serial1.begin(UanBus::BaudRate);
}

void loop() {
  bus.poll();
}
```

`poll()` performs two jobs:

1. Advances receive timeout handling.
2. Drains bytes from the serial object and feeds them into the framing engine.

If you do not call `poll()` often enough, receive latency increases and truncated frames may take longer to clear.

## Manual Receive Pattern

If you want explicit control over frame consumption, combine `available()` and `receive()`.

```cpp
UanBus::Frame frame = {};

void loop() {
  bus.poll();

  if (bus.available() > 0 && bus.receive(frame)) {
    // use frame.source, frame.destination, frame.length, frame.payload
  }
}
```

Notes:

- `available()` returns the pending payload length, not the total encoded frame size.
- `receive()` copies the next pending frame into the provided owned frame object.
- Once `receive()` succeeds, that pending frame is removed from the internal buffer.

## Callback Dispatch Pattern

If you use `UanBusCallbackFacadeT` or the Arduino `UanBus` alias derived from it, you can register a foreground receive callback:

```cpp
void onFrame(void *context, const UanBus::Frame &frame) {
  (void)context;
}

void setup() {
  bus.onReceive(onFrame, NULL);
}

void loop() {
  bus.poll();
}
```

Behavior:

- `poll()` first services transport I/O.
- It then repeatedly calls `receive()` internally until no more frames are pending.
- Each received frame is passed to the registered callback.

If you clear the callback with `onReceive(NULL, NULL)`, frames remain available for manual `receive()` calls.

## Sending Payloads

The simplest send form is:

```cpp
static const uint8_t payload[] = {'p', 'i', 'n', 'g'};
bus.send(2, payload, sizeof(payload));
```

This constructs an outbound frame using the local node ID as the source.

The advanced form lets you provide a frame object:

```cpp
UanBus::Frame frame = {};
frame.destination = 2;
frame.length = sizeof(payload);
memcpy(frame.payload, payload, frame.length);
bus.send(frame);
```

Important detail:

- When sending a `Frame`, the engine copies the payload and destination but replaces the source with the current local node ID.

## Discovery Helper Usage

The small discovery helper is designed for normal polling loops.

```cpp
using Discovery = uan::Discovery<UanBus>;

Discovery::sendEnumerationRequest(bus);
Discovery::sendAnnouncement(bus);
```

To decode inbound discovery frames:

```cpp
const uint8_t type = Discovery::decode(frame);
if (type == uan::EnumerationRequest) {
  Discovery::sendEnumerationResponse(bus, frame.source);
}
```

The helper does not automatically answer enumeration requests. The application decides whether to respond.

## Common Foreground Loop Structure

A practical loop usually looks like this:

1. Call `poll()`.
2. Run local timers.
3. Process received frames.
4. Send any queued outbound messages.

That ordering works well because receive timeouts and serial draining happen early, before application logic decides how to respond.

## Error Handling Expectations

The send API returns `false` when the frame cannot be transmitted.

Typical reasons include:

- payload too large
- the channel never becomes idle within the configured timeout
- repeated interference during backoff
- serial write returns fewer bytes than expected

The receive path does not expose fine-grained decode errors. Corrupted or out-of-scope frames are simply discarded.

## Recommendations

- Call `poll()` as often as practical.
- Keep callbacks short if you use the callback facade.
- Copy or queue work if packet handling is expensive.
- Use the simple `send(destination, payload, size)` form unless you specifically need a prebuilt frame object.