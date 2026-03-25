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

class ArduinoUanBus : public UanBusT<2500000, HardwareSerial, ArduinoGpio, uint8_t, 512, uint16_t>
{
public:
    using Base = UanBusT<2500000, HardwareSerial, ArduinoGpio, uint8_t, 512, uint16_t>;

    ArduinoUanBus(uint8_t node_id,
                  HardwareSerial &serial,
                  int receiver_enable_pin,
                  int driver_enable_pin)
        : Base(node_id,
               serial,
               driver_enable_pin,
               ArduinoGpio(receiver_enable_pin, driver_enable_pin))
    {
    }
};

using UanBus = ArduinoUanBus;
