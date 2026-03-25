# UanBus API Simplification Sketch

This note sketches a simpler public-facing API for `UanBusT` without changing the current transport and framing implementation strategy.

The goal is to make the common case easy:

- construct a bus
- poll it
- send payloads
- receive complete frames

The current implementation already supports those operations, but the public surface still exposes several details that are more useful to the transport implementation than to ordinary users.

## Design Goals

- Keep the low-level engine intact.
- Make the common send/receive path obvious.
- Hide or isolate advanced framing and ingest details.
- Preserve zero-allocation behavior.
- Keep control-field handling available without forcing every user to understand packed bits.

## Current Pain Points

### Receive Uses Caller-Managed Scratch State

`receive(FrameView &frame)` requires the caller to provide:

- a payload pointer
- a payload capacity encoded through `frame.length`

Then the same object is overwritten with:

- actual metadata
- actual payload length
- copied payload bytes

That contract is efficient, but it is not obvious from the signature.

### The Main Public Type Is Still The Engine Type

`UanBusT<SerialBaudRate, TSerial, TGPIO, MTU>` is a good implementation type, but it is not the simplest first-contact API for users.

Most users want a bus object, not a policy/type-composition exercise.

### Advanced Receive Ingest Methods Sit Next To Normal App Methods

These methods are useful for specialized integrations:

- `ingestReceivedByte(...)`
- `ingestReceivedByteFromIsr(...)`

But they make the class look more complicated than it needs to for normal foreground usage.

### Control Packing Is Exposed Early

The new 16-bit control field is compact and useful, but the average user probably wants one of two modes:

- send normally
- send with custom control data

They do not want to think about version packing on every send.

## Proposed Public Shape

Keep `UanBusT` as the implementation engine and provide a thinner public-facing layer above it.

The implementation direction for the next simplification step is now narrower than the original sketch:

- implement an owned receive type
- keep the simple payload send path as the default
- consolidate the public API to a single public frame struct

That means the public API should no longer expose both a view type and an owned type.

### 1. Single Public Frame Struct With Owned Storage

Introduce a single public frame type that carries both metadata and payload storage.

This type should serve as the public receive type and the advanced public send type.

Example shape:

```cpp
template <size_t PayloadCapacity>
struct UanBusFrame
{
    uint16_t control;
    uint8_t source;
    uint8_t destination;
    size_t length;
    uint8_t payload[PayloadCapacity];
};
```

Then the common receive path becomes:

```cpp
UanBus::Frame frame;

if (bus.receive(frame))
{
    // frame.control
    // frame.source
    // frame.destination
    // frame.length
    // frame.payload
}
```

That removes the current "capacity on input, actual length on output" ambiguity.

It also removes the need for users to reason about a separate public `FrameView` type.

### 2. Keep The Simple Send As The Default

Preferred default send path:

```cpp
bus.send(destination, payload, payload_length);
```

That should remain the main example path everywhere.

For advanced usage, the same public frame type can be reused:

```cpp
UanBus::Frame frame;
frame.control = UanBus::makeControl(0x0123U);
frame.destination = target;
frame.length = payload_length;
memcpy(frame.payload, payload, payload_length);

bus.send(frame);
```

This avoids introducing a second public frame-shaped type just to support metadata-aware sends.

### 3. Surface Control Helpers By Intent

For now, keep the control helper surface as-is.

The control field is primarily available for consumer metadata, not as a rich transport-control feature that needs a larger public convenience API.

That means this is not a priority simplification target compared with:

- consolidating to a single public frame struct
- making receive self-explanatory
- keeping simple payload send as the default path

The existing helper surface is already sufficient:

- `makeControl(control_data)`
- `controlData(control)`
- `protocolVersion(control)`

If later usage shows that applications are doing more structured work with the control bits, this can be revisited. For now, the right move is to avoid growing extra API around metadata that most callers will either leave at the default or treat opaquely.

### 4. Separate Normal API From Advanced Ingest API

This is now a decided direction.

Normal application usage should center on:

- `poll()`
- `send(...)`
- `receive(...)`
- `available()`

Advanced integration hooks should remain available underneath that surface, but normal application usage should be layered on top of them rather than mixed into the same mental model.

That means the public-facing API should present a small application-oriented facade, while the existing lower-level transport hooks continue to exist for specialized integrations such as ISR-fed receive capture.

Concretely:

- normal application code should reach for the facade first
- advanced integrations may still use manual byte-ingest hooks when needed
- the lower-level API remains the implementation substrate for the simpler surface

This should reduce cognitive load for ordinary users without giving up the existing advanced capabilities.

The layering decision should also help resolve the template-exposure question in section 5, because it gives a natural place to hide the more policy-oriented engine type.

Advanced integration hooks can therefore be either:

- moved to a lower-level type, or
- grouped under a clearly advanced section of the API contract

The main simplification is conceptual: ordinary app code should not need to care how bytes enter the framing engine.

### 5. Prefer A Concrete Public Alias Or Facade

This is the next design area to explore after the public frame and simple send/receive cleanup.

The goal is to reduce or eliminate the need for most final users to see templates at all, while preserving compile-time polymorphic strategies internally.

There are several viable options.

#### Option A: Concrete Board-Or Platform-Specific Wrappers

This is the existing direction already used in [src/UanBus.h](c:/ode/peer-serial/src/UanBus.h).

This is now the preferred direction for the GPIO simplification work as well.

Users interact with a concrete type such as:

```cpp
using UanBus = ArduinoUanBus;
```

Pros:

- hides templates completely for common users
- keeps compile-time binding and zero-overhead dispatch
- works well when the platform stack is well-known
- lets GPIO behavior stay platform-specific instead of forcing a generic public GPIO abstraction

Tradeoff:

- each platform or integration style needs a wrapper type

#### Option B: Named Aliases Over The Engine Type

Expose readable aliases instead of exposing `UanBusT<...>` directly.

Example:

```cpp
using UanBus2500000 = UanBusT<2500000, HardwareSerial, ArduinoGpio, 512>;
```

Pros:

- still zero-overhead
- easy to adopt incrementally
- avoids exposing the full template spellings in most user code

Tradeoff:

- still fundamentally template-driven, only less visibly so

#### Option C: Thin Non-Template Facade Over A Templated Implementation Member

Expose a small user-facing class with fixed public method names and store the strategy-bound engine as a member.

Conceptually:

```cpp
class ArduinoUanBus
{
public:
    bool send(...);
    bool receive(...);
    void poll();

private:
    UanBusT<2500000, HardwareSerial, ArduinoGpio, 512> impl_;
};
```

Pros:

- best separation between user API and engine API
- keeps compile-time polymorphism in the implementation
- gives a clean place to layer normal application usage over advanced transport hooks

Tradeoff:

- some wrapper forwarding code is required

#### Option D: Configuration-Type Facade

Accept a single configuration type instead of several visible template parameters.

Conceptually:

```cpp
template <typename TConfig>
class UanBus;
```

Where `TConfig` provides:

- baud rate
- serial type
- GPIO adapter type
- MTU

Pros:

- still compile-time configured
- reduces visible template complexity substantially
- can group board defaults cleanly

Tradeoff:

- templates are still present, just hidden behind a config type

#### Preferred Direction

For the GPIO-facing simplification work, choose Option A.

That means the public API should accept that some platform-specific code is appropriate, and the wrapper layer should own the GPIO details rather than trying to erase them behind a more generic cross-platform public contract.

The broader public API direction is still likely a combination of:

- Option C for the public-facing application API
- Option A or B for platform-specific entry points

That gives users a concrete, low-friction bus type while keeping `UanBusT` available as the engine for testing, policy composition, and specialized integrations.

In other words:

- end users should usually construct a concrete wrapper or alias
- GPIO binding should usually be decided by the concrete platform wrapper
- `UanBusT` should remain the lower-level compile-time engine
- the facade layer should be where the simplified receive/send API lives

`UanBusT` can still exist as the engine for policy-based composition, testing, and platform adapters.

## Sketch Of A Simpler Public API

This is not a final proposal, only a directionally simpler shape.

```cpp
template <typename TSerial, typename TGPIO, uint32_t BaudRate, size_t MTU>
class UanBus
{
public:
    using Frame = UanBusFrame<MaxPayloadSize>;

    static constexpr size_t MaxPayloadSize = /* ... */;
    static constexpr uint8_t BroadcastId = 0xFF;

    UanBus(uint8_t node_id, TSerial &serial, const TGPIO &gpio);

    void poll();

    bool send(uint8_t destination,
              const uint8_t *payload,
              size_t payload_length);

    bool send(const Frame &frame);

    bool receive(Frame &frame);

    int available();
};
```

The main difference is that the public API reads as an application API instead of a transport primitive set, and it only exposes one public frame-shaped type.

## Migration Strategy

This can be introduced incrementally.

### Phase 1

Replace the split public frame model with a single public owned frame type:

- add public `Frame`
- add `receive(Frame &frame)`
- add `send(const Frame &frame)` as the advanced metadata-aware send path

During this phase, any remaining internal view helpers can stay internal.

### Phase 2

Keep the simple send path as the default in all examples and higher-level code:

- `send(destination, payload, payload_length)`

The key point is not to force ordinary callers through frame construction when they only want to send a payload.

### Phase 3

Introduce a concrete facade or alias strategy so most end users do not need to see `UanBusT<...>` directly.

The preferred direction is platform-specific concrete entry points for GPIO/platform binding, with a thin public facade layered over the templated engine where that improves the common application path.

### Phase 4

Re-evaluate whether the manual byte-ingest APIs should remain part of the default public surface.

## Recommendation

The chosen next step is:

- implement the owned receive path
- keep the simple payload send path as the default
- consolidate to a single public frame struct

The control helper surface should remain essentially unchanged unless real usage demonstrates a stronger need.

This gives users one clear frame type for metadata-aware work, while keeping the normal send path lightweight.

It also keeps any remaining view-style helpers where they belong: inside the implementation rather than in the public API.

For GPIO specifically, the selected direction is to lean into platform-specific wrappers rather than trying to make the public API pretend that all GPIO environments are the same.

This combination should deliver most of the usability benefit without forcing a major architectural rewrite.