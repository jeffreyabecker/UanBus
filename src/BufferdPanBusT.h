#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <type_traits>
#include <utility>

#include "PanBusGuardT.h"

template <typename TPanBus,
          typename TMutex = PanBusNoOpMutex,
          size_t SendBufferCapacity = 4U,
          size_t ReceiveBufferCapacity = 4U,
          typename std::enable_if<panbus_detail::IsMutexLike<TMutex>::value,
                                  int>::type = 0>
class BufferdPanBusT
{
public:
    typedef typename TPanBus::ReadResult ReadResult;
    typedef typename std::decay<decltype(std::declval<TPanBus &>().nodeId())>::type Identifier;

    static_assert(SendBufferCapacity != 0U, "SendBufferCapacity must be greater than zero.");
    static_assert(ReceiveBufferCapacity != 0U,
                  "ReceiveBufferCapacity must be greater than zero.");
        static_assert(std::is_default_constructible<TMutex>::value,
                                    "TMutex must be default constructible.");

    static constexpr size_t MaxPayloadSize = TPanBus::MaxPayloadSize;
    static constexpr Identifier BroadcastId = TPanBus::BroadcastId;
    static constexpr uint8_t DefaultFlags = 0U;

        template <typename... TBusArgs>
        explicit BufferdPanBusT(TBusArgs &&... bus_args)
                : bus_(std::forward<TBusArgs>(bus_args)...),
                    mutex_(),
          send_head_(0),
          send_tail_(0),
          send_count_(0),
          receive_head_(0),
          receive_tail_(0),
          receive_count_(0)
    {
    }

    void setNodeId(Identifier node_id) { bus_.setNodeId(node_id); }

    Identifier nodeId() const { return bus_.nodeId(); }

    TPanBus &bus() { return bus_; }

    const TPanBus &bus() const { return bus_; }

    TMutex &mutex() { return mutex_; }

    const TMutex &mutex() const { return mutex_; }

    void poll()
    {
        bus_.poll();
        fillReceiveBuffer();
        drainSendBuffer();
        fillReceiveBuffer();
    }

    int available()
    {
        poll();

        PanBusGuardT<TMutex> guard(mutex_);
        if (receive_count_ == 0U)
        {
            return 0;
        }

        return static_cast<int>(receive_buffer_[receive_head_].length);
    }

    bool receive(ReadResult &result, uint8_t *payload_buffer, size_t payload_capacity)
    {
        poll();

        PanBusGuardT<TMutex> guard(mutex_);
        if (receive_count_ == 0U)
        {
            return false;
        }

        const ReceiveFrame &frame = receive_buffer_[receive_head_];
        result.source = frame.source;
        result.destination = frame.destination;
        result.flags = frame.flags;
        result.length = frame.length;
        result.bytes_read = frame.length < payload_capacity ? frame.length : payload_capacity;
        result.truncated = result.bytes_read != frame.length;

        if (payload_buffer != NULL && result.bytes_read != 0U)
        {
            memcpy(payload_buffer, frame.payload, result.bytes_read);
        }

        receive_head_ = advanceIndex(receive_head_, ReceiveBufferCapacity);
        --receive_count_;
        return true;
    }

    template <size_t PayloadCapacity>
    bool receive(ReadResult &result, uint8_t (&payload_buffer)[PayloadCapacity])
    {
        return receive(result, payload_buffer, PayloadCapacity);
    }

    bool send(Identifier destination,
              const uint8_t *payload,
              size_t payload_length,
              uint8_t flags = DefaultFlags)
    {
        if (payload == NULL || payload_length > MaxPayloadSize)
        {
            return false;
        }

        {
            PanBusGuardT<TMutex> guard(mutex_);
            if (send_count_ == SendBufferCapacity)
            {
                return false;
            }

            SendFrame &frame = send_buffer_[send_tail_];
            frame.destination = destination;
            frame.flags = flags;
            frame.length = payload_length;
            if (payload_length != 0U)
            {
                memcpy(frame.payload, payload, payload_length);
            }

            send_tail_ = advanceIndex(send_tail_, SendBufferCapacity);
            ++send_count_;
        }

        drainSendBuffer();
        return true;
    }

    size_t queuedSendCount()
    {
        PanBusGuardT<TMutex> guard(mutex_);
        return send_count_;
    }

    size_t bufferedReceiveCount()
    {
        PanBusGuardT<TMutex> guard(mutex_);
        return receive_count_;
    }

private:
    struct SendFrame
    {
        Identifier destination;
        uint8_t flags;
        size_t length;
        uint8_t payload[MaxPayloadSize];
    };

    struct ReceiveFrame
    {
        Identifier source;
        Identifier destination;
        uint8_t flags;
        size_t length;
        uint8_t payload[MaxPayloadSize];
    };

    static size_t advanceIndex(size_t index, size_t capacity)
    {
        ++index;
        return index == capacity ? 0U : index;
    }

    void fillReceiveBuffer()
    {
        for (;;)
        {
            PanBusGuardT<TMutex> guard(mutex_);
            if (receive_count_ == ReceiveBufferCapacity || bus_.available() <= 0)
            {
                return;
            }

            ReadResult result;
            uint8_t payload[MaxPayloadSize] = {};
            if (!bus_.receive(result, payload, MaxPayloadSize))
            {
                return;
            }

            ReceiveFrame &frame = receive_buffer_[receive_tail_];
            frame.source = result.source;
            frame.destination = result.destination;
            frame.flags = result.flags;
            frame.length = result.length;
            if (result.length != 0U)
            {
                memcpy(frame.payload, payload, result.length);
            }

            receive_tail_ = advanceIndex(receive_tail_, ReceiveBufferCapacity);
            ++receive_count_;
        }
    }

    void drainSendBuffer()
    {
        for (;;)
        {
            PanBusGuardT<TMutex> guard(mutex_);
            if (send_count_ == 0U)
            {
                return;
            }

            const SendFrame &frame = send_buffer_[send_head_];
            if (!bus_.send(frame.destination, frame.payload, frame.length, frame.flags))
            {
                return;
            }

            send_head_ = advanceIndex(send_head_, SendBufferCapacity);
            --send_count_;
        }
    }

    TPanBus bus_;
    TMutex mutex_;
    SendFrame send_buffer_[SendBufferCapacity];
    ReceiveFrame receive_buffer_[ReceiveBufferCapacity];
    size_t send_head_;
    size_t send_tail_;
    size_t send_count_;
    size_t receive_head_;
    size_t receive_tail_;
    size_t receive_count_;
};