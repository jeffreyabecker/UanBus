#pragma once

#include <stddef.h>
#include <stdint.h>

#include <type_traits>
#include <utility>

namespace panbus_discovery
{
    enum MessageType : uint8_t
    {
        EnumerationRequest = 1,
        ConnectionAnnouncement = 2,
        EnumerationResponse = 3
    };

    template <typename TBus, size_t MaxDevices>
    class Directory
    {
    public:
        typedef typename TBus::ReadResult ReadResult;
        typedef typename std::remove_cv<
            typename std::remove_reference<decltype(std::declval<ReadResult &>().source)>::type>::type
            Identifier;

        struct DeviceInfo
        {
            Identifier node_id;
            uint32_t last_seen_ms;
            uint8_t last_message_type;
            bool occupied;
        };

        struct Message
        {
            uint8_t type;
        };

        static constexpr uint8_t Signature0 = 'P';
        static constexpr uint8_t Signature1 = 'D';
        static constexpr uint8_t Version = 1;
        static constexpr size_t PayloadSize = 4;

        Directory() : count_(0)
        {
            for (size_t index = 0; index < MaxDevices; ++index)
            {
                devices_[index].node_id = 0;
                devices_[index].last_seen_ms = 0;
                devices_[index].last_message_type = 0;
                devices_[index].occupied = false;
            }
        }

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

        bool handlePacket(TBus &bus,
                          const ReadResult &result,
                          const uint8_t *payload,
                          uint32_t now_ms,
                          bool auto_respond = true)
        {
            Message message;
            if (!decode(payload, result.length, message))
            {
                return false;
            }

            upsert(result.source, now_ms, message.type);

            if (auto_respond && message.type == EnumerationRequest &&
                result.destination == TBus::BroadcastId)
            {
                sendEnumerationResponse(bus, result.source);
            }

            return true;
        }

        void pruneExpired(uint32_t now_ms, uint32_t max_age_ms)
        {
            for (size_t index = 0; index < MaxDevices; ++index)
            {
                if (!devices_[index].occupied)
                {
                    continue;
                }

                if (static_cast<uint32_t>(now_ms - devices_[index].last_seen_ms) > max_age_ms)
                {
                    devices_[index].occupied = false;
                    if (count_ != 0)
                    {
                        --count_;
                    }
                }
            }
        }

        size_t size() const { return count_; }

        const DeviceInfo *find(Identifier node_id) const
        {
            for (size_t index = 0; index < MaxDevices; ++index)
            {
                if (devices_[index].occupied && devices_[index].node_id == node_id)
                {
                    return &devices_[index];
                }
            }

            return NULL;
        }

        const DeviceInfo *entry(size_t index) const
        {
            if (index >= MaxDevices || !devices_[index].occupied)
            {
                return NULL;
            }

            return &devices_[index];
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

        void upsert(Identifier node_id, uint32_t now_ms, uint8_t message_type)
        {
            for (size_t index = 0; index < MaxDevices; ++index)
            {
                if (!devices_[index].occupied)
                {
                    continue;
                }

                if (devices_[index].node_id == node_id)
                {
                    devices_[index].last_seen_ms = now_ms;
                    devices_[index].last_message_type = message_type;
                    return;
                }
            }

            for (size_t index = 0; index < MaxDevices; ++index)
            {
                if (devices_[index].occupied)
                {
                    continue;
                }

                devices_[index].node_id = node_id;
                devices_[index].last_seen_ms = now_ms;
                devices_[index].last_message_type = message_type;
                devices_[index].occupied = true;
                ++count_;
                return;
            }
        }

        DeviceInfo devices_[MaxDevices];
        size_t count_;
    };
} // namespace panbus_discovery