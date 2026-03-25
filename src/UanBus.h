#pragma once

#include <Arduino.h>

#include "UanBusT.h"

struct ArduinoGpio
{
    ArduinoGpio(int receiver_enable_pin, int driver_enable_pin)
        : receiver_enable_pin_(receiver_enable_pin),
          driver_enable_pin_(driver_enable_pin)
    {
    }

    void setTxState(bool enabled)
    {
        if (driver_enable_pin_ >= 0)
        {
            ::digitalWrite(driver_enable_pin_, enabled ? HIGH : LOW);
        }
    }

    void setRxState(bool enabled)
    {
        if (receiver_enable_pin_ >= 0)
        {
            ::digitalWrite(receiver_enable_pin_, enabled ? LOW : HIGH);
        }
    }

    uint32_t micros() const { return ::micros(); }

    void delayMicroseconds(uint32_t duration_us) const { ::delayMicroseconds(duration_us); }

    void randomSeed(unsigned long seed) const { ::randomSeed(seed); }

    long random(long upper_bound) const { return ::random(upper_bound); }

private:
    int receiver_enable_pin_;
    int driver_enable_pin_;
};

using ArduinoUanBusEngine = UanBusT<2500000, HardwareSerial, ArduinoGpio, 512>;

class ArduinoUanBus
{
public:
    using Engine = ArduinoUanBusEngine;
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

    ArduinoUanBus(uint8_t node_id,
                  HardwareSerial &serial,
                  int receiver_enable_pin,
                  int driver_enable_pin)
        : impl_(node_id,
                serial,
                ArduinoGpio(receiver_enable_pin, driver_enable_pin))
    {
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

private:
    Engine impl_;
};

using UanBus = ArduinoUanBus;
