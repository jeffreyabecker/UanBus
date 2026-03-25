#pragma once

#include <stddef.h>
#include <stdint.h>

#include <type_traits>
#include <utility>

namespace uanbus_discovery
{
    enum MessageType : uint8_t
    {
        EnumerationRequest = 1,
        ConnectionAnnouncement = 2,
        EnumerationResponse = 3
    };

    template <typename TBus>
    class Discovery
    {
    public:
        using Frame = typename TBus::Frame;
        using Identifier = typename std::remove_cv<
            typename std::remove_reference<decltype(std::declval<Frame &>().source)>::type>::type;

        struct Message
        {
            uint8_t type;
        };

        static constexpr uint8_t Signature0 = 'P';
        static constexpr uint8_t Signature1 = 'D';
        static constexpr uint8_t Version = 1;
        static constexpr size_t PayloadSize = 4;

        static bool sendEnumerationRequest(TBus &bus)
        {
            return sendMessage(bus, TBus::BroadcastId, EnumerationRequest);
        }

        static bool sendAnnouncement(TBus &bus)
        {
            return sendMessage(bus, TBus::BroadcastId, ConnectionAnnouncement);
        }

        static bool sendEnumerationResponse(TBus &bus, Identifier destination)
        {
            return sendMessage(bus, destination, EnumerationResponse);
        }

        static bool decode(const uint8_t *payload, size_t length, Message &message)
        {
            if (payload == NULL || length != PayloadSize)
            {
                return false;
            }

            if (payload[0] != Signature0 || payload[1] != Signature1 || payload[2] != Version)
            {
                return false;
            }

            if (payload[3] < EnumerationRequest || payload[3] > EnumerationResponse)
            {
                return false;
            }

            message.type = payload[3];
            return true;
        }

        bool handleFrame(TBus &bus,
                         const Frame &frame,
                         uint32_t,
                         bool auto_respond = true)
        {
            Message message;
            if (!decode(frame.payload, frame.length, message))
            {
                return false;
            }

            if (auto_respond && message.type == EnumerationRequest &&
                frame.destination == TBus::BroadcastId)
            {
                sendEnumerationResponse(bus, frame.source);
            }

            return true;
        }

    private:
        static bool sendMessage(TBus &bus, Identifier destination, uint8_t type)
        {
            uint8_t payload[PayloadSize];
            payload[0] = Signature0;
            payload[1] = Signature1;
            payload[2] = Version;
            payload[3] = type;
            return bus.send(destination, payload, PayloadSize);
        }
    };
} // namespace uanbus_discovery