#pragma once

#include <stddef.h>
#include <stdint.h>

#include <utility>

template <typename TEngine>
class UanBusFacadeT
{
public:
    using Engine = TEngine;
    using Core = typename Engine::Core;
    using Frame = typename Engine::Frame;

    static constexpr uint32_t BaudRate = Engine::BaudRate;
    static constexpr size_t ControlBytes = Engine::ControlBytes;
    static constexpr size_t IdentifierBytes = Engine::IdentifierBytes;
    static constexpr size_t MaxPayloadSize = Engine::MaxPayloadSize;
    static constexpr uint8_t BroadcastId = Engine::BroadcastId;
    static constexpr uint8_t ProtocolVersion = Engine::ProtocolVersion;
    static constexpr uint16_t ControlDataMask = Engine::ControlDataMask;
    static constexpr uint16_t DefaultControl = Engine::DefaultControl;

    static constexpr uint16_t makeControl(uint16_t control_data = 0)
    {
        return Engine::makeControl(control_data);
    }

    static constexpr uint16_t controlData(uint16_t control)
    {
        return Engine::controlData(control);
    }

    static constexpr uint8_t protocolVersion(uint16_t control)
    {
        return Engine::protocolVersion(control);
    }

    void setNodeId(uint8_t node_id) { impl_.setNodeId(node_id); }

    uint8_t nodeId() const { return impl_.nodeId(); }

    void poll() { impl_.poll(); }

    int available() { return impl_.available(); }

    bool receive(Frame &frame) { return impl_.receive(frame); }

    bool send(uint8_t destination,
              const uint8_t *payload,
              size_t payload_length,
              uint16_t control = DefaultControl)
    {
        return impl_.send(destination, payload, payload_length, control);
    }

    bool send(const Frame &frame)
    {
        return impl_.send(frame);
    }

protected:
    template <typename... TArgs>
    explicit UanBusFacadeT(TArgs &&...args)
        : impl_(std::forward<TArgs>(args)...)
    {
    }

    Engine &engine() { return impl_; }

    const Engine &engine() const { return impl_; }

private:
    Engine impl_;
};