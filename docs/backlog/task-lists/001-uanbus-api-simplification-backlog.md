# UanBus API Simplification Backlog

Source: `docs/uanbus-api-simplification.md`

This backlog turns the current simplification note into an implementation-oriented task list. It is organized around the decisions already made:

- move to a single public frame struct with owned storage
- keep simple payload send as the default path
- keep control helpers essentially as-is
- layer the normal application API over the advanced ingest API
- prefer platform-specific wrappers for GPIO and other platform binding

## Objectives

- make the common send/receive path self-explanatory
- reduce public exposure to implementation-only framing details
- keep `UanBusT` available as the lower-level compile-time engine
- avoid unnecessary abstraction of platform-specific GPIO behavior

## Task List

### 1. Consolidate The Public Frame Model

- [x] define the final public `UanBusFrame` shape with owned payload storage
- [x] decide where payload capacity is fixed for the public type
- [x] remove public dependence on a separate `FrameView` type for normal usage
- [x] keep any remaining view-style helpers internal to framing/transport code
- [x] update example code to use the single public frame type

### 2. Introduce Owned Receive For The Common Path

- [x] add `receive(Frame &frame)` as the normal receive API
- [x] make the receive contract fully output-oriented instead of using caller-managed payload scratch state
- [x] verify that receive still preserves zero-allocation behavior
- [x] confirm how oversized or truncated payload cases are surfaced through the owned-frame API

### 3. Keep Simple Send As The Default

- [x] preserve `send(destination, payload, payload_length)` as the primary send API
- [x] support advanced metadata-aware send via the same public frame type
- [ ] review examples and docs so ordinary callers are not pushed toward frame construction first
- [x] verify that default control handling remains implicit on the simple send path

### 4. Keep Control Helpers Minimal

- [ ] retain the current helper surface: `makeControl(control_data)`, `controlData(control)`, and `protocolVersion(control)`
- [ ] avoid adding new control-specific convenience APIs unless real usage demands them
- [ ] update docs to consistently describe control as consumer metadata rather than a richer transport feature

### 5. Layer Normal API Over Advanced Ingest API

- [ ] define the normal application-facing surface around `poll()`, `send(...)`, `receive(...)`, and `available()`
- [ ] decide whether advanced ingest hooks move to a lower-level type or remain grouped as explicitly advanced APIs
- [ ] keep ISR/manual ingest support available for specialized integrations
- [ ] ensure the simplified surface is clearly presented as the default path in docs and examples

### 6. Lean Into Platform-Specific Wrappers

- [ ] use concrete platform wrappers to own GPIO binding decisions
- [ ] avoid introducing a generic public GPIO abstraction solely to smooth over platform differences
- [ ] review the current `ArduinoUanBus` wrapper as the baseline pattern
- [ ] decide whether additional platform-specific wrappers or aliases are needed beyond Arduino

### 7. Reduce Template Exposure In The Common Case

- [ ] decide the intended public entry point for most users: concrete wrapper, alias, facade, or a combination
- [ ] keep `UanBusT` available for testing, policy composition, and specialized integrations
- [ ] ensure common examples do not require users to spell `UanBusT<...>` directly
- [ ] align naming so the advanced engine type reads as internal/advanced rather than first-contact API

### 8. Update Documentation And Examples

- [ ] update API examples to match the owned-frame receive path
- [ ] update any docs that still describe packet-era or split-frame usage
- [ ] document the normal-vs-advanced API split clearly
- [ ] document the platform-wrapper approach for GPIO/platform binding

### 9. Add Or Update Tests

- [ ] add native tests for the new owned-frame receive path
- [ ] add tests for advanced send via the single public frame type
- [ ] update any tests that currently assume public `FrameView` usage
- [ ] validate that existing framing and transport behavior remains unchanged
- [ ] run native tests and relevant embedded builds after each API step

## Suggested Execution Order

1. Consolidate the public frame model.
2. Introduce the owned receive path.
3. Keep the simple send path as the main entry point.
4. Separate and label the advanced ingest APIs.
5. Finalize the platform-wrapper story for GPIO and common user entry points.
6. Sweep docs, examples, and tests.

## Open Decisions To Resolve During Implementation

- whether the public frame type should be a fixed-capacity alias or remain templated internally with a concrete public alias
- whether advanced ingest methods should stay on the same concrete wrapper under an "advanced" section or move to a lower-level type entirely
- whether the common public entry point should be a thin facade, a concrete wrapper alias, or both
- which existing documents should be updated immediately versus left as historical notes