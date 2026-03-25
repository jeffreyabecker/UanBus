#pragma once



#include "UanBusDiscovery.h"
#include "UanBusT.h"
#include "UanBusFacadeT.h"

#if defined(ARDUINO)
#include <Arduino.h>

namespace uan
{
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

    class ArduinoUanBus : public UanBusCallbackFacadeT<ArduinoUanBusEngine>
    {
    public:
        using Base = UanBusCallbackFacadeT<ArduinoUanBusEngine>;
        using Engine = typename Base::Engine;
        using Core = typename Base::Core;
        using Frame = typename Base::Frame;

        using Base::available;
        using Base::BaudRate;
        using Base::BroadcastId;
        using Base::ControlBytes;
        using Base::controlData;
        using Base::ControlDataMask;
        using Base::DefaultControl;
        using Base::IdentifierBytes;
        using Base::makeControl;
        using Base::MaxPayloadSize;
        using Base::nodeId;
        using Base::onReceive;
        using Base::poll;
        using Base::ProtocolVersion;
        using Base::protocolVersion;
        using Base::receive;
        using Base::send;
        using Base::setNodeId;

        ArduinoUanBus(uint8_t node_id,
                      HardwareSerial &serial,
                      int receiver_enable_pin,
                      int driver_enable_pin)
            : Base(node_id,
                   serial,
                   ArduinoGpio(receiver_enable_pin, driver_enable_pin))
        {
        }
    };

} // namespace uan

using UanBus = uan::ArduinoUanBus;
#endif
