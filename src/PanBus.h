#pragma once

#include <Arduino.h>

#include "PanBusT.h"

struct ArduinoGpio
{
    int digitalRead(int pin) { return ::digitalRead(pin); }

    void digitalWrite(int pin, int value) { ::digitalWrite(pin, value); }

    int high() const { return HIGH; }

    int low() const { return LOW; }

    uint32_t micros() const { return ::micros(); }

    void delayMicroseconds(uint32_t duration_us) const { ::delayMicroseconds(duration_us); }

    void randomSeed(unsigned long seed) const { ::randomSeed(seed); }

    long random(long upper_bound) const { return ::random(upper_bound); }
};

typedef PanBusT<2500000, HardwareSerial, ArduinoGpio, uint8_t, 2048, uint16_t> PanBus;
