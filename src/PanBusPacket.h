#pragma once

#include <stddef.h>
#include <stdint.h>

template <typename TIdentifier, size_t MaxPayloadBytes>
struct PanBusPacket
{
    static constexpr size_t PayloadCapacity = MaxPayloadBytes;

    TIdentifier source;
    TIdentifier destination;
    uint8_t flags;
    size_t length;
    uint8_t payload[MaxPayloadBytes];
};