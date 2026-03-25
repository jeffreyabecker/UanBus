#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <type_traits>

#include "UanBusFraming.h"
#include "UanBusDetail.h"

template <uint32_t SerialBaudRate,
          typename TSerial,
          typename TGPIO,
          size_t MTU,
          typename std::enable_if<uanbus_detail::IsValidUanBusConfig<TSerial,
                                                                     TGPIO,
                                                                     MTU,
                                                                     SerialBaudRate>::value,
                                  int>::type = 0>
class UanBusT
{
public:
    using Core = uanbus_detail::UanBusFraming<MTU>;
    using FrameView = uanbus_detail::UanBusFrameView;
    using Frame = uanbus_detail::UanBusFrame<Core::MaxPayloadSize>;

    static constexpr uint32_t BaudRate = SerialBaudRate;
    static constexpr size_t ControlBytes = Core::ControlBytes;
    static constexpr size_t IdentifierBytes = Core::IdentifierBytes;
    static constexpr size_t MaxPayloadSize = Core::MaxPayloadSize;
    static constexpr uint8_t BroadcastId = Core::BroadcastId;
    static constexpr uint8_t ProtocolVersion = Core::ProtocolVersion;
    static constexpr uint16_t ControlDataMask = Core::ControlDataMask;
    static constexpr uint16_t DefaultControl = Core::DefaultControl;

    static constexpr uint16_t makeControl(uint16_t control_data = 0)
    {
        return Core::makeControl(control_data);
    }

    UanBusT(uint8_t node_id,
            TSerial &serial,
            const TGPIO &gpio_adapter)
        : serial_(serial),
          gpio_(gpio_adapter),
          core_(node_id),
          tx_enabled_(false),
          rx_enabled_(false)
    {
        initializeGpioAndRandomSeed(node_id);
    }

    void setNodeId(uint8_t node_id) { core_.node_id = node_id; }

    uint8_t nodeId() const { return core_.node_id; }

    void poll()
    {
        serviceTransport();
    }

    bool ingestReceivedByte(uint8_t byte)
    {
        return ingestReceivedByteFromIsr(byte, gpio_.micros());
    }

    bool ingestReceivedByteFromIsr(uint8_t byte, uint32_t timestamp_us)
    {
        return core_.ingestByte(byte, timestamp_us);
    }

    int available()
    {
        serviceTransport();
        Frame frame;
        if (!core_.peekReceivedFrame(frame))
        {
            return 0;
        }

        if (frame.length > MaxPayloadSize)
        {
            return -1;
        }

        return static_cast<int>(frame.length);
    }

    size_t receive(FrameView &frame)
    {
        serviceTransport();
        Frame received_frame;
        if (!core_.popReceivedFrame(received_frame))
        {
            return 0;
        }

        const size_t payload_capacity = frame.length;
        uint8_t *payload_buffer = const_cast<uint8_t *>(frame.payload);

        frame.control = received_frame.control;
        frame.source = received_frame.source;
        frame.destination = received_frame.destination;
        frame.length = received_frame.length;

        const size_t bytes_to_copy =
            payload_buffer != NULL && payload_capacity < received_frame.length ? payload_capacity : received_frame.length;
        if (bytes_to_copy != 0)
        {
            memcpy(payload_buffer, received_frame.payload, bytes_to_copy);
        }

        return bytes_to_copy;
    }

    bool send(uint8_t destination,
              const uint8_t *payload,
              size_t payload_length,
              uint16_t control = DefaultControl)
    {
        if (payload == NULL || payload_length > MaxPayloadSize)
        {
            return false;
        }

        return sendFrame(destination, payload, payload_length, control);
    }

    bool send(const FrameView &frame)
    {
        return sendFrame(frame);
    }

private:
    static constexpr uint32_t CharacterTimeUs =
        (10000000UL + BaudRate - 1U) / BaudRate;
    static constexpr uint32_t TurnaroundTimeUs = CharacterTimeUs;
    static constexpr uint32_t InterframeGapUs = CharacterTimeUs * 4U;
    static constexpr uint32_t SlotTimeUs = CharacterTimeUs * 4U;
    static constexpr uint32_t ReceiveTimeoutUs = CharacterTimeUs * 8U;
    static constexpr uint32_t ChannelAccessTimeoutUs = CharacterTimeUs * 128U;
    static constexpr uint16_t MaxBackoffSlots = 16U;
    static constexpr uint8_t MaxRetries = 4U;

    bool sendFrame(uint8_t destination,
                   const uint8_t *payload,
                   size_t payload_length,
                   uint16_t control)
    {
        Frame outbound_frame;
        if (!core_.makeOutboundFrame(destination, payload, payload_length, control, outbound_frame))
        {
            return false;
        }

        return sendFrame(outbound_frame);
    }

    bool sendFrame(const FrameView &frame)
    {
        Frame outbound_frame;
        if (!core_.copyOutboundFrame(frame, outbound_frame))
        {
            return false;
        }

        return sendFrame(outbound_frame);
    }

    bool sendFrame(const Frame &frame)
    {
        size_t encoded_frame_length = 0;
        uint8_t encoded_frame[Core::MaxEncodedFrameSize];
        if (!core_.encodeFrame(frame, encoded_frame, encoded_frame_length))
        {
            return false;
        }

        return transmitFrame(encoded_frame, encoded_frame_length);
    }

    bool transmitFrame(const uint8_t *encoded_frame, size_t encoded_frame_length)
    {
        for (uint8_t attempt = 0; attempt <= MaxRetries; ++attempt)
        {
            if (!waitForIdleWindow(ChannelAccessTimeoutUs))
            {
                return false;
            }

            const uint16_t backoff_slots = randomBackoffSlots(attempt);
            if (!waitBackoff(backoff_slots))
            {
                continue;
            }

            return writeFrame(encoded_frame, encoded_frame_length);
        }

        return false;
    }

    void serviceTransport()
    {
        core_.poll(gpio_.micros(), ReceiveTimeoutUs);
        drainReceive();
    }

    uint32_t elapsedMicros(uint32_t start_us) const
    {
        return static_cast<uint32_t>(gpio_.micros() - start_us);
    }

    static constexpr uint32_t ceilDivide(uint32_t numerator, uint32_t denominator)
    {
        return (numerator + denominator - 1U) / denominator;
    }

    size_t drainReceive()
    {
        size_t bytes_read = 0;

        while (serial_.available() > 0)
        {
            uint8_t byte = 0;
            if (serial_.readBytes(&byte, 1) != 1)
            {
                break;
            }

            ++bytes_read;
            if (!core_.ingestByte(byte, gpio_.micros()))
            {
                break;
            }
        }

        return bytes_read;
    }

    bool waitForIdleWindow(uint32_t timeout_us)
    {
        const uint32_t start_us = gpio_.micros();
        uint32_t idle_since_us = gpio_.micros();

        while (elapsedMicros(start_us) < timeout_us)
        {
            const size_t bytes_read = drainReceive();
            if (bytes_read != 0 || serial_.available() > 0)
            {
                idle_since_us = gpio_.micros();
                continue;
            }

            if (elapsedMicros(idle_since_us) >= InterframeGapUs)
            {
                return true;
            }
        }

        return false;
    }

    bool waitBackoff(uint16_t backoff_slots)
    {
        const uint32_t backoff_start_us = gpio_.micros();
        const uint32_t total_backoff_us =
            static_cast<uint32_t>(backoff_slots) * SlotTimeUs;

        while (elapsedMicros(backoff_start_us) < total_backoff_us)
        {
            if (drainReceive() != 0 || serial_.available() > 0)
            {
                return false;
            }
        }

        return true;
    }

    bool writeFrame(const uint8_t *encoded_frame, size_t encoded_frame_length)
    {
        setRxEnabled(false);
        setTxEnabled(true);
        gpio_.delayMicroseconds(TurnaroundTimeUs);
        const size_t bytes_written = serial_.write(encoded_frame, encoded_frame_length);
        flushSerial(serial_, 0);
        if (bytes_written == encoded_frame_length)
        {
            gpio_.delayMicroseconds(TurnaroundTimeUs);
        }
        else
        {
            const uint32_t frame_time_us =
                encodedFrameTimeUs(encoded_frame_length) + TurnaroundTimeUs;
            gpio_.delayMicroseconds(frame_time_us);
        }
        setTxEnabled(false);
        setRxEnabled(true);

        return bytes_written == encoded_frame_length;
    }

    uint16_t randomBackoffSlots(uint8_t attempt) const
    {
        uint16_t contention_window = 1U;
        for (uint8_t index = 0; index < attempt; ++index)
        {
            if (contention_window >= MaxBackoffSlots)
            {
                contention_window = MaxBackoffSlots;
                break;
            }
            contention_window = static_cast<uint16_t>(contention_window << 1U);
        }

        if (contention_window > MaxBackoffSlots)
        {
            contention_window = MaxBackoffSlots;
        }

        return static_cast<uint16_t>(gpio_.random(static_cast<long>(contention_window + 1U)));
    }

    uint32_t encodedFrameTimeUs(size_t encoded_frame_length) const
    {
        const uint32_t bits = static_cast<uint32_t>(encoded_frame_length) * 10U;
        return ceilDivide(bits * 1000000UL, BaudRate);
    }

    void initializeGpioAndRandomSeed(uint8_t node_id)
    {
        const uint32_t seed_time_us = gpio_.micros();
        setTxEnabled(false);
        setRxEnabled(true);
        gpio_.randomSeed(static_cast<unsigned long>(seed_time_us) ^
                         static_cast<unsigned long>(node_id));
    }

    void setTxEnabled(bool enabled)
    {
        if (tx_enabled_ == enabled)
        {
            return;
        }
        gpio_.setTxState(enabled);
        tx_enabled_ = enabled;
    }

    void setRxEnabled(bool enabled)
    {
        if (rx_enabled_ == enabled)
        {
            return;
        }
        gpio_.setRxState(enabled);
        rx_enabled_ = enabled;
    }

    template <typename TSerialImpl>
    static auto flushSerial(TSerialImpl &serial, int) -> decltype(serial.flush(), void())
    {
        serial.flush();
    }

    template <typename TSerialImpl>
    static void flushSerial(TSerialImpl &, long) {}

    TSerial &serial_;
    TGPIO gpio_;
    Core core_;
    bool tx_enabled_;
    bool rx_enabled_;
};
